-- Optional layered geometry example. Both A/B runs hold the same scene/camera;
-- the ON input sends Confirm once, and draws no extra UI or camera animation.
local step = 0

---@param state RunnerState
---@param input RunnerInput
function on_runner_update(state, input)
    step = step + 1
    assert(engine.set_ui_frame({
        {kind="rect",x=28,y=25,w=382,h=56,color="#101C30DD",radius=8},
        {kind="text",x=38,y=30,w=360,h=46,size=22,color="#FFE1A8FF",text="Layered scenery"},
    }, true, {preview_arena="workshop"}))
    if step == 4 then
        assert(engine.set_camera_cue(0,0,0,{
            mode="absolute", eye={x=-4,y=8.1,z=10.5},
            target={x=-4,y=1.3,z=-4.9}, fov_deg=48,
            duration_ticks=0, hold_ticks=240, easing="linear"}))
    end
    if input.confirm then
        assert(engine.spawn_vfx("inspection_ring",-4,1.25,-4.25,0))
        print("SCENERY_FIXED_VFX_REQUEST step=" .. step)
    end
end

