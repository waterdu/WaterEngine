-- Optional editor-like preview; not the template's default entry.
-- Capture replay presses Confirm to exercise the authored camera cue.
---@param state RunnerState
---@param input RunnerInput
function on_runner_update(state, input)
    assert(engine.set_ui_frame({
        {kind="rect",x=28,y=25,w=360,h=56,color="#101C30DD",radius=8},
        {kind="text",x=38,y=30,w=340,h=46,size=22,color="#FFE1A8FF",text="Procedural scenery"},
    }, true, {preview_arena="workshop"}))
    if input.confirm then
        assert(engine.set_camera_cue(0,0,0,{
            mode="offset",eye={x=1.25,y=0.25,z=0}, duration_ticks=8,
            hold_ticks=10, easing="smoothstep"}))
        -- Probe the current boundary: Lua queues this cue, but the desktop
        -- menu preview does NOT render script VFX; active native battle does.
        assert(engine.spawn_vfx("inspection_ring",-4,1,-4.2,0))
        print("SCENERY_CAMERA_AND_VFX_QUEUED")
    end
end

