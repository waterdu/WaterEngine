# Windows character stage (character-stage-v1)

This opt-in path animates **cinematic scene_models**, not battle actors, runtime gameplay simulation, or the single-character menu preview. Existing scene_models stay on the stock animation path unless the cue has a stage field. Check the desktop Runner build-info for character-stage-v1 before authoring this optional payload.

## Author the input rig

1. Export an embedded glTF 2.0 GLB with uniquely named joints, skinned mesh nodes and animated nodes, and separate uniquely named clips (for example: Idle, Walk, Canter, Run). Use STEP/LINEAR tracks for this stage path; sample Blender Bézier curves into linear keys at export. The file may still load and animate through the ordinary Filament path if it has unsupported stage features. The Windows stage adapter currently does **not** drive animated morph weights; use the ordinary path for those assets.
2. Make the action cycles start on compatible gait phases. Phase lock maps the same normalized cycle fraction when the two clip durations differ; it does not add foot IK or correct a badly authored gait.
3. Create real bones for named attachment points in the rig, not merely mesh vertex landmarks. In the worked example the mount has Saddle, Bit.L and Bit.R and the rider has Hand.L and Hand.R. Author the stock child positions so a missing or rejected socket has a useful fallback. Models and local bone transforms use the exported glTF axes; attachment offsets are meters.

## Author one staged shot

Add the registered fighter-model IDs to your normal preview scene_models list. Submit cue.tick explicitly on every frame or drive it from a show timeline. Optional stage_pose fields: layer_clip (exact, case-sensitive GLB clip name), blend_percent 0–100, phase_ticks −36000–36000 at 60Hz, speed_percent 25–250 (100 default), and phase_lock (true default). Missing layer with a nonzero blend is rejected. Omit weights to blend every bone; when supplied the dense list of up to 32 unique {bone, percent} entries is **sparse**, with unlisted nodes using zero overlay weight. If a registered stage clip or named weight cannot bind, keep the original clip/instance placement instead of guessing a substitute bone.

    {id=1,model=1,x=-1.24,y=.04,z=.75,clip="Walk",tick=t,
     stage_pose={layer_clip="Canter",blend_percent=63,phase_ticks=0,speed_percent=107,
                 far_distance_cm=745,far_stride=4}}
    {id=4,model=2,x=.03,y=-.085,z=.043,clip="Canter",tick=t,
     stage_pose={layer_clip="Walk",blend_percent=26,phase_ticks=2},
     stage_socket={parent=1,bone="Saddle",inherit_rotation=false},
     stage_links={{preset="rein_left",bone="Hand.L",other=1,other_bone="Bit.L",
                   sag_cm=11,width_cm=2,samples=14}}}

The optional stage_socket binds the child to the parent's evaluated joint in the same tick. Parent is another **cue ID**, not a model ID. By default it inherits only bone position; write child yaw separately. Set inherit_rotation=true for the full exported socket transform (including parent scale), useful for a weapon or rigid accessory. No self/cyclic/chain attachment is applied; this stage contract is one hop. A missing parent, missing bone, or inactive stage parent leaves the unchanged child cue transform.

The optional stage_links list (0 when omitted; 1–2 when present) samples from the source cue's named bone to another cue's bone, after the attachments. It requires stage_pose on the source and live evaluated endpoints. Register a distinct flow_ribbons preset per visible strand; use its existing material parameters. An explicitly authored ordinary flow cue of the same preset takes precedence; roster order resolves stage-only duplicates. Range: 2–24 samples (12 default), 0–200 cm downward sag (10 default), 1–20 cm width (2 default). If either bone or the range is invalid there is no strand. Reins are reusable depth-tested crossed ribbon geometry, not a rope physics solver/collision object or a round skinned tube.

## Limits and validation

A role/material pool loads the clip set once. CPU stage animation is evaluated in bounded reusable storage and uses the same sample for the skin and bone attachments. Stage asset source is capped at 12 MiB, 256 nodes, 32 clips, up to 255 joints per skin, 16 skinned mesh nodes, two first-time stage-pool parses per frame and 32 successful stage poses per frame. Later cues fall back to the ordinary presentation path. Optional far_stride is 1, 2, 4 or 8; values above one require far_distance_cm in 1–10000. The far group holds the previous sample tick boundary to reduce sampling and blend work, not the number of underlying rendered vertices. Ordinary Flow Ribbon capacity remains eight simultaneous presets across both paths.

Use TAA off, dithering off and PCF for exact screenshot comparisons. The two original authored scenes, Lua positive/negative tests, native expected coordinates, and same-tick frame gates are in tests/fixtures/w14-character-stage and runner.character_stage. A benchmark is scoped to the recorded Windows device and recipe, not Android performance. Multiple simultaneous independent facial morph tracks, animated-object exposure sampling on staged bones, a generic procedural gait solver/foot IK, and arbitrary large crowd LOD are outside this version.

