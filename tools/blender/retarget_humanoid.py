"""
WaterEngine WE-A10: Generic Humanoid Skeleton Retargeting for Blender 4.x.
Maps common source animation skeletons (e.g., 3ds Max Bip001, Mixamo, Unity Humanoid)
onto target character rigs using rest-pose world-space rotational delta transfer,
then bakes deterministic keyframes directly onto the target armature's Action.
"""

import json
import os
import bpy
from mathutils import Matrix, Quaternion, Vector

# Canonical humanoid slot -> ordered candidate bone names (source & target).
# First match present in the armature wins.
HUMANOID_SLOTS = [
    ("hips", ["Bip001 Pelvis", "Hips", "mixamorig:Hips", "pelvis"]),
    ("spine", ["Bip001 Spine", "Spine", "mixamorig:Spine", "spine"]),
    ("chest", ["Bip001 Spine1", "Chest", "Spine1", "mixamorig:Spine1"]),
    ("upper_chest", ["Bip001 Spine2", "Upper Chest", "UpperChest", "Spine2", "mixamorig:Spine2"]),
    ("neck", ["Bip001 Neck", "Neck", "mixamorig:Neck", "neck"]),
    ("head", ["Bip001 Head", "Head", "mixamorig:Head", "head"]),
    # Left arm
    ("left_shoulder", ["Bip001 L Clavicle", "Left shoulder", "LeftShoulder", "Shoulder_L", "mixamorig:LeftShoulder"]),
    ("left_upper_arm", ["Bip001 L UpperArm", "Left arm", "LeftUpperArm", "UpperArm_L", "mixamorig:LeftArm"]),
    ("left_lower_arm", ["Bip001 L Forearm", "Left elbow", "LeftLowerArm", "LowerArm_L", "mixamorig:LeftForeArm"]),
    ("left_hand", ["Bip001 L Hand", "Left wrist", "LeftHand", "Hand_L", "mixamorig:LeftHand"]),
    # Right arm
    ("right_shoulder", ["Bip001 R Clavicle", "Right shoulder", "RightShoulder", "Shoulder_R", "mixamorig:RightShoulder"]),
    ("right_upper_arm", ["Bip001 R UpperArm", "Right arm", "RightUpperArm", "UpperArm_R", "mixamorig:RightArm"]),
    ("right_lower_arm", ["Bip001 R Forearm", "Right elbow", "RightLowerArm", "LowerArm_R", "mixamorig:RightForeArm"]),
    ("right_hand", ["Bip001 R Hand", "Right wrist", "RightHand", "Hand_R", "mixamorig:RightHand"]),
    # Left leg
    ("left_upper_leg", ["Bip001 L Thigh", "Left leg", "LeftUpperLeg", "UpperLeg_L", "mixamorig:LeftUpLeg"]),
    ("left_lower_leg", ["Bip001 L Calf", "Left knee", "LeftLowerLeg", "LowerLeg_L", "mixamorig:LeftLeg"]),
    ("left_foot", ["Bip001 L Foot", "Left ankle", "LeftFoot", "Foot_L", "mixamorig:LeftFoot"]),
    ("left_toes", ["Bip001 L Toe0", "Left toe", "LeftToes", "Toe_L", "mixamorig:LeftToeBase"]),
    # Right leg
    ("right_upper_leg", ["Bip001 R Thigh", "Right leg", "RightUpperLeg", "UpperLeg_R", "mixamorig:RightUpLeg"]),
    ("right_lower_leg", ["Bip001 R Calf", "Right knee", "RightLowerLeg", "LowerLeg_R", "mixamorig:RightLeg"]),
    ("right_foot", ["Bip001 R Foot", "Right ankle", "RightFoot", "Foot_R", "mixamorig:RightFoot"]),
    ("right_toes", ["Bip001 R Toe0", "Right toe", "RightToes", "Toe_R", "mixamorig:RightToeBase"]),
    # Left fingers
    ("left_thumb_1", ["Bip001 L Finger0", "Thumb0_L", "LeftHandThumb1"]),
    ("left_thumb_2", ["Bip001 L Finger01", "Thumb1_L", "LeftHandThumb2"]),
    ("left_thumb_3", ["Bip001 L Finger02", "Thumb2_L", "LeftHandThumb3"]),
    ("left_index_1", ["Bip001 L Finger1", "IndexFinger1_L", "LeftHandIndex1"]),
    ("left_index_2", ["Bip001 L Finger11", "IndexFinger2_L", "LeftHandIndex2"]),
    ("left_index_3", ["Bip001 L Finger12", "IndexFinger3_L", "LeftHandIndex3"]),
    ("left_middle_1", ["Bip001 L Finger2", "MiddleFinger1_L", "LeftHandMiddle1"]),
    ("left_middle_2", ["Bip001 L Finger21", "MiddleFinger2_L", "LeftHandMiddle2"]),
    ("left_middle_3", ["Bip001 L Finger22", "MiddleFinger3_L", "LeftHandMiddle3"]),
    ("left_ring_1", ["Bip001 L Finger3", "RingFinger1_L", "LeftHandRing1"]),
    ("left_ring_2", ["Bip001 L Finger31", "RingFinger2_L", "LeftHandRing2"]),
    ("left_ring_3", ["Bip001 L Finger32", "RingFinger3_L", "LeftHandRing3"]),
    ("left_little_1", ["Bip001 L Finger4", "LittleFinger1_L", "LeftHandPinky1"]),
    ("left_little_2", ["Bip001 L Finger41", "LittleFinger2_L", "LeftHandPinky2"]),
    ("left_little_3", ["Bip001 L Finger42", "LittleFinger3_L", "LeftHandPinky3"]),
    # Right fingers
    ("right_thumb_1", ["Bip001 R Finger0", "Thumb0_R", "RightHandThumb1"]),
    ("right_thumb_2", ["Bip001 R Finger01", "Thumb1_R", "RightHandThumb2"]),
    ("right_thumb_3", ["Bip001 R Finger02", "Thumb2_R", "RightHandThumb3"]),
    ("right_index_1", ["Bip001 R Finger1", "IndexFinger1_R", "RightHandIndex1"]),
    ("right_index_2", ["Bip001 R Finger11", "IndexFinger2_R", "RightHandIndex2"]),
    ("right_index_3", ["Bip001 R Finger12", "IndexFinger3_R", "RightHandIndex3"]),
    ("right_middle_1", ["Bip001 R Finger2", "MiddleFinger1_R", "RightHandMiddle1"]),
    ("right_middle_2", ["Bip001 R Finger21", "MiddleFinger2_R", "RightHandMiddle2"]),
    ("right_middle_3", ["Bip001 R Finger22", "MiddleFinger3_R", "RightHandMiddle3"]),
    ("right_ring_1", ["Bip001 R Finger3", "RingFinger1_R", "RightHandRing1"]),
    ("right_ring_2", ["Bip001 R Finger31", "RingFinger2_R", "RightHandRing2"]),
    ("right_ring_3", ["Bip001 R Finger32", "RingFinger3_R", "RightHandRing3"]),
    ("right_little_1", ["Bip001 R Finger4", "LittleFinger1_R", "RightHandPinky1"]),
    ("right_little_2", ["Bip001 R Finger41", "LittleFinger2_R", "RightHandPinky2"]),
    ("right_little_3", ["Bip001 R Finger42", "LittleFinger3_R", "RightHandPinky3"]),
]


def _bone_depth(bone):
    d = 0
    cur = bone.parent
    while cur is not None:
        d += 1
        cur = cur.parent
    return d


def resolve_bone_pairs(src_arm, dst_arm, custom_map_path=""):
    """Returns ordered list of (slot_name, src_bone_name, dst_bone_name) sorted parent-first."""
    src_names = {b.name for b in src_arm.data.bones}
    dst_names = {b.name for b in dst_arm.data.bones}

    pairs = []
    used_dst = set()

    if custom_map_path:
        with open(custom_map_path, "r", encoding="utf-8") as f:
            custom = json.load(f)
        for src_bn, dst_bn in sorted(custom.items()):
            if src_bn in src_names and dst_bn in dst_names and dst_bn not in used_dst:
                pairs.append((f"custom:{src_bn}", src_bn, dst_bn))
                used_dst.add(dst_bn)
    else:
        for slot, candidates in HUMANOID_SLOTS:
            src_hit = next((c for c in candidates if c in src_names), None)
            dst_hit = next((c for c in candidates if c in dst_names and c not in used_dst), None)
            if src_hit and dst_hit:
                pairs.append((slot, src_hit, dst_hit))
                used_dst.add(dst_hit)

    # Sort parent-first on target armature so world-space updates propagate cleanly.
    pairs.sort(key=lambda item: (_bone_depth(dst_arm.data.bones[item[2]]), item[2]))
    return pairs


def _world_quat(arm, bone_matrix_arm_space):
    return (arm.matrix_world @ bone_matrix_arm_space).to_quaternion().normalized()


def retarget_fbx_animation_to_armature(dst_arm, anim_fbx_path, custom_map_path="", clip_name=""):
    """
    Imports anim_fbx_path into the current scene, retargets its primary skeletal Action
    onto dst_arm via world-space rest-pose delta transfer, removes the imported source
    objects, and returns a deterministic report dictionary.
    """
    existing_objs = set(bpy.data.objects)
    existing_actions = set(bpy.data.actions)

    if "FINISHED" not in bpy.ops.import_scene.fbx(
        filepath=anim_fbx_path, automatic_bone_orientation=False, use_anim=True
    ):
        raise ValueError(f"Retarget animation FBX import failed: {anim_fbx_path}")

    new_objs = sorted([o for o in bpy.data.objects if o not in existing_objs], key=lambda o: o.name)
    new_actions = sorted([a for a in bpy.data.actions if a not in existing_actions], key=lambda a: a.name)
    src_arms = [o for o in new_objs if o.type == "ARMATURE"]
    if not src_arms:
        raise ValueError(f"No source armature found in animation FBX: {anim_fbx_path}")

    src_arm = src_arms[0]
    src_action = None
    if src_arm.animation_data and src_arm.animation_data.action:
        src_action = src_arm.animation_data.action
    elif new_actions:
        # Prefer non-Footsteps action if multiple exist.
        preferred = [a for a in new_actions if "Footsteps" not in a.name]
        src_action = preferred[0] if preferred else new_actions[0]
        if not src_arm.animation_data:
            src_arm.animation_data_create()
        src_arm.animation_data.action = src_action

    if not src_action:
        raise ValueError(f"No animation action found in: {anim_fbx_path}")

    pairs = resolve_bone_pairs(src_arm, dst_arm, custom_map_path)
    if len(pairs) < 6:
        raise ValueError(
            f"Too few matched humanoid bones ({len(pairs)}) between {src_arm.name} and {dst_arm.name}"
        )

    # Precompute rest-pose world-space quaternions and bind-pose rotational offsets.
    rest_offsets = {}
    src_hips_rest = None
    dst_hips_rest = None
    hips_pair = None
    for slot, src_bn, dst_bn in pairs:
        q_src_rest = _world_quat(src_arm, src_arm.data.bones[src_bn].matrix_local)
        q_dst_rest = _world_quat(dst_arm, dst_arm.data.bones[dst_bn].matrix_local)
        rest_offsets[dst_bn] = (q_src_rest.inverted() @ q_dst_rest).normalized()
        if slot == "hips":
            hips_pair = (src_bn, dst_bn)
            src_hips_rest = (src_arm.matrix_world @ src_arm.data.bones[src_bn].matrix_local).to_translation()
            dst_hips_rest = (dst_arm.matrix_world @ dst_arm.data.bones[dst_bn].matrix_local).to_translation()

    height_scale = 1.0
    if src_hips_rest is not None and dst_hips_rest is not None and abs(src_hips_rest.z) > 1e-4:
        height_scale = float(dst_hips_rest.z / src_hips_rest.z)

    # Prepare destination action & quaternion mode.
    action_name = clip_name or os.path.splitext(os.path.basename(anim_fbx_path))[0]
    dst_action = bpy.data.actions.new(name=action_name)
    if not dst_arm.animation_data:
        dst_arm.animation_data_create()
    dst_arm.animation_data.action = dst_action

    for _, _, dst_bn in pairs:
        pb = dst_arm.pose.bones[dst_bn]
        pb.rotation_mode = "QUATERNION"
        pb.rotation_quaternion = Quaternion((1.0, 0.0, 0.0, 0.0))
        pb.location = Vector((0.0, 0.0, 0.0))
        pb.scale = Vector((1.0, 1.0, 1.0))

    # Ensure mapped target bones are marked as deform so glTF export_def_bones keeps them
    # and their parent chain intact.
    for _, _, dst_bn in pairs:
        b = dst_arm.data.bones[dst_bn]
        while b is not None:
            b.use_deform = True
            b = b.parent

    f_start = int(round(src_action.frame_range[0]))
    f_end = int(round(src_action.frame_range[1]))
    if f_end < f_start:
        f_end = f_start

    scene = bpy.context.scene
    depsgraph = bpy.context.evaluated_depsgraph_get()
    prev_quats = {}

    dst_world_inv = dst_arm.matrix_world.inverted()

    for frame in range(f_start, f_end + 1):
        scene.frame_set(frame)
        depsgraph.update()

        # Track target bone world-space matrices computed in parent-first order.
        dst_world_rots = {}

        for slot, src_bn, dst_bn in pairs:
            src_pb = src_arm.pose.bones[src_bn]
            dst_pb = dst_arm.pose.bones[dst_bn]
            dst_bone = dst_arm.data.bones[dst_bn]

            q_src_cur = _world_quat(src_arm, src_pb.matrix)
            q_dst_world = (q_src_cur @ rest_offsets[dst_bn]).normalized()
            dst_world_rots[dst_bn] = q_dst_world

            # Compute parent world rotation on target armature.
            if dst_bone.parent is not None:
                p_name = dst_bone.parent.name
                if p_name in dst_world_rots:
                    q_parent_world = dst_world_rots[p_name]
                else:
                    q_parent_world = _world_quat(dst_arm, dst_arm.pose.bones[p_name].matrix)
                q_rest_rel = (
                    _world_quat(dst_arm, dst_bone.parent.matrix_local).inverted()
                    @ _world_quat(dst_arm, dst_bone.matrix_local)
                ).normalized()
            else:
                q_parent_world = dst_arm.matrix_world.to_quaternion().normalized()
                q_rest_rel = (
                    dst_arm.matrix_world.to_quaternion().normalized().inverted()
                    @ _world_quat(dst_arm, dst_bone.matrix_local)
                ).normalized()

            # pose_rot satisfies: q_parent_world * q_rest_rel * pose_rot = q_dst_world
            q_local = ((q_parent_world @ q_rest_rel).inverted() @ q_dst_world).normalized()
            if dst_bn in prev_quats and q_local.dot(prev_quats[dst_bn]) < 0.0:
                q_local = -q_local
            prev_quats[dst_bn] = q_local.copy()

            dst_pb.rotation_quaternion = q_local
            dst_pb.keyframe_insert(data_path="rotation_quaternion", frame=frame)

            if hips_pair and dst_bn == hips_pair[1] and src_hips_rest is not None:
                src_pos = (src_arm.matrix_world @ src_pb.matrix).to_translation()
                delta_world = (src_pos - src_hips_rest) * height_scale
                # Convert world delta into bone rest-local space.
                bone_world_rot = _world_quat(dst_arm, dst_bone.matrix_local)
                local_delta = bone_world_rot.inverted() @ delta_world
                dst_pb.location = local_delta
                dst_pb.keyframe_insert(data_path="location", frame=frame)

    source_action = src_action.name

    # Clean up imported source objects and actions so only the target rig remains.
    for obj in new_objs:
        bpy.data.objects.remove(obj, do_unlink=True)
    for act in new_actions:
        if act != dst_action and act.users == 0:
            bpy.data.actions.remove(act)

    fps = scene.render.fps
    fps_base = scene.render.fps_base
    duration_sec = float(max(0, f_end - f_start)) * fps_base / fps if fps > 0 else 0.0

    return {
        "source_file": os.path.basename(anim_fbx_path),
        "source_action": source_action,
        "fps_base": fps_base,
        "baked_action": dst_action.name,
        "matched_bone_count": len(pairs),
        "matched_slots": [slot for slot, _, _ in pairs],
        "frame_start": f_start,
        "frame_end": f_end,
        "fps": fps,
        "duration_sec": round(duration_sec, 5),
        "hips_height_scale": round(height_scale, 5),
    }
