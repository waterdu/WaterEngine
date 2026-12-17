"""Append a bone animation to a compatible local GLB without replacing existing data.

Only self-contained GLB 2.0 with a matching named, rest-pose skeleton is
supported. This is deliberately not a retargeter or a general GLB merger.
"""
import copy
from pathlib import Path
import json
import math
import struct


def read_glb(path):
    with Path(path).open("rb") as file:
        head=file.read(12)
        if len(head)!=12:raise ValueError("Truncated GLB.")
        magic,rev,total=struct.unpack("<4sII",head)
        if (magic,rev,total)!=(b"glTF",2,Path(path).stat().st_size):
            raise ValueError("Expected a self-contained GLB 2.0.")
        jlen,typ=struct.unpack("<I4s",file.read(8))
        if typ!=b"JSON" or jlen>64*1024*1024:raise ValueError("Invalid GLB JSON chunk.")
        j=json.loads(file.read(jlen))
        mlen,typ=struct.unpack("<I4s",file.read(8))
        if typ!=b"BIN\0" or mlen>500*1024*1024:raise ValueError("Invalid GLB BIN chunk.")
        data=file.read(mlen)
        if len(data)!=mlen or file.read(1):raise ValueError("Unexpected GLB data.")
    buffers=j.get("buffers",[])
    if len(buffers)!=1 or "uri" in buffers[0] or not 0<=mlen-buffers[0]["byteLength"]<=3:
        raise ValueError("GLB must contain exactly one embedded buffer.")
    return j,data[:buffers[0]["byteLength"]]


def rest_transform(node):
    if "matrix" in node:raise ValueError("Matrix-authored target nodes are not supported.")
    return (node.get("translation",[0.,0.,0.]),node.get("rotation",[0.,0.,0.,1.]),node.get("scale",[1.,1.,1.]))


def check_rest(a,b):
    for i,(x,y) in enumerate(zip(rest_transform(a),rest_transform(b))):
        err=max(abs(p-q) for p,q in zip(x,y))
        if i==1:err=min(err,max(abs(p+q) for p,q in zip(x,y)))
        if not math.isfinite(err) or err>1e-4:raise ValueError("A bound joint has a different rest transform.")


def bone_map(base,source,anim):
    valid1={i for s in base.get("skins",[]) for i in s["joints"]}
    valid2={i for s in source.get("skins",[]) for i in s["joints"]}
    dn,sn=base["nodes"],source["nodes"]
    targets={c["target"]["node"] for c in anim["channels"]}
    pmap=lambda ns:{k:i for i,n in enumerate(ns) for k in n.get("children",[])}
    dp,sp=pmap(dn),pmap(sn)
    def unique(ns,valid,name):
        if not name or sum(ns[i].get("name")==name for i in valid)!=1:
            raise ValueError("A required joint name is absent or ambiguous: "+str(name))
        return next(i for i in valid if ns[i].get("name")==name)
    mapping={}
    def map_bone(i):
        if i in mapping:return mapping[i]
        if i not in valid2:raise ValueError("Source track targets an object, not a skinned bone.")
        n=sn[i].get("name")
        if unique(sn,valid2,n)!=i:raise ValueError("Ambiguous source bone.")
        j=unique(dn,valid1,n)
        check_rest(sn[i],dn[j])
        if sp.get(i) in valid2 or dp.get(j) in valid1:
            if sp.get(i) not in valid2 or dp.get(j) not in valid1 or map_bone(sp[i])!=dp[j]:
                raise ValueError("Skeleton parent mismatch at "+n)
        mapping[i]=j
        return j
    for i in targets:map_bone(i)
    return mapping


def append_clip(base_path,source_path,source_name,dest_path,new_name):
    base,data=read_glb(base_path)
    source,blob=read_glb(source_path)
    clips=[a for a in source.get("animations",[]) if a.get("name")==source_name]
    if len(clips)!=1 or not clips[0].get("channels"):
        raise ValueError("Select a unique nonempty source clip.")
    if not new_name or len(new_name)>128 or any(a.get("name")==new_name for a in base.get("animations",[])):
        raise ValueError("The new animation name is invalid or already exists.")
    out=Path(dest_path)
    if out.exists() or out.suffix!=".glb":raise ValueError("Output must be a fresh local GLB.")
    clip=copy.deepcopy(clips[0])
    if "extensions" in clip or any("extensions" in c or "extensions" in c["target"] for c in clip["channels"]):
        raise ValueError("Extended animation channels are not supported.")
    mapping=bone_map(base,source,clip)
    animated=set()
    for channel in clip["channels"]:
        target=channel["target"]
        if target["path"] not in ("translation","rotation","scale"):
            raise ValueError("Only skeletal transform animation is supported.")
        target["node"]=mapping[target["node"]]
        key=(target["node"],target["path"])
        if key in animated:raise ValueError("Duplicate target animation track.")
        animated.add(key)
    chunks=[];offset=len(data);accmap={}
    for sampler in clip["samplers"]:
        for key in ("input","output"):
            idx=sampler[key]
            if idx not in accmap:
                acc=copy.deepcopy(source["accessors"][idx])
                if acc.get("componentType")!=5126 or any(k in acc for k in ("sparse","extensions")):
                    raise ValueError("Only straightforward float animation tracks are supported.")
                view=copy.deepcopy(source["bufferViews"][acc["bufferView"]])
                if view.get("buffer")!=0 or "extensions" in view:
                    raise ValueError("Non-local or compressed animation track.")
                start=view.get("byteOffset",0); size=view["byteLength"]; head=acc.get("byteOffset",0)
                width={"SCALAR":4,"VEC3":12,"VEC4":16}.get(acc["type"],0)
                stride=view.get("byteStride",width)
                if (not width or stride<width or stride%4 or not 0<=head<view["byteLength"] or
                    head+(acc["count"]-1)*stride+width>size or start<0 or start+size>len(blob)):
                    raise ValueError("Invalid animation accessor bounds.")
                pad=(-offset)%4
                chunks.append(b"\0"*pad);offset+=pad
                view["byteOffset"]=offset
                chunks.append(blob[start:start+size]);offset+=size
                acc["bufferView"]=len(base["bufferViews"]);base["bufferViews"].append(view)
                accmap[idx]=len(base["accessors"]);base["accessors"].append(acc)
            sampler[key]=accmap[idx]
    clip["name"]=new_name
    base.setdefault("animations",[]).append(clip)
    base["buffers"][0]["byteLength"]=offset
    js=json.dumps(base,ensure_ascii=False,separators=(",",":")).encode("utf8")
    js+=b" "*((-len(js))%4)
    pad=(-offset)%4
    total=12+8+len(js)+8+offset+pad
    with out.open("xb") as f:
        f.write(struct.pack("<4sII",b"glTF",2,total))
        f.write(struct.pack("<I4s",len(js),b"JSON"));f.write(js)
        f.write(struct.pack("<I4s",offset+pad,b"BIN\0"));f.write(data)
        for part in chunks:f.write(part)
        f.write(b"\0"*pad)
    return len(animated)
