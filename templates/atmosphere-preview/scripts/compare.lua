-- Whole-window authored scene inspection. Arrows/Confirm work without mouse;
-- pointer clicks use the same author buttons. No native module or game rules.
local modes = {
    {id="flat", label="1  Flat sky"},
    {id="gradient", label="2  Gradient"},
    {id="far_fog", label="3  Fog + far moon"},
    {id="near_fog", label="4  Fog + near card"},
}
local mode, pan, announced = 1, false, ""
local material_accent, cue_request, preview_epoch = false, false, 0
local inactive, active, ink = "#22384DEA", "#536D50FF", "#E6EFFAFF"
local function change(new)
    if new == 5 then pan = not pan
    elseif new == 6 then
        material_accent = mode ~= 3 or not material_accent
        mode = 3
    elseif new == 7 then
        cue_request = true
    elseif new == 8 then
        preview_epoch = (preview_epoch + 1) % 4294967296
    elseif modes[new] then mode = new end
end
---@param _ RunnerState
---@param input RunnerInput
function on_runner_update(_, input)
    if input.menu_item then
        change(input.menu_item)
    elseif input.confirm then
        change(mode % #modes + 1)
    elseif input.back then
        change(5)
    end
    local selected = modes[mode]
    local preview_id = selected.id == "far_fog" and material_accent and "far_fog_accent" or selected.id
    local x = pan and 3 or 0
    local key = preview_id .. ":" .. x
    if announced ~= key then
        print("ATMOSPHERE_PREVIEW scene=" .. preview_id .. " camera_x=" .. x)
        announced = key
    end
    ---@type UiCommand[]
    local commands = {
        {kind="rect", x=30,y=27,w=580,h=54,radius=9,color="#172431EB"},
        {kind="text", x=48,y=35,w=545,h=39,size=23,color=ink,text="Atmosphere comparison | fixed camera"},
    }
    for i, item in ipairs(modes) do
        local left=30+(i-1)*214
        commands[#commands+1]={kind="button",id=i,focus=true,x=left,y=649,w=204,h=43,
            radius=7,color=i==mode and active or inactive}
        commands[#commands+1]={kind="text",x=left+10,y=653,w=185,h=35,size=15,color=ink,text=item.label}
    end
    commands[#commands+1]={kind="button",id=5,focus=true,x=890,y=649,w=360,h=43,
        radius=7,color=pan and active or inactive}
    commands[#commands+1]={kind="text",x=900,y=653,w=337,h=35,size=15,color=ink,
        text=pan and "Camera translated +3 m. Click to reset." or "Translate camera +3 m / compare parallax"}
    -- Secondary author controls. The old four-mode camera comparison stays intact;
    -- these controls independently compare a GLB slot, spawn a cue, or clear it.
    local accented = preview_id == "far_fog_accent"
    local look = accented and "Accent on" or "Compare accent"
    local extras = {
        {id=6,x=650,label=look,color=accented and active or inactive},
        {id=7,x=855,label="Preview ring",color=inactive},
        {id=8,x=1060,label="Clear cues",color=inactive},
    }
    for _, item in ipairs(extras) do
        commands[#commands+1]={kind="button",id=item.id,focus=true,x=item.x,y=27,w=190,h=54,
            radius=7,color=item.color}
        commands[#commands+1]={kind="text",x=item.x+13,y=35,w=165,h=39,size=17,color=ink,text=item.label}
    end

    assert(engine.set_ui_frame(commands,true,{layout_id="atmosphere_compare",preview_arena=preview_id,
        preview_epoch=preview_epoch}))
    if cue_request then
        -- Registered once in presentation.json. This is a director preview,
        -- not a gameplay hit or a replacement for confirmed combat_feedback.
        assert(engine.spawn_vfx("ridge_echo",0,0.55,-5,0))
        cue_request = false
    end
    -- Keep the view locked even when we load another preview stage.
    assert(engine.set_camera_cue(0,0,0,{
        mode="absolute",eye={x=x,y=3,z=8},target={x=x,y=3,z=-12},
        fov_deg=55,duration_ticks=0,hold_ticks=120,easing="linear"}))
end

