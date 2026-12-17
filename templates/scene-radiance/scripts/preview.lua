local names={"baseline","sky_only","both","reflect_only"}
local i=1
local previous=""
---@param _ RunnerState
---@param input RunnerInput
function on_runner_update(_,input)
    if input.confirm then i=i%#names+1 end
    local level=names[i]
    if previous~=level then
        previous=level
        print("RADIANCE_AUTHOR_SAMPLE level="..level)
    end
    assert(engine.set_ui_frame({
        {kind="text",x=24,y=16,w=725,h=38,color="#FFFFFFFF",size=20,
         text="Baked environment sample | Enter to switch"}
    },true,{layout_id="scene-radiance",preview_arena=level}))
end
