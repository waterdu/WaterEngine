# Character contacts for ordinary GLB rigs (desktop)
 
The existing staged-preview actor can add up to four two-segment contacts and one constrained look direction. This is a presentation solve after W14's local pose blend, before palette and socket composition. It observes the explicit actor sample tick; it neither creates collision or gameplay state nor reads the previous frame. Omit contacts to preserve the normal staged and legacy paths. The desktop build exposes character-contacts-v1 in --build-info. Android and combat/legacy fighter animation support is not implied.
 
- At scene_models[].stage_pose.contacts.limbs, list one to four exact records: upper, lower and tip are three consecutive named GLB nodes (direct parent links); target is a StageContactTarget; pole is a nonzero actor-model direction for the preferred knee/elbow side. Optional weight_percent defaults to 100, range 0–100. Use 0 when the contact is released, ramp in/out during the planted period. An authored pole nearly collinear with the chain uses the current bend or a stable fallback; explicitly choose a clear pole for production. Chains must be in separate branches (each upper neither ancestor nor descendant of another active upper/aim bone).
- Target is {point={x,y,z}} in actor model-space meters, +Y up; coordinates each ±20. Optional bone is a unique bound GLB marker node; when present its pre-solve model matrix transforms point as a local offset. Marker can itself be animated. Physical world point, stage transforms, different model IDs, ground surfaces and weapon pose authoring are not inferred. If querying terrain externally, the Lua author converts the recognized plant point to actor model space. To pin a foot, set its ankle/foot pivot above the intended sole contact by the exported shoe offset and use the matching tilt; pin the actual timing, not every airborne frame. Two hands may reference two named grip nodes on the same authored item or two model-space targets computed by Lua. Never put those reference markers under the chain being solved if they are intended to be independent world anchors.
- Optional tip_axis/goal_axis must be present together, non-zero. They align one axis around the tip's unchanged pivot; tip_axis is expressed in that bone's local frame and goal_axis in model space. This is not a complete wrist twist or toe-roll constraint. For a planar sole whose model-space up is +Y, use the GLB foot's actual local sole normal as tip_axis and (0,1,0) as goal_axis.
- Optional contacts.aim selects bone, look target and nonzero local forward. weight_percent defaults to 100 (0–100), max_degrees defaults to 75 (0–180). The correction is capped relative to the incoming animation, not an authored world rotation. All direction-vector coordinates are finite and each within ±4.
- An unreachable but valid target clamps within chain lengths. A wrong/missing topology, invalid marker, a zero-length limb, non-uniform/negative scale in a solved ancestor, overlap, or unusable pose falls back to the original *staged* animation (no half-applied frame); inspect RUNNER_CHARACTER_CONTACTS when using desktop diagnostics/capture. Far pose stride and actor-cap fallback remain inherited from stage_pose. This leaves arbitrary twist chains, terrain raycasts, automatic gait detection, procedural control for legacy actors and mobile out of scope.
- StagePoseContacts is optional and visual-only; no WCS/Pro rig or Blender runtime is required. Unknown portal data or invalid field structures are rejected by set_ui_frame with invalid_scene_models. Positive acceptance, bad shape/axes/range, unknown asset joint fallback, fixed-tick re-evaluation, skin/socket alignment, and opt-out are regression tested.
 
## Minimal author example
 
    local vec = function(x, y, z) return {x=x,y=y,z=z} end
    local function mark(name) return {bone=name,point=vec(0,0,0)} end
    local actor = {id=7,model=1,x=0,y=0,z=0,tick=120,clip="ContactSweep",
      stage_pose={contacts={
        limbs={
          {upper="Hip.L",lower="Knee.L",tip="Foot.L",target=mark("plant_left"),
           pole=vec(0,0,1),tip_axis=vec(0,1,0),goal_axis=vec(0,1,0),weight_percent=100},
          {upper="Shoulder.L",lower="Elbow.L",tip="Hand.L",target=mark("grip_left"),pole=vec(-1,0,0)},
          {upper="Shoulder.R",lower="Elbow.R",tip="Hand.R",target=mark("grip_right"),pole=vec(1,0,0)}
        },
        aim={bone="Head",target=mark("sight"),forward=vec(0,0,-1),max_degrees=35}
      }}}
    assert(engine.set_ui_frame({{kind="rect",x=0,y=0,w=1,h=1,color="#00000000"}},true,
      {preview_arena="stage",scene_models={actor}}))
