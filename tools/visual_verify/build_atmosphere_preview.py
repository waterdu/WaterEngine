"""Regenerate the original two visual probes shipped with atmosphere-preview.

Optional offline tool. No Blender, licenses, downloads or private data.
Run with --out pointing at an existing directory; existing GLBs are not replaced.
"""
import argparse
import json
import math
from pathlib import Path
import struct
import zlib

FOV_DEG = 55
ASPECT = 1280 / 720
T = math.tan(math.radians(FOV_DEG / 2))


def moon_png():
    """A small original texture. The circular shape comes from the mesh."""
    size = 80
    spots = [(-.34,.19,.30,.29),(.15,-.19,.26,.22),(.32,.18,.12,.20),
             (-.18,-.45,.16,.23),(.05,.40,.12,.20),(.42,-.33,.08,.21)]
    raw = bytearray()
    for j in range(size):
        raw.append(0)  # PNG unfiltered RGB row
        y = (j + .5) * 2 / size - 1
        for i in range(size):
            x = (i + .5) * 2 / size - 1
            falloff = max(0., min(1., 1 - .13 * (x*x + y*y) - .16 * x - .12 * y))
            for sx,sy,radius,strength in spots:
                falloff -= strength * math.exp(-((x-sx)**2 + (y-sy)**2) / (radius*radius))
            raw.extend(round(max(0., falloff) * c) for c in (245,224,178))
    def chunk(tag,data):
        return struct.pack(">I",len(data))+tag+data+struct.pack(">I",zlib.crc32(tag+data))
    return (b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">2I5B",size,size,8,2,0,0,0))
            +chunk(b"IDAT",zlib.compress(raw))+chunk(b"IEND",b""))


def build(card_distance):
    blobs = bytearray()
    views, acc, meshes, nodes = [], [], [], []
    materials = []
    def buffer(data,target=None):
        v = {"buffer":0,"byteOffset":len(blobs),"byteLength":len(data)}
        if target:
            v["target"]=target
        views.append(v)
        blobs.extend(data)
        blobs.extend(b"\0" * (-len(blobs) % 4))
        return len(views)-1
    def accessor(values,fmt,kind,component,target,limits=False):
        flat = [n for v in values for n in v] if kind!="SCALAR" else values
        view = buffer(struct.pack("<"+fmt*len(flat),*flat),target)
        item = {"bufferView":view,"componentType":component,"count":len(values),"type":kind}
        if limits:
            item.update(min=[min(a) for a in zip(*values)],max=[max(a) for a in zip(*values)])
        acc.append(item)
        return len(acc)-1
    def material(label,color,texture=False):
        pbr={"baseColorFactor":[*color,1],"metallicFactor":0,"roughnessFactor":1}
        if texture:
            pbr["baseColorTexture"]={"index":0}
        materials.append({"name":label,"pbrMetallicRoughness":pbr,"doubleSided":True})
        return len(materials)-1
    def mesh(name,d,points,tris,m,uv=None):
        position=[(x*d*T*ASPECT,3+y*d*T,8-d) for x,y in points]
        if uv is None:
            uv=[(0.,0.)]*len(points)
        attr={
          "POSITION":accessor(position,"f","VEC3",5126,34962,True),
          "NORMAL":accessor([(0.,0.,1.)]*len(points),"f","VEC3",5126,34962),
          "TEXCOORD_0":accessor(uv,"f","VEC2",5126,34962)}
        mesh={"primitives":[{"attributes":attr,"indices":accessor(tris,"H","SCALAR",5123,34963),"material":m}]}
        meshes.append(mesh)
        nodes.append({"mesh":len(meshes)-1,"name":name})
    def layer(name,d,profile,color):
        points=[]; ix=[]
        for i,(x,y) in enumerate(profile):
            points.extend([(x,y),(x,-1.25)])
            j=i*2
            if i:
                ix.extend((j-2,j-1,j+1,j-2,j+1,j))
        mesh(name,d,points,ix,material(name,color))
    outlines=[
        ("Distant crests",72,[-.02,.17,.12,.35,.18,.22,.03,.18,.30,.18,.34,.23,.12],(.17,.25,.40)),
        ("Broken ridge",47,[-.13,-.05,.02,.08,-.04,.05,.16,-.01,.04,-.07,.02,.13,-.02],(.11,.20,.29)),
        ("Near foothills",24,[-.32,-.22,-.29,-.12,-.26,-.19,-.27,-.16,-.31,-.26,-.13,-.18,-.31],(.08,.145,.19)),
        ("Foreground overlook",10,[-.51,-.56,-.58,-.60,-.63,-.62,-.59,-.56,-.57,-.55,-.55,-.53,-.55],(.075,.11,.13)),
    ]
    for label,d,heights,color in outlines:
        layer(label,d,[(-1.5+i*3/(len(heights)-1),y) for i,y in enumerate(heights)],color)
    # A textured disc, not a renderer-side billboard. Both assets preserve
    # apparent size at the fixed view while changing only world depth.
    seg=64
    unit=[(0.,0.)]+[(math.cos(i*2*math.pi/seg),math.sin(i*2*math.pi/seg)) for i in range(seg)]
    inds=[v for i in range(seg) for v in (0,i+1,1+((i+1)%seg))]
    moon=[(.34+.104/ASPECT*x,.56+.104*y) for x,y in unit]
    uv=[(.5+.5*x,.5-.5*y) for x,y in unit]
    mesh("Textured world-space moon",card_distance,moon,inds,material("Golden moon",(.91,.91,.91),True),uv)
    image_view=buffer(moon_png())
    doc={"asset":{"version":"2.0","generator":"WaterEngine original atmosphere preview"},
       "scene":0,"scenes":[{"nodes":list(range(len(nodes)))}],"nodes":nodes,
       "meshes":meshes,"materials":materials,"buffers":[{"byteLength":len(blobs)}],
       "bufferViews":views,"accessors":acc,"images":[{"bufferView":image_view,"mimeType":"image/png"}],
       "textures":[{"source":0}]}
    def block(data,tag,pad):
        data+=pad*(-len(data)%4)
        return struct.pack("<I4s",len(data),tag)+data
    body=(block(json.dumps(doc,separators=(",",":")).encode("ascii"),b"JSON",b" ")
          +block(bytes(blobs),b"BIN\0",b"\0"))
    return struct.pack("<4sII",b"glTF",2,12+len(body))+body


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--out",required=True,type=Path,help="An existing output directory.")
    folder=p.parse_args().out
    paths=[folder/"ridge_far_moon.glb",folder/"ridge_near_moon.glb"]
    if not folder.is_dir() or any(f.exists() for f in paths):
        p.error("expected a directory without either output GLB")
    for path,d in zip(paths,(92,17)):
        with path.open("xb") as out:
            out.write(build(d))
        print(f"{path.name}: {path.stat().st_size} bytes; moon depth {d} m")


if __name__=="__main__":
    main()

