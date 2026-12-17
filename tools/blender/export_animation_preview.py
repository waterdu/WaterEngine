"""Offline GLB comparison exporter. Called by a trusted local launcher.

Only reads the opened, user-selected take and exports the specified reference
and edited actions to a caller-owned scratch location. Run Blender with
embedded scripts disabled. Does not save or change its source .blend.
"""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

import bpy
from bpy_extras.anim_utils import action_get_channelbag_for_slot


def action_fingerprint(action, slot):
    bag=action_get_channelbag_for_slot(action,slot)
    if bag is None:
        raise ValueError("Action has no verified channel bag.")
    data = sorted((str(c.data_path), int(c.array_index), [
        (list(k.co),list(k.handle_left),list(k.handle_right),k.interpolation,k.easing)
        for k in c.keyframe_points]) for c in bag.fcurves)
    return hashlib.sha256(json.dumps(data,separators=(",",":")).encode("utf8")).hexdigest()


def export(out, original, editable, proof=None, socket=None, expected_duration=None):
    scene=bpy.context.scene
    rig_list=[o for o in scene.objects if o.type=="ARMATURE"]
    if len(rig_list)!=1:
        raise ValueError("Expected one editable armature in the sandbox.")
    rig=rig_list[0]
    ad=rig.animation_data
    old=bpy.data.actions.get(original)
    take=bpy.data.actions.get(editable)
    if old is None or take is None or old==take or ad is None or ad.action!=take or not ad.action_slot or len(old.slots)!=1:
        raise ValueError("Expected distinct original and active editable Action slots.")
    oslot,eslot=old.slots[0],ad.action_slot
    fingerprint=action_fingerprint(old,oslot)
    if proof and fingerprint!=proof:
        raise ValueError("The original comparison action changed. Restore an untouched baseline.")
    for a in (old,take):
        if abs(a.frame_range[0]-scene.frame_start)>1e-4 or abs(a.frame_range[1]-scene.frame_end)>1e-4:
            raise ValueError("The action range no longer matches the reference. Review the timeline.")
    fps=scene.render.fps/scene.render.fps_base
    duration=(scene.frame_end-scene.frame_start)/fps
    if expected_duration is not None and abs(expected_duration-duration)>1e-4:
        raise ValueError("The requested export changed the reference duration.")
    if socket:
        obj=bpy.data.objects.get(socket[0])
        if obj is None or obj.type!="MESH" or obj.parent!=rig or obj.parent_bone!=socket[1] or len(obj.data.vertices)<3:
            raise ValueError("The configured comparison attachment is missing.")
    original_fns=action_fingerprint(take,eslot)
    if out.exists() or not out.parent.is_dir() or out.suffix!=".glb":
        raise ValueError("Preview output must be a fresh .glb in the designated sandbox.")
    for o in scene.objects:
        if o.type=="MESH":
            o.hide_set(False)
    if bpy.context.object and bpy.context.object.mode!="OBJECT":
        bpy.ops.object.mode_set(mode="OBJECT")
    for track in list(ad.nla_tracks):
        ad.nla_tracks.remove(track)
    ad.action=None
    for a,slot in ((old,oslot),(take,eslot)):
        track=ad.nla_tracks.new()
        track.name=a.name
        strip=track.strips.new(a.name,scene.frame_start,a)
        strip.action_slot=slot
    result=bpy.ops.export_scene.gltf(filepath=str(out),export_format="GLB",export_animations=True,
        export_animation_mode="NLA_TRACKS",export_frame_range=True,
        export_force_sampling=True,export_optimize_animation_size=True)
    if result!={"FINISHED"}:
        raise RuntimeError("Blender did not finish exporting.")
    with out.open("rb") as glb:
        magic,rev,total=struct.unpack("<4sII",glb.read(12))
        length,jtag=struct.unpack("<I4s",glb.read(8))
        if (magic,rev,total,jtag)!=(b"glTF",2,out.stat().st_size,b"JSON"):
            raise RuntimeError("Preview GLB header validation failed.")
        model=json.loads(glb.read(length))
    animations=model.get("animations",[])
    if {a["name"] for a in animations}!={original,editable} or len(animations)!=2 or not model.get("skins"):
        raise RuntimeError("Preview clips or skeleton failed to round-trip.")
    acc=model["accessors"]
    for clip in animations:
        secs=max(float(acc[q["input"]]["max"][0]) for q in clip["samplers"])
        if abs(secs-duration)>1e-4:
            raise RuntimeError("Preview clip duration changed.")
    if socket and not any(n.get("name")==socket[0] and "mesh" in n for n in model["nodes"]):
        raise RuntimeError("Preview is missing the attached mesh.")
    return {"referenceFingerprint":fingerprint,"editFingerprint":original_fns,"seconds":duration,
            "fps":fps,"clips":[original,editable],"source":Path(bpy.data.filepath).name}


def main():
    p=argparse.ArgumentParser()
    p.add_argument("--out",required=True,type=Path)
    p.add_argument("--reference",required=True)
    p.add_argument("--edit",required=True)
    p.add_argument("--reference-proof")
    p.add_argument("--duration",type=float)
    p.add_argument("--socket",nargs=2)
    a=p.parse_args(sys.argv[sys.argv.index("--")+1:])
    report=export(a.out,a.reference,a.edit,a.reference_proof,a.socket,a.duration)
    print("WE_PREVIEW_META "+json.dumps(report),flush=True)


if __name__=="__main__":
    main()
