"""Call the existing BlendArMocap NX movie/pose and transfer pipeline headless.
No tracking or solver implementation here; only UI-less node scheduling and Blender bake/export.
"""
import argparse
import json
import logging
import math
from pathlib import Path
import sys
from types import SimpleNamespace

import addon_utils
import bpy

cli=argparse.ArgumentParser(description=__doc__)
cli.add_argument('--work',type=Path,required=True)
cli.add_argument('--input',type=Path,required=True)
cli.add_argument('--output',type=Path,required=True)
cli.add_argument('--action-name',required=True)
cli.add_argument('--prefs',type=Path,required=True)
args=cli.parse_args(sys.argv[sys.argv.index("--")+1:])
work=args.work.resolve(strict=True)
video=args.input.resolve(strict=True)
output=args.output.resolve()
if output.exists():
    raise SystemExit(f'Output already exists: {output}')
output.mkdir()
sys.path[:0]=[str(work/'verified-pydeps'),str(work)]
logging.basicConfig(level=logging.INFO,format='%(levelname)s %(message)s')
import cv2
import mediapipe
import numpy
import blendarmocap_nx as plugin
from blendarmocap_nx.src.cgt_mediapipe.cgt_mp_detection_operator import WM_CGT_MP_modal_detection_operator as Movie
from blendarmocap_nx.src.cgt_mediapipe.cgt_mp_core import cv_stream,mp_models
from blendarmocap_nx.src.cgt_core.cgt_utils import cgt_user_prefs

cgt_user_prefs.PREFERENCES_PATH = str(args.prefs.resolve(strict=True))

if (bpy.app.version != (4, 5, 10) or tuple(plugin.bl_info["version"]) != (1, 7, 3)
        or mediapipe.__version__ != "0.10.33" or cv2.__version__ != "5.1.0"
        or numpy.__version__ != "2.4.6"):
    raise RuntimeError("unexpected Blender/NX/MediaPipe/OpenCV/NumPy version")

mp_models.MODELS_DIR=work/'models'
assert (mp_models.MODELS_DIR/'pose_landmarker_full.task').stat().st_size>100000
print('NX_BENCH_VERSIONS',bpy.app.version_string,plugin.bl_info['version'],mediapipe.__version__,cv2.__version__,flush=True)
bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
rigify = addon_utils.enable('rigify',default_set=True,persistent=False)
assert rigify and tuple(rigify.bl_info['version']) == (0, 6, 10), 'expected Rigify 0.6.10'
assert 'FINISHED' in bpy.ops.object.armature_basic_human_metarig_add()
rig=bpy.context.object
rig.name='NX_BasicHuman'
rig.data.name='NX_BasicHumanSkeleton'
plugin.register()
scene=bpy.context.scene
scene.render.fps=24
scene.render.fps_base=1
scene.frame_start=1
scene.frame_set(1)
properties=scene.cgtinker_mediapipe
properties.detection_input_type='movie'
properties.enum_detection_type='POSE'
properties.mov_data_path=str(video)
properties.pose_model_complexity=1
properties.min_detection_confidence=.50
properties.key_frame_step=1
shim=SimpleNamespace(user=properties,report=lambda levels, text: print('NX',*levels,text,flush=True))
Movie.setup_leveling(shim)
stream=Movie.get_stream(shim)
# Preserve the stock OpenCV decoder and plugin preprocessing. Suppress only
# the UI's preview calls; run the same filter/retarget nodes below.
stream.draw=lambda: None
stream.exit_stream=lambda: False
fps=stream.capture.get(cv2.CAP_PROP_FPS)
frames=round(stream.capture.get(cv2.CAP_PROP_FRAME_COUNT))
assert abs(fps-24)<.01 and 12<=frames<=250,(fps,frames)
chain=Movie.get_chain(shim,stream)
assert chain and len(chain.nodes)>1
processed=[]
missed=[]
for frame in range(1,frames+1):
    data,_=chain.nodes[0].update([],frame)
    if not data:
        missed.append(frame)
        continue
    # Same plugin node chain as its movie modal with key_frame_step=1.
    for node in chain.nodes[1:]:
        data,_=node.update(data,frame)
    processed.append(frame)
stream.capture.release()
del chain
if len(processed)<12:
    raise RuntimeError(f'Only {len(processed)}/{frames} pose frames detected')
print(f'NX_POSES detected={len(processed)}/{frames}, missing={missed}',flush=True)
scene.frame_end=processed[-1]
scene.frame_start=processed[0]
scene.frame_set(scene.frame_start)
driver=bpy.data.collections.get('cgt_POSE')
assert driver is not None,'plugin did not create its pose driver collection'
mover=scene.cgtinker_transfer
mover.selected_rig=rig
mover.selected_driver_collection=driver
mover.transfer_types='Generic_MetaRig_Basic'
assert 'FINISHED' in bpy.ops.button.cgt_object_apply_properties()
constrained=[b.name for b in rig.pose.bones if b.constraints]
assert len(constrained)>=8,constrained
print(f'NX_TRANSFER controls={constrained}',flush=True)

bpy.ops.object.select_all(action='DESELECT')
rig.select_set(True)
bpy.context.view_layer.objects.active=rig
assert 'FINISHED' in bpy.ops.nla.bake(frame_start=scene.frame_start,frame_end=scene.frame_end,step=1,
    only_selected=False,visual_keying=True,clear_constraints=True,clear_parents=False,use_current_action=False,
    clean_curves=False,bake_types={'POSE'})
act=rig.animation_data.action
assert act
act.name=args.action_name
act.use_fake_user=True
frame_range=tuple(act.frame_range)
assert frame_range==(float(scene.frame_start),float(scene.frame_end)),frame_range
curves=list(act.layers[0].strips[0].channelbag(rig.animation_data.action_slot).fcurves)
animated=[]
for name in constrained:
    group=[f for f in curves if f.data_path.startswith(f'pose.bones["{name}"]')]
    span=max((max(k.co[1] for k in f.keyframe_points)-min(k.co[1] for k in f.keyframe_points) for f in group),default=0.)
    if span>.02: animated.append(name)
assert len(animated)>=6,animated

# After visual bake only the deform rig and Action are needed or delivered.
for obj in list(bpy.data.objects):
    if obj != rig: bpy.data.objects.remove(obj,do_unlink=True)
for action in list(bpy.data.actions):
    if action!=act: bpy.data.actions.remove(action,do_unlink=True)
for col in list(bpy.data.collections):
    if col.name.startswith('cgt_'): bpy.data.collections.remove(col)

# Read actual animation, do not derive/alter it: record variation in the
# baked foot paths (an in-place diagnostic, not a claim of ground lock).
foot={}
for name in ('foot.L','foot.R'):
    poses=[]
    for i in range(scene.frame_start,scene.frame_end+1):
        scene.frame_set(i)
        pb=rig.pose.bones.get(name)
        if pb:
            poses.append((rig.matrix_world @ pb.head).copy())
    if poses:
        delta=[round(max(p[d] for p in poses)-min(p[d] for p in poses),5) for d in range(3)]
        speed=[math.dist((a[0],a[1]),(b[0],b[1])) for a,b in zip(poses,poses[1:])]
        foot[name]={'whole_take_range_xyz_m':delta,'max_horizontal_step_m':round(max(speed,default=0),5)}

scene.frame_set(scene.frame_start)
bpy.context.preferences.filepaths.save_version=0
assert 'FINISHED' in bpy.ops.wm.save_as_mainfile(filepath=str(output/'nx-exercise.blend'),compress=True)
assert 'FINISHED' in bpy.ops.export_scene.fbx(filepath=str(output/'nx-exercise.fbx'),use_selection=True,
    object_types={'ARMATURE'},add_leaf_bones=False,bake_anim=True,bake_anim_use_nla_strips=False,
    bake_anim_use_all_actions=False,bake_anim_simplify_factor=0.)
report={'plugin_version':list(plugin.bl_info['version']),'blender':bpy.app.version_string,
    'fps':24,'input_file':video.name,'decoded_frames':frames,'tracked_frames':len(processed),
    'missed_frames':missed,'armature':rig.name,'action':act.name,'frame_range':list(frame_range),
    'skeletal_bones':list(rig.data.bones.keys()),'bone_count':len(rig.data.bones),
    'constrained_bones':constrained,'tracked_variable_bones':animated,'curve_count':len(curves),
    'total_keys':sum(len(f.keyframe_points) for f in curves),'foot_diagnostics':foot,
    'notes':['Body-only Generic_MetaRig_Basic plugin mapping.', 'Whole-clip foot movement is not contact-lock validation.']}
(output/'capture-report.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf8')
print('NX_BAKED_ACTION_OK',act.name,frame_range,'curves',len(curves),'keys',report['total_keys'],flush=True)

