local lit = false
local previous = ""
---@param _ RunnerState
---@param input RunnerInput
function on_runner_update(_, input)
    if input.confirm then lit = not lit end
    local id=lit and "lit" or "toon"
    if previous~=id then
        print("PBR_AUTHOR_SAMPLE level="..id)
        previous=id
    end
    assert(engine.set_ui_frame({
        {kind="rect",x=26,y=18,w=480,h=48,color="#171E2AEE"},
        {kind="text",x=44,y=23,w=446,h=38,color="#FFFFFFFF",size=20,text=lit and "PBR | Enter: compare Toon" or "Toon | Enter: compare PBR"}
    },true,{layout_id="scene-pbr",preview_arena=id}))
    assert(engine.set_camera_cue(0,0,0,{
      mode="absolute",eye={x=9,y=7,z=12},target={x=0,y=.8,z=0},fov_deg=45,
      duration_ticks=0,hold_ticks=120,easing="linear"}))
end
