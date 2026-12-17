"""Optional Blender 4.5 animation authoring panel. No game assets included.

A trusted launcher passes a data-only PROFILE appropriate for its rig and
active editable action. Always launch Blender with embedded scripts disabled.
Do not import profiles as Python or read executable paths from scene data.
"""
import math
import os
from pathlib import Path
import re
import sys
import uuid

import bpy
from mathutils import Quaternion, Vector
from bpy_extras.anim_utils import action_get_channelbag_for_slot
from bpy.props import EnumProperty, IntProperty, StringProperty, FloatProperty, BoolProperty

PROFILE = globals().get("PROFILE")
PREVIEW = globals().get("PREVIEW")
if not isinstance(PROFILE,dict) or PROFILE.get("schema") != 1:
    raise ValueError("An explicit animation profile with schema 1 is required.")
ACTION = PROFILE["editable_action"]
BONES = tuple(map(tuple,PROFILE["joints"]))
HANDS = PROFILE.get("hands",{})
GUARD_RULES = PROFILE.get("limits",{})
GROUPS = PROFILE.get("groups",{})
CATEGORY = "WaterEngine"
AXES = (("X","X","Local X"),("Y","Y","Local Y"),("Z","Z","Local Z"))
anchor_file = None
versions = None
work_rig = None
SAVED_NAME = re.compile(r"Animation Take [0-9a-f]{12}\.blend\Z")


def current():
    rig = bpy.data.objects.get(work_rig)
    if rig is None or rig.type != "ARMATURE" or rig.name not in bpy.context.view_layer.objects:
        raise ValueError("The configured armature is not in this scene.")
    ad = rig.animation_data
    if ad is None or ad.action is None or ad.action.name != ACTION or ad.action_slot is None:
        raise ValueError("This panel edits only the configured editable take. The original is read-only here.")
    tool = PROFILE.get("attachment")
    if tool and not any(o.parent == rig and o.parent_bone == tool["bone"] and o.name == tool["object"]
                        for o in bpy.context.scene.objects):
        raise ValueError("The configured attachment is missing.")
    return rig


def state():
    return bpy.context.window_manager.we_animation_tools


def stop():
    screen = bpy.context.screen
    if screen and screen.is_animation_playing:
        bpy.ops.screen.animation_cancel(restore_frame=False)


def goto(frame):
    sc = bpy.context.scene
    stop()
    discard_hand()
    sc.frame_set(min(sc.frame_end, max(sc.frame_start, frame)))


def select_joint(rig, name):
    if name not in rig.pose.bones:
        raise ValueError("The selected joint is absent in this rig.")
    if bpy.context.object != rig or rig.mode != "POSE":
        if bpy.context.object and bpy.context.object.mode != "OBJECT":
            bpy.ops.object.mode_set(mode="OBJECT")
        bpy.ops.object.select_all(action="DESELECT")
        rig.select_set(True)
        bpy.context.view_layer.objects.active = rig
        bpy.ops.object.mode_set(mode="POSE")
    for b in rig.data.bones:
        b.select = b.name == name
    bone = rig.data.bones[name]
    bone.hide = False
    rig.data.bones.active = bone


def frame_quaternion(p):
    if p.rotation_mode != "QUATERNION":
        raise ValueError("This pilot expects quaternion rotation keys.")
    return p.rotation_quaternion.copy().normalized()


def change(rig, bone, axis, degrees, radius):
    stop()
    sc = bpy.context.scene
    frame = sc.frame_current
    pose = rig.pose.bones[bone]
    v = tuple(float(axis == a) for a in "XYZ")
    affected = []
    first, last = max(sc.frame_start, frame-radius), min(sc.frame_end, frame+radius)
    try:
        for at in range(first, last+1):
            phase = abs(at-frame) / radius if radius else 0
            weight = (1+math.cos(math.pi*phase))/2
            if weight <= 1e-9:
                continue
            sc.frame_set(at)
            original = frame_quaternion(pose)
            affected.append((at, original @ Quaternion(v,math.radians(degrees)*weight)))
        for at, q in affected:
            sc.frame_set(at)
            record_rotation(rig,bone,at,q)
    finally:
        sc.frame_set(frame)
    return len(affected)


def updated(_state, _context):
    try:
        select_joint(current(),state().bone)
    except (RuntimeError, ValueError):
        # Loading turns can briefly lack a live context; operators report
        # validation errors explicitly when acting.
        pass


def load_last():
    pointer = versions/"latest.txt"
    if not pointer.is_file() or pointer.is_symlink() or pointer.stat().st_size > 100:
        return
    name = pointer.read_text(encoding="ascii").strip()
    if not SAVED_NAME.fullmatch(name):
        return
    candidate = versions/name
    if candidate.is_file() and not candidate.is_symlink() and candidate.resolve().parent == versions:
        bpy.ops.wm.open_mainfile(filepath=str(candidate), use_scripts=False)


HAND_NAMES=(("L","Left","Left hand"),("R","Right","Right hand"))
hand_preview=None
changing_hand=False


def hand_config(side):
    if side not in HANDS:
        raise ValueError("This hand has no configured finger rig.")
    return HANDS[side]


def digit_names(side):
    hand=HANDS.get(side)
    return [n for chain in hand["digits"] for n in chain]+hand["thumb"] if hand else []


def bones_for_hand(rig, side):
    names=digit_names(side)
    missing=[n for n in names if n not in rig.pose.bones]
    if missing:
        raise ValueError("Finger controls unavailable: " + ", ".join(missing))
    return names


def active_joint(rig):
    b=rig.data.bones.active
    if b is None or b.name not in {n for n,_ in BONES}:
        raise ValueError("Click a visible joint or choose one from the Joint menu.")
    return b.name


def action_rotation(rig, name, frame, original=False):
    ad=rig.animation_data
    if original:
        action=bpy.data.actions.get(PROFILE.get("original_action",""))
        if action is None or len(action.slots)!=1:
            raise ValueError("The original grip track is unavailable.")
        slot=action.slots[0]
    else:
        action,slot=ad.action,ad.action_slot
    bag=action_get_channelbag_for_slot(action,slot)
    if bag is None:
        raise ValueError("The assigned action has no keyframe channels.")
    path=rig.pose.bones[name].path_from_id("rotation_quaternion")
    curves=[bag.fcurves.find(path,index=k) for k in range(4)]
    if any(fc is None for fc in curves):
        raise ValueError("No verified rotation channel for " + name)
    return Quaternion(tuple(fc.evaluate(frame) for fc in curves)).normalized()


def pending_pose(rig):
    names=[n for n,_ in BONES]+digit_names("L")+digit_names("R")
    frame=bpy.context.scene.frame_current
    for n in names:
        b=rig.pose.bones.get(n)
        if b is not None:
            try:
                expected=action_rotation(rig,n,frame)
            except ValueError:
                continue
            if abs(frame_quaternion(b).dot(expected))<0.9999996:
                return True
    return False


def palm_geometry(rig, side):
    hand=hand_config(side)
    wrist=rig.data.bones[hand["wrist"]]
    idx,mid,_,lit=[rig.data.bones[c[0]].head_local for c in hand["digits"]]
    direction=(mid-wrist.head_local).normalized()
    inward=direction.cross(lit-idx).normalized()
    ref=Vector(hand["palm_inward"]).normalized()
    if inward.dot(ref)<0:
        inward.negate()
    if abs(inward.dot(ref))<.72:
        raise ValueError("This hand needs a calibrated palm axis.")
    return inward, wrist.head_local.lerp(mid,.62)+.024*inward


def protected_hand(side):
    return side in PROFILE.get("protected_hands",())


def check_joint_edit(name):
    if any(name in digit_names(side) for side in PROFILE.get("protected_hands",())):
        raise ValueError("Protected grip: use Key Hand Pose to restore the original only.")


def hand_coord(rig,side):
    inward,_=palm_geometry(rig,side)
    hand=hand_config(side)
    wrist=rig.data.bones[hand["wrist"]]
    idx,mid,_,lit=[rig.data.bones[c[0]].head_local for c in hand["digits"]]
    forward=(mid-wrist.head_local).normalized()
    across=lit-idx
    across=(across-forward*across.dot(forward)).normalized()
    return forward,across,inward


def four_finger_flex(rig,chain,i,inward,angle):
    b=rig.data.bones[chain[i]]
    child=rig.data.bones[chain[i+1]] if i+1<len(chain) else None
    aim=(child.head_local-b.head_local if child else b.head_local-b.parent.head_local).normalized()
    axis=aim.cross(inward)
    if axis.length_squared<1e-7:
        raise ValueError("Cannot resolve curl direction for "+b.name)
    local=b.matrix_local.to_3x3().inverted()@axis.normalized()
    return Quaternion(local.normalized(),math.radians(angle))


def outside_thumb(rig,side,amount):
    """First lift the thumb out of the closure path, then oppose across outside.

    Angles are configured for each rig by inspection; this does not solve skin
    collisions or claim to be a general-purpose human grip solver.
    """
    from mathutils import Matrix
    forward,across,inward=hand_coord(rig,side)
    # Neutral hand anatomy in a thumb->little, palm-side coordinate frame.
    # Proximal joint stays to the thumb side; distal segments cross toward
    # the index/middle finger only after getting below the flexing digits.
    hand=hand_config(side)
    full=hand["thumb_outside"]
    t=min(1,max(0,amount))
    lead=min(1,t/.62)
    # Move the base outward early to leave clearance. Cross the four digits
    # late rather than sealing them over the thumb.
    late=min(1,max(0,(t-hand['thumb_start'])/(1-hand['thumb_start'])))
    late=late*late*(3-2*late)
    parent_delta=Matrix.Identity(3)
    result={}
    for i,(a,b,c) in enumerate(full):
        name=hand["thumb"][i]
        bone=rig.data.bones[name]
        next_b=rig.data.bones[hand["thumb"][i+1]] if i+1<len(full) else None
        direction=(next_b.head_local-bone.head_local if next_b else bone.head_local-bone.parent.head_local).normalized()
        rest=bone.matrix_local.to_3x3()
        basis=parent_delta@rest
        aim=(a*forward+b*across+c*inward).normalized()
        if i==0:
            x,y,z=hand["thumb_lead"]
            stage=(x*forward+y*across+z*inward).normalized()
            target=direction.lerp(stage,lead).normalized().lerp(aim,late).normalized()
        else:
            target=(parent_delta@direction).lerp(aim,late).normalized()
        q=(rest.inverted()@direction).rotation_difference(basis.inverted()@target)
        result[name]=q
        parent_delta=basis@q.to_matrix()@rest.inverted()
    return result


def preview_hand(amount, report=True):
    global hand_preview
    rig=current()
    s=state()
    names=bones_for_hand(rig,s.hand)
    # Stop playback and restore an older hand preview before changing sides.
    # Do not overwrite an uncommitted native rotate on another joint.
    stop()
    frame=bpy.context.scene.frame_current
    if hand_preview and hand_preview[:2]!=(s.hand,frame):
        discard_hand()
    if hand_preview is None and pending_pose(rig):
        raise ValueError("Key or discard the current joint pose before previewing fingers.")
    inward,_=palm_geometry(rig,s.hand)
    edits={}
    close=amount/100
    if protected_hand(s.hand):
        # A protected hand may preview opening, but only keys the authored grip.
        for name in names:
            edits[name]=Quaternion().slerp(action_rotation(rig,name,frame,original=True),close)
    else:
        hand=hand_config(s.hand)
        four=min(1,close/hand["digits_full"])
        edits={n:Quaternion().slerp(four_finger_flex(rig,chain,i,inward,ang[i]),four)
               for chain,ang in zip(hand["digits"],hand["digits_angles"])
               for i,n in enumerate(chain)}
        edits.update(outside_thumb(rig,s.hand,close))
    for name,q in edits.items():
        rig.pose.bones[name].rotation_quaternion=q
    hand_preview=(s.hand,frame)
    if report:
        if protected_hand(s.hand):
            s.status=("Original grip." if amount>=99.99 else "Opening this hand is preview only.")
        else:
            s.status=f"Previewing {'left' if s.hand=='L' else 'right'} curl: {amount:.0f}%."


def discard_hand():
    global hand_preview
    if hand_preview is not None:
        rig=current()
        side,frame=hand_preview
        if frame==bpy.context.scene.frame_current:
            for name in bones_for_hand(rig,side):
                rig.pose.bones[name].rotation_quaternion=action_rotation(rig,name,frame)
        hand_preview=None


def hand_slider(s,_context):
    if changing_hand: return
    try:
        preview_hand(s.curl)
        if os.environ.get("WE_ANIM_TRACE_CURL")=="1": print(f"WE_ANIM_CURL {s.hand} {s.curl:.1f}",flush=True)
    except (RuntimeError,ValueError) as e:
        s.status=str(e)


def hand_changed(s,_context):
    global changing_hand
    if changing_hand: return
    try:
        discard_hand()
        bones_for_hand(current(),s.hand)
        s.status=("Original grip protected." if protected_hand(s.hand)
                  else "Drag Curl to test the free hand.")
        changing_hand=True
        s.curl=100 if protected_hand(s.hand) else 0
    except (RuntimeError,ValueError) as e:
        s.status=str(e)
    finally:
        changing_hand=False


def configure_gizmo(context,area):
    sp=area.spaces.active
    sp.show_gizmo=True
    sp.show_gizmo_tool=True
    sp.show_gizmo_object_translate=False
    sp.show_gizmo_object_scale=False
    sp.show_gizmo_object_rotate=False
    region=next((r for r in area.regions if r.type=="WINDOW"),None)
    if region is not None:
        with context.temp_override(area=area,region=region):
            bpy.ops.wm.tool_set_by_id(name="builtin.rotate")
    context.scene.transform_orientation_slots[0].type=context.window_manager.we_animation_tools.space


def gizmo_space(_self,context):
    context.scene.transform_orientation_slots[0].type=state().space



# Local FK rotation boundaries are calibrated in the profile per action and
# skeleton. They are not a general human anatomy, IK, or collision solver.
GUARD_NAME="WaterEngine | Calibrated Joint Guard"


def set_guards(rig,enabled):
    for name,axes in GUARD_RULES.items():
        b=rig.pose.bones[name]
        c=b.constraints.get(GUARD_NAME)
        if c is None:
            c=b.constraints.new("LIMIT_ROTATION")
            c.name=GUARD_NAME
        c.owner_space="LOCAL"
        c.euler_order="XYZ"
        c.use_transform_limit=True
        for axis in "xyz":
            pair=axes.get(axis)
            setattr(c,"use_limit_"+axis, pair is not None)
            if pair:
                setattr(c,"min_"+axis,math.radians(pair[0]))
                setattr(c,"max_"+axis,math.radians(pair[1]))
        c.mute=not enabled


def guard_changed(s,context):
    try:
        set_guards(current(),s.elbow_guard)
        s.status=f"Rotation guards: {len(GUARD_RULES)} joints." if s.elbow_guard else "Rotation guards off."
    except (RuntimeError,ValueError) as e:
        s.status=str(e)


def safe_rotation(rig,name,q):
    q=q.normalized()
    c=rig.pose.bones[name].constraints.get(GUARD_NAME)
    if name not in GUARD_RULES or c is None or c.mute:
        return q,False
    e=q.to_euler("XYZ")
    limited=False
    for i,axis in enumerate("xyz"):
        if getattr(c,"use_limit_"+axis):
            x=max(getattr(c,"min_"+axis),min(getattr(c,"max_"+axis),e[i]))
            if abs(e[i]-x)>1e-7:
                e[i]=x
                limited=True
    return (e.to_quaternion().normalized(),True) if limited else (q,False)


def rotation_curves(rig,name):
    ad=rig.animation_data
    bag=action_get_channelbag_for_slot(ad.action,ad.action_slot)
    path=rig.pose.bones[name].path_from_id("rotation_quaternion")
    return [bag.fcurves.find(path,index=i) for i in range(4)] if bag else [None]*4


def exact_key_points(rig,name,frame):
    return [next((k for k in fc.keyframe_points if abs(k.co.x-frame)<.0001),None)
            if fc else None for fc in rotation_curves(rig,name)]


def record_rotation(rig,name,frame,q):
    b=rig.pose.bones[name]
    expected,limited=safe_rotation(rig,name,q)
    previous=action_rotation(rig,name,frame)
    if previous.dot(expected)<0:
        expected.negate()
    keys=exact_key_points(rig,name,frame)
    unchanged=(all(k is not None for k in keys) and abs(previous.dot(expected))>=.9999999)
    b.rotation_quaternion=expected
    if not unchanged:
        if not b.keyframe_insert(data_path="rotation_quaternion",frame=frame,group=name):
            raise RuntimeError("The Action rejected this rotation key.")
    saved=exact_key_points(rig,name,frame)
    if not all(k is not None for k in saved):
        raise RuntimeError("Readback failed: a rotation channel is missing its key.")
    readback=Quaternion(tuple(k.co.y for k in saved)).normalized()
    if abs(readback.dot(expected))<.999999:
        raise RuntimeError("Readback failed: the stored key differs from the selected pose.")
    return unchanged,limited,readback


def update_key_message(context,name,frame,kind):
    s=state()
    s.last_key=f"{kind} | {name} @ F{frame}"
    s.status=s.last_key
    if context.area:
        context.area.tag_redraw()
    for win in context.window_manager.windows:
        for a in win.screen.areas:
            if a.type in {"VIEW_3D","DOPESHEET_EDITOR"}:
                a.tag_redraw()


def smooth_joint(rig,name,begin,end):
    if not (bpy.context.scene.frame_start<=begin<end<=bpy.context.scene.frame_end
            and end-begin>=2):
        raise ValueError("Pick two valid frames with at least one frame between them.")
    curves=rotation_curves(rig,name)
    if not all(curves):
        raise ValueError("This joint has no verified quaternion curves.")
    if not all(all(k is not None for k in exact_key_points(rig,name,f)) for f in (begin,end)):
        raise ValueError("Key this joint on both end frames before smoothing.")
    a=action_rotation(rig,name,begin)
    b=action_rotation(rig,name,end)
    if a.dot(b)<0:b.negate()
    # Preserve endpoint keys and outward Bezier handles even when Blender
    # recalculates automatic tangents after inserting interior keys.
    handles=[]
    for fc in curves:
        ks=list(fc.keyframe_points)
        snap=[(float(k.co.x),
               k.handle_left.copy() if k.co.x<=begin or k.co.x>end else None,
               k.handle_right.copy() if k.co.x<begin or k.co.x>=end else None)
              for k in ks if k.co.x<=begin or k.co.x>=end]
        handles.append(snap)
    values=[]
    before=a
    clipped=0
    for f in range(begin+1,end):
        n=(f-begin)/(end-begin)
        q=a.slerp(b,n*n*(3-2*n))
        q,guard=safe_rotation(rig,name,q)
        clipped+=int(guard)
        if before.dot(q)<0:q.negate()
        values.append((f,q))
        before=q
    # A rotation quaternion key is written only for this joint, inside the
    # chosen range. No deletion, no changes to other Action channels.
    for axis,fc in enumerate(curves):
        for f,q in values:
            point=next((k for k in fc.keyframe_points if abs(k.co.x-f)<.0001),None)
            if point is None:
                fc.keyframe_points.insert(f,q[axis],options={"FAST"})
            else:
                delta=q[axis]-point.co.y
                point.co.y=q[axis]
                point.handle_left.y+=delta
                point.handle_right.y+=delta
        fc.update()
        for t,left,right in handles[axis]:
            point=next(k for k in fc.keyframe_points if abs(k.co.x-t)<.0001)
            new_left=left if left is not None else point.handle_left.copy()
            new_right=right if right is not None else point.handle_right.copy()
            if (point.handle_left-new_left).length>1e-7 or (point.handle_right-new_right).length>1e-7:
                point.handle_left_type="FREE"
                point.handle_right_type="FREE"
                point.handle_left=new_left
                point.handle_right=new_right
    for f,q in values:
        if abs(q.dot(action_rotation(rig,name,f)))<.999999:
            raise RuntimeError(f"Could not verify the smoothed key at F{f}. Undo to restore the take.")
    return len(values),clipped


class WE_OT_SetRange(bpy.types.Operator):
    bl_idname="we_anim.set_range"
    bl_label="Set Range from Current Frame"
    end:bpy.props.BoolProperty(default=False)
    whole:bpy.props.BoolProperty(default=False)
    def execute(self,context):
        s=state()
        if self.whole:
            s.smooth_begin=context.scene.frame_start
            s.smooth_end=context.scene.frame_end
        elif self.end:s.smooth_end=context.scene.frame_current
        else:s.smooth_begin=context.scene.frame_current
        return {"FINISHED"}


def smoothing_targets(rig,s):
    if s.smooth_scope=="ACTIVE":
        return (active_joint(rig),)
    if s.smooth_scope=="SELECTED":
        return tuple(name for name,_ in BONES if rig.data.bones[name].select and not rig.data.bones[name].hide)
    return tuple(GROUPS[s.smooth_scope])


def smooth_multiple(rig,names,begin,end):
    names=tuple(dict.fromkeys(names))
    if not names:
        raise ValueError("No joints selected for smoothing.")
    for name in names:
        check_joint_edit(name)
        if name not in rig.pose.bones or not all(rotation_curves(rig,name)) or not all(
            all(k is not None for k in exact_key_points(rig,name,f)) for f in (begin,end)):
            raise ValueError(name+": key both endpoint frames first. No curves changed.")
    # Edit a temporary duplicate. A failed multi-joint batch cannot leave
    # part of the take modified. The safe original/reference action is separate.
    ad=rig.animation_data
    old,slot=ad.action,ad.action_slot
    work=old.copy()
    work.use_fake_user=False
    try:
        ad.action=work
        ad.action_slot=next(x for x in work.slots if x.identifier==slot.identifier)
        per_joint=[smooth_joint(rig,n,begin,end) for n in names]
    except Exception:
        ad.action=old
        ad.action_slot=slot
        bpy.data.actions.remove(work)
        raise
    old.name=ACTION+" / Prior Curves"
    work.name=ACTION
    work.use_fake_user=old.use_fake_user
    if old.users<=int(old.use_fake_user):
        old.use_fake_user=False
        bpy.data.actions.remove(old)
    return sum(k for k,_ in per_joint),sum(l for _,l in per_joint)


class WE_OT_Smooth(bpy.types.Operator):
    bl_idname="we_anim.smooth_joint"
    bl_label="Smooth Chosen Rotations"
    bl_options={"REGISTER","UNDO"}
    bl_description="Replace only in-between rotation keys for this scope. Keep endpoint poses."

    def invoke(self,context,event):
        s=state()
        return context.window_manager.invoke_confirm(self,event,title="Replace chosen in-between poses?",
            message=f"Frames {s.smooth_begin}-{s.smooth_end}; {s.smooth_scope}. The endpoints stay unchanged.")

    def execute(self,context):
        s=state()
        try:
            stop()
            rig=current()
            names=smoothing_targets(rig,s)
            if pending_pose(rig):
                raise ValueError("Key or discard the preview before smoothing.")
            f0,f1=s.smooth_begin,s.smooth_end
            count,n=smooth_multiple(rig,names,f0,f1)
            goto(context.scene.frame_current)
            label=names[0] if len(names)==1 else f"{len(names)} joints"
            msg=f"Smoothed {label}, F{f0}-{f1}: {count} keys / {n} limited"
            s.last_key=msg
            s.status=msg
            self.report({"INFO"},msg)
            print("WE_ANIM_SMOOTH "+msg,flush=True)
            return {"FINISHED"}
        except (ValueError,RuntimeError) as e:
            s.last_key=str(e)
            self.report({"ERROR"},str(e))
            return {"CANCELLED"}


class WE_State(bpy.types.PropertyGroup):
    bone: EnumProperty(items=[(name, label, name) for name,label in BONES], default=BONES[0][0], update=updated)
    axis: EnumProperty(items=AXES,default="Z")
    blend_radius: IntProperty(name="Blend Frames",description="Fade to the current animation across this many frames on each side",
                              default=6,min=0,max=24)
    space: EnumProperty(items=(("LOCAL","Local","Bone axes"),("GLOBAL","World","World axes")),default="LOCAL",update=gizmo_space)
    hand: EnumProperty(items=HAND_NAMES,default="L",update=hand_changed)
    curl: FloatProperty(name="Curl",min=0,max=100,default=0,subtype="PERCENTAGE",update=hand_slider)
    last_key: StringProperty(default="没有提交关键帧")
    elbow_guard: BoolProperty(name="Calibrated Joint Guards",default=True,update=guard_changed)
    show_smooth: BoolProperty(name="Smooth Between Frames",default=False)
    smooth_scope: EnumProperty(name="Scope",items=[("ACTIVE","Active joint","Default: change only the active joint"),("SELECTED","Selected joints","Use visible joints selected in Pose Mode; Shift-click to pick several")]+[(key,label.replace("_"," "),"Explicit rotation group") for key,label in ((k,k.title()) for k in GROUPS)],default="ACTIVE")
    smooth_begin: IntProperty(name="From",default=5,min=0,max=10000)
    smooth_end: IntProperty(name="To",default=10,min=0,max=10000)
    status: StringProperty(default="Click a joint and drag a colored ring.")


class WE_OT_Play(bpy.types.Operator):
    bl_idname = "we_anim.play"
    bl_label = "Play / Pause"

    def execute(self, context):
        if context.screen.is_animation_playing:
            stop()
        else:
            discard_hand()
            bpy.ops.screen.animation_play()
        return {"FINISHED"}


class WE_OT_Seek(bpy.types.Operator):
    bl_idname = "we_anim.seek"
    bl_label = "Move to Frame"
    step: IntProperty(default=0)
    frame: IntProperty(default=-1)

    def execute(self, context):
        target = self.frame if self.frame >= 0 else context.scene.frame_current+self.step
        goto(target)
        return {"FINISHED"}


class WE_OT_Nudge(bpy.types.Operator):
    bl_idname = "we_anim.nudge"
    bl_label = "Rotate and Key"
    bl_options = {"REGISTER","UNDO"}
    degrees: IntProperty(default=5,min=-5,max=5)

    def execute(self, context):
        s=state()
        try:
            rig=current()
            if pending_pose(rig):
                raise ValueError("Key or discard the preview before nudging.")
            target=active_joint(rig)
            check_joint_edit(target)
            n=change(rig,target,s.axis,self.degrees,s.blend_radius)
            s.status=f"Keyed {target} ({n} frames)."
            return {"FINISHED"}
        except (RuntimeError, ValueError) as e:
            self.report({"ERROR"},str(e))
            return {"CANCELLED"}


class WE_OT_Key(bpy.types.Operator):
    bl_idname = "we_anim.key_pose"
    bl_label = "Key Selected Rotation"
    bl_options = {"REGISTER","UNDO"}

    def execute(self, context):
        try:
            stop()
            rig=current()
            if hand_preview is not None:
                raise ValueError("Hand preview active. Use Key Hand Pose or Discard Pose.")
            name=active_joint(rig)
            check_joint_edit(name)
            frame=context.scene.frame_current
            before=frame_quaternion(rig.pose.bones[name])
            same,limited,_=record_rotation(rig,name,frame,before)
            kind="Limited / keyed" if limited else ("Already keyed" if same else "Key saved")
            update_key_message(context,name,frame,kind)
            self.report({"INFO"},f"{kind}: {name}, frame {frame}")
            print(f"WE_ANIM_KEY_BONE {name} frame={frame} result={kind}",flush=True)
            return {"FINISHED"}
        except (RuntimeError, ValueError) as e:
            state().last_key=str(e)
            self.report({"ERROR"},str(e))
            return {"CANCELLED"}


def save_new_version():
    stop()
    rig=current()
    if pending_pose(rig):
        raise ValueError("A pose is still in preview. Key it or discard it before saving.")
    if versions.exists() and (versions.is_symlink() or versions.resolve()!=versions):
        raise RuntimeError("The workshop save folder must not be redirected.")
    versions.mkdir(exist_ok=True)
    take=versions/("Animation Take "+uuid.uuid4().hex[:12]+".blend")
    if take.exists(): raise RuntimeError("Unexpected version name collision.")
    out=bpy.ops.wm.save_as_mainfile(filepath=str(take),check_existing=False,compress=True,copy=True)
    if "FINISHED" not in out or not take.is_file():
        raise RuntimeError("No Blender version was written.")
    temp=versions/("resume-"+uuid.uuid4().hex+".tmp")
    temp.write_text(take.name+"\n",encoding="ascii")
    os.replace(temp,versions/"latest.txt")
    state().status=f"Saved take {take.stem[-12:]}."
    print("WE_ANIM_SAVED "+str(take),flush=True)
    return take


class WE_OT_Save(bpy.types.Operator):
    bl_idname = "we_anim.save_version"
    bl_label = "Save New Version"
    bl_description = "Save a new editable .blend without changing the opened file or game preview"

    def execute(self, context):
        try:
            take=save_new_version()
            self.report({"INFO"},f"Saved {take.name}. No game preview files changed.")
            return {"FINISHED"}
        except (OSError, RuntimeError, ValueError) as e:
            state().status=str(e)
            self.report({"ERROR"},str(e))
            return {"CANCELLED"}


class WE_OT_ExportPreview(bpy.types.Operator):
    bl_idname="we_anim.export_preview"
    bl_label="Export to Sandbox Preview"
    bl_description="Save a new version and compare it against the original in a separate sandbox"

    def execute(self, context):
        if PREVIEW is None:
            return {"CANCELLED"}
        s=state()
        try:
            PREVIEW.check_ready()
            take=save_new_version()
            s.status="Exporting the saved animation to the sandbox..."
            PREVIEW.begin(take,s)
            return {"FINISHED"}
        except (OSError,RuntimeError,ValueError) as e:
            s.status=str(e)
            self.report({"ERROR"},str(e))
            return {"CANCELLED"}


class WE_OT_OpenPreview(bpy.types.Operator):
    bl_idname="we_anim.open_preview"
    bl_label="Open Last Sandbox Preview"

    def execute(self,context):
        if PREVIEW is None:
            return {"CANCELLED"}
        try:
            PREVIEW.open_last()
            return {"FINISHED"}
        except (OSError,RuntimeError,ValueError) as e:
            state().status=str(e)
            self.report({"ERROR"},str(e))
            return {"CANCELLED"}


class WE_OT_OpenWorkshopClip(bpy.types.Operator):
    bl_idname="we_anim.open_workshop_clip"
    bl_label="Open Another Editable Clip"
    clip: StringProperty()

    def invoke(self,context,event):
        if PREVIEW is None:
            return {"CANCELLED"}
        return context.window_manager.invoke_confirm(self,event,title="Open another clip in a new Blender window?",
            message="This window and its current take will stay open.")

    def execute(self,context):
        try:
            PREVIEW.open_clip(self.clip)
            return {"FINISHED"}
        except (OSError, RuntimeError, ValueError) as e:
            state().status=str(e)
            self.report({"ERROR"},str(e))
            return {"CANCELLED"}


class WE_OT_HandPreset(bpy.types.Operator):
    bl_idname="we_anim.hand_preset"
    bl_label="Preview Hand Preset"
    closed: bpy.props.BoolProperty(default=False)

    def execute(self,context):
        try:
            s=state()
            s.curl=100 if self.closed else 0
            preview_hand(s.curl)
            return {"FINISHED"}
        except (RuntimeError,ValueError) as e:
            self.report({"ERROR"},str(e))
            return {"CANCELLED"}


class WE_OT_KeyHand(bpy.types.Operator):
    bl_idname="we_anim.key_hand"
    bl_label="Key Hand Pose"
    bl_options={"REGISTER","UNDO"}

    def execute(self,context):
        global hand_preview
        try:
            rig=current()
            s=state()
            frame=context.scene.frame_current
            if hand_preview!=(s.hand,frame):
                raise ValueError("Preview a hand pose on this frame first.")
            if protected_hand(s.hand) and s.curl<99.99:
                raise ValueError("Release of a protected grip is preview only.")
            names=bones_for_hand(rig,s.hand)
            for n in names:
                if not rig.pose.bones[n].keyframe_insert(data_path="rotation_quaternion",frame=frame,group=n):
                    raise RuntimeError("Cannot key the finger "+n)
            hand_preview=None
            update_key_message(context,("Left hand" if s.hand=="L" else "Right hand"),frame,f"Keyed {len(names)} fingers")
            if not all(all(k is not None for k in exact_key_points(rig,n,frame)) for n in names):
                raise RuntimeError("Hand key readback failed.")
            print(f"WE_ANIM_KEY_HAND side={s.hand} frame={frame} joints={len(names)}",flush=True)
            return {"FINISHED"}
        except (RuntimeError,ValueError) as e:
            state().last_key=str(e)
            self.report({"ERROR"},str(e))
            return {"CANCELLED"}


class WE_OT_DiscardPose(bpy.types.Operator):
    bl_idname="we_anim.discard_pose"
    bl_label="Discard Unkeyed Pose"

    def execute(self,context):
        discard_hand()
        context.scene.frame_set(context.scene.frame_current)
        state().status="Restored the last keyed pose."
        return {"FINISHED"}


class WE_OT_FrameHand(bpy.types.Operator):
    bl_idname="we_anim.frame_hand"
    bl_label="Zoom to Hand"
    body:bpy.props.BoolProperty(default=False)

    def execute(self,context):
        try:
            rig=current()
            if context.area is None or context.area.type!="VIEW_3D":
                return {"CANCELLED"}
            s=state()
            side=s.hand
            name=hand_config(side)["wrist"]
            if self.body:
                target=Vector((0,0,.9))
                size=4.5
            else:
                a=rig.pose.bones[name]
                b=rig.pose.bones[hand_config(side)["digits"][1][1]]
                target=rig.matrix_world@a.head.lerp(b.head,.54)
                size=.61
            view=context.space_data.region_3d
            view.view_location=target
            view.view_distance=size
            return {"FINISHED"}
        except (RuntimeError,ValueError) as e:
            self.report({"ERROR"},str(e))
            return {"CANCELLED"}



class WE_OT_CurlTrack(bpy.types.Operator):
    bl_idname="we_anim.curl_track"
    bl_label="Drag Curl Track"
    bl_description="Open a real horizontal scrub track and drag to preview finger curl live"

    def bounds(self):
        x=max(25,(self.region.width-min(430,self.region.width-50))/2)
        return x,54,self.region.width-2*x,42

    def overlay(self):
        if bpy.context.region!=self.region:
            return
        import blf
        import gpu
        from gpu_extras.batch import batch_for_shader
        left, bottom, width, height=self.bounds()
        shader=gpu.shader.from_builtin("UNIFORM_COLOR")

        def rect(x,y,w,h,color):
            shader.bind()
            shader.uniform_float("color",color)
            batch=batch_for_shader(shader,"TRI_FAN",{"pos":((x,y),(x+w,y),(x+w,y+h),(x,y+h))})
            batch.draw(shader)

        gpu.state.blend_set("ALPHA")
        try:
            rect(left-12,bottom-28,width+24,height+58,(.04,.065,.09,.95))
            rect(left,bottom,width,height,(.16,.20,.25,1))
            percent=state().curl
            rect(left,bottom,percent*width/100,height,(.14,.52,.85,1))
            x=left+percent*width/100
            rect(x-3,bottom-3,6,height+6,(.92,.97,1,1))
            blf.size(0,15)
            blf.color(0,.95,.98,1,1)
            blf.position(0,left,bottom+height+8,0)
            blf.draw(0,f"Drag: OPEN  >  {'FIST' if not protected_hand(state().hand) else 'GRIP'}  |  {percent:.1f}%")
            blf.position(0,left,bottom-20,0)
            blf.draw(0,"Release = preview    Esc = cancel    Key Hand Pose = keep")
        finally:
            gpu.state.blend_set("NONE")

    def close(self,context,cancel=False):
        if self.handle is not None:
            bpy.types.SpaceView3D.draw_handler_remove(self.handle,"WINDOW")
            self.handle=None
        if cancel:
            try:
                discard_hand()
                if self.old_pending:
                    state().curl=self.old_value
                    preview_hand(self.old_value)
            except (RuntimeError,ValueError):
                pass
        if context.area:context.area.tag_redraw()

    def invoke(self,context,event):
        try:
            if context.area is None or context.area.type!="VIEW_3D":
                raise ValueError("The curl track needs an open 3D View.")
            rig=current()
            bones_for_hand(rig,state().hand)
            if hand_preview is None and pending_pose(rig):
                raise ValueError("Key or discard the joint pose before opening the curl track.")
            self.region=next(r for r in context.area.regions if r.type=="WINDOW")
            self.handle=bpy.types.SpaceView3D.draw_handler_add(self.overlay,(),"WINDOW","POST_PIXEL")
            self.dragging=False
            self.old_value=state().curl
            self.old_pending=hand_preview is not None
            context.window_manager.modal_handler_add(self)
            context.area.tag_redraw()
            return {"RUNNING_MODAL"}
        except (StopIteration,RuntimeError,ValueError) as e:
            state().status=str(e)
            self.report({"ERROR"},str(e))
            return {"CANCELLED"}

    def modal(self,context,event):
        if event.type in {"ESC","RIGHTMOUSE"}:
            self.close(context,cancel=True)
            return {"CANCELLED"}
        left,bottom,width,height=self.bounds()
        x,y=event.mouse_x-self.region.x,event.mouse_y-self.region.y
        was_release=event.type=="LEFTMOUSE" and event.value=="RELEASE"
        if event.type=="LEFTMOUSE" and event.value=="PRESS":
            if not (left-8<=x<=left+width+8 and bottom-8<=y<=bottom+height+8):
                self.close(context,cancel=True)
                return {"CANCELLED"}
            self.dragging=True
        if self.dragging and (event.type in {"MOUSEMOVE","INBETWEEN_MOUSEMOVE","LEFTMOUSE"}):
            amount=min(100,max(0,(x-left)*100/width))
            state().curl=amount
            # RNA update evaluates the real rig on each mouse event, not on
            # release. The optional QA log records the modal state separately.
            if os.environ.get("WE_ANIM_TRACE_CURL")=="1":
                print(f"WE_ANIM_DRAG {'UP' if was_release else 'HELD'} {amount:.1f}",flush=True)
            context.area.tag_redraw()
            if was_release:
                self.close(context)
                return {"FINISHED"}
        return {"RUNNING_MODAL"}



class WE_PT_AnimationTools(bpy.types.Panel):
    bl_label="WaterEngine Animation Tools"
    bl_idname="WE_PT_animation_tools"
    bl_space_type="VIEW_3D"
    bl_region_type="UI"
    bl_category=CATEGORY

    def draw(self, context):
        s=state()
        l=self.layout
        l.label(text=PROFILE.get("title","Animation Workshop"),icon="ARMATURE_DATA")
        guide=l.box()
        guide.label(text="选帧，再拖彩环（仅预览）",icon="INFO",translate=False)
        guide.label(text="关节存当前帧：Key Joint",translate=False)
        guide.label(text="手指存当前帧：Key Hand Pose",translate=False)
        guide.label(text="撤掉预览：Discard Pose",translate=False)
        guide.operator("we_anim.save_version",text="另存：Save New Version",icon="FILE_TICK")
        if PREVIEW is not None:
            guide.operator("we_anim.export_preview",text=getattr(PREVIEW,"export_label","Export to Sandbox Preview"),icon="EXPORT")
            if not getattr(PREVIEW,"return_to_workspace",False):
                guide.operator("we_anim.open_preview",icon="PLAY")
            guide.label(text=s.status)
            if PREVIEW.clip_choices:
                row=guide.row(align=True)
                for label in PREVIEW.clip_choices:
                    row.operator("we_anim.open_workshop_clip",text=label).clip=label
        b=l.box()
        b.label(text=f"1. Find a pose  |  Frame {context.scene.frame_current}")
        row=b.row(align=True)
        row.operator("we_anim.play",text="Pause" if context.screen.is_animation_playing else "Play",
                     icon="PAUSE" if context.screen.is_animation_playing else "PLAY")
        row.operator("we_anim.seek",text="-1").step=-1
        row.operator("we_anim.seek",text="+1").step=1
        row=b.row(align=True)
        for target,label in PROFILE.get("markers",()):
            row.operator("we_anim.seek",text=label).frame=target
        b=l.box()
        b.label(text="2. Drag a colored ring")
        b.prop(s,"bone",text="")
        try:
            b.label(text="Selected: "+active_joint(current()))
        except (RuntimeError,ValueError):
            b.label(text="Click a joint in the view.")
        b.row(align=True).prop(s,"space",expand=True)
        b.row(align=True).prop(s,"axis",expand=True)
        row=b.row(align=True)
        row.operator("we_anim.nudge",text="-5 deg").degrees=-5
        row.operator("we_anim.nudge",text="+5 deg").degrees=5
        b.prop(s,"blend_radius")
        row=b.row(align=True)
        row.operator("we_anim.key_pose",text="Key Joint",icon="KEY_HLT")
        row.operator("we_anim.discard_pose",text="Discard Pose")
        b.label(text=s.last_key,icon="KEY_HLT")
        b.prop(s,"elbow_guard")
        b=l.box()
        b.prop(s,"show_smooth",toggle=True)
        if s.show_smooth:
            row=b.row(align=True)
            row.prop(s,"smooth_begin")
            row.operator("we_anim.set_range",text="Set").end=False
            row=b.row(align=True)
            row.prop(s,"smooth_end")
            row.operator("we_anim.set_range",text="Set").end=True
            b.operator("we_anim.set_range",text="Use Clip Range").whole=True
            b.prop(s,"smooth_scope")
            b.operator("we_anim.smooth_joint")
        b=l.box()
        b.label(text="3. Fingers")
        b.enabled=bool(HANDS)
        b.row(align=True).prop(s,"hand",expand=True)
        row=b.row(align=True)
        row.operator("we_anim.hand_preset",text="Open Hand").closed=False
        row.operator("we_anim.hand_preset",text="Fist" if not protected_hand(s.hand) else "Original Grip").closed=True
        b.operator("we_anim.curl_track",icon="ARROW_LEFTRIGHT")
        slider=b.row()
        slider.scale_y=1.55
        slider.prop(s,"curl",text="Open - Fist" if not protected_hand(s.hand) else "Open - Grip",slider=True)
        row=b.row(align=True)
        row.operator("we_anim.frame_hand",text="Zoom Hand").body=False
        row.operator("we_anim.frame_hand",text="Whole Body").body=True
        b.operator("we_anim.key_hand",icon="KEY_HLT")
        if "fingers" in s.last_key: b.label(text=s.last_key,icon="KEY_HLT")
        if protected_hand(s.hand): b.label(text="Protected: only original grip can be keyed.")
        b=l.box()
        b.label(text="4. Keep both versions")
        row=b.row()
        row.scale_y=1.4
        row.operator("we_anim.save_version",icon="FILE_TICK")
        b.label(text="Game preview does not auto-update.")
        b.label(text=s.status)


CLASSES=(WE_State, WE_OT_Play,WE_OT_Seek,WE_OT_Nudge,WE_OT_Key,WE_OT_Save,
         WE_OT_HandPreset,WE_OT_KeyHand,WE_OT_DiscardPose,WE_OT_FrameHand,WE_OT_SetRange,WE_OT_Smooth,WE_OT_CurlTrack,WE_OT_ExportPreview,WE_OT_OpenPreview,WE_OT_OpenWorkshopClip,WE_PT_AnimationTools)


def focus():
    # Activate after Blender has drawn the sidebar categories.
    for win in bpy.context.window_manager.windows:
        for area in win.screen.areas:
            if area.type!="VIEW_3D": continue
            area.spaces.active.show_region_ui=True
            for region in area.regions:
                if region.type=="UI":
                    try:
                        region.active_panel_category=CATEGORY
                    except (RuntimeError,AttributeError,ValueError):
                        pass
            try:
                configure_gizmo(bpy.context,area)
            except (RuntimeError,AttributeError,ValueError):
                pass
            area.tag_redraw()
    return None


def layout(rig):
    if bpy.app.background:
        return
    # Use Layout's large central viewport and timeline, not the crowded
    # multi-view Animation workspace. Everything here is instance-limited.
    ws=bpy.data.workspaces.get("Layout")
    for win in bpy.context.window_manager.windows:
        if ws is not None: win.workspace=ws
        for area in win.screen.areas:
            if area.type!="VIEW_3D": continue
            sp=area.spaces.active
            sp.show_region_ui=True
            sp.overlay.show_floor=False
            sp.overlay.show_axis_x=False
            sp.overlay.show_axis_y=False
            sp.overlay.show_cursor=False
            sp.shading.type="SOLID"
            sp.shading.color_type="TEXTURE"
            sp.shading.light="STUDIO"
            sp.region_3d.view_location=(0,0,.9)
            sp.region_3d.view_distance=4.5
            sp.region_3d.view_perspective="ORTHO"
            sp.region_3d.view_rotation=Quaternion((1.,0.,0.),math.radians(80))
    # Only make the handful of editing bones visible (not 180 controls).
    visible={name for name,_label in BONES}
    for bone in rig.data.bones:
        bone.hide=bone.name not in visible
    select_joint(rig,state().bone)
    bpy.app.timers.register(focus,first_interval=.35)
    bpy.app.timers.register(focus,first_interval=1.2)


def clear_preview_on_frame(scene,*_rest):
    global hand_preview
    if hand_preview is not None and scene.frame_current!=hand_preview[1]:
        hand_preview=None


def start(resume=True,source_anchor=None):
    global anchor_file,versions,work_rig
    anchor_file=(Path(source_anchor) if source_anchor else Path(bpy.data.filepath)).resolve()
    if anchor_file.suffix!=".blend" or not anchor_file.is_file():
        raise ValueError("WaterEngine Animation Tools requires a saved editable .blend.")
    versions=anchor_file.parent/"Animation Tool Saves"
    if versions.is_symlink() or (versions.exists() and versions.resolve()!=versions):
        raise ValueError("The workshop save folder must not be redirected.")
    if resume:
        load_last()
    rigs=[o for o in bpy.context.scene.objects if o.type=="ARMATURE"]
    if len(rigs)!=1: raise ValueError("Expected one configured armature.")
    work_rig=rigs[0].name
    rig=current()
    missing = (set(n for n,_ in BONES)|set(GUARD_RULES)|set(digit_names("L"))|set(digit_names("R"))) - set(rig.pose.bones.keys())
    if missing: raise ValueError("Profile does not fit this armature: "+", ".join(sorted(missing)))
    for cls in CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.WindowManager.we_animation_tools=bpy.props.PointerProperty(type=WE_State)
    bpy.context.scene.tool_settings.use_keyframe_insert_auto=False
    set_guards(rig,state().elbow_guard)
    bpy.app.handlers.frame_change_post.append(clear_preview_on_frame)
    layout(rig)
    print("WE_ANIM_V5_READY "+bpy.data.filepath+" / "+ACTION,flush=True)


if __name__=="__main__":
    start()

