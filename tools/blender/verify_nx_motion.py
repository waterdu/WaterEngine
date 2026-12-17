"""Read back the baked Action and the exported FBX; no editing or solving."""
import json
from pathlib import Path
import statistics
import sys
import bpy

root=Path(sys.argv[-1]).resolve()
report=json.loads((root/'capture-report.json').read_text(encoding='utf8'))
bpy.ops.wm.open_mainfile(filepath=str(root/'nx-exercise.blend'),load_ui=False,use_scripts=False)
rig=bpy.data.objects[report['armature']]
action=rig.animation_data.action
assert action.name==report['action']
assert list(rig.data.bones.keys())==report['skeletal_bones']
assert len(bpy.data.objects)==1 and len(bpy.data.actions)==1
assert not any(b.constraints for b in rig.pose.bones)
assert not rig.animation_data.drivers
assert bpy.context.scene.render.fps==24
def angles(frames):
    samples={}
    names=('spine.003','upper_arm.L','forearm.L','upper_arm.R','forearm.R')
    for i in frames:
        bpy.context.scene.frame_set(i)
        samples[i]={n:rig.pose.bones[n].matrix_basis.to_quaternion().normalized() for n in names}
    return {n:[samples[i][n].rotation_difference(samples[i-1][n]).angle for i in range(frames[0]+1,frames[-1]+1)]
            for n in names}
start,end=map(int,report['frame_range'])
a=angles(list(range(start,end+1)))
per_frame=[sum(a[n][i] for n in a) for i in range(end-start)]
print('BLEND_ACTION_READBACK_OK',rig.name,action.name,(start,end),'independent_action_count',len(bpy.data.actions))
for span in (12,18,24):
    candidates=[(sum(per_frame[i:i+span-1]),i) for i in range(len(per_frame)-span+2)]
    score,left=max(candidates)
    print('UPPER_BODY_MOTION_WINDOW frames',left+start,left+start+span-1,'summed_angular_travel_rad',round(score,3))
print('ARM_STEP_ANGULAR_TRAVEL', {k:round(sum(v),3) for k,v in a.items()})

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.scene.render.fps=24
assert 'FINISHED' in bpy.ops.import_scene.fbx(filepath=str(root/'nx-exercise.fbx'),use_anim=True)
armatures=[o for o in bpy.data.objects if o.type=='ARMATURE']
assert len(armatures)==1
imported=armatures[0]
assert set(imported.data.bones.keys())==set(report['skeletal_bones'])
acts=list(bpy.data.actions)
assert len(acts)==1
fa=acts[0]
f0,f1=tuple(fa.frame_range)
assert abs((f1-f0)-(end-start))<1e-3,(f0,f1,start,end)
slot=fa.slots[0]
fcurves=list(fa.layers[0].strips[0].channelbag(slot).fcurves)
vary=[f.data_path for f in fcurves if len(f.keyframe_points)>3 and max(k.co[1] for k in f.keyframe_points)-min(k.co[1] for k in f.keyframe_points)>.02]
assert len(set(vary))>=6
print('FBX_ACTION_READBACK_OK', imported.name,fa.name, 'range',(f0,f1),'bones',len(imported.data.bones),'curves',len(fcurves),'varying_channels',len(set(vary)))

