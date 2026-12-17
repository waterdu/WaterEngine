---@param state RunnerState
---@param input RunnerInput
function on_runner_update(state, input)
    assert(engine.set_ui_frame({
        {kind="image", asset="portraits/demo", x=20,y=20,w=120,h=120,fit="contain"},
        {kind="button", id=1, x=20,y=150,w=120,h=40,color="#225588FF",focus=true},
    }))
    local action = state.p1_action
    if action and action.contact and action.pose == "attack_3" then
        assert(engine.set_camera_cue(0.25, 0, 100))
    end
    if input.ui_event and input.ui_event.kind == 3 and input.ui_event.id == 1 then
        assert(engine.set_camera_cue(0,0,0,{eye={x=0,y=1,z=0},duration_ticks=12}))
        assert(engine.play_anim(1,"idle",120,{start=0.25,finish=0.9,loop=true}))
    end
end
