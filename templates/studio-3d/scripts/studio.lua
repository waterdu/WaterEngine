local orbit, inspect, model, t, prior, seq = false, false, 1, 0, false, 0
local capable = engine.scene_models_version and engine.scene_models_version() >= 1
local eyebrow="#9BBDC9FF"
local function text(x,y,w,h,s,size,color)
    return {kind="text",x=x,y=y,w=w,h=h,text=s,size=size,color=color}
end
---@param _ RunnerState
---@param input RunnerInput
function on_runner_update(_, input)
    t=t+1
    local evt=input.ui_event
    local clicked=evt and evt.kind==3 and evt.id
    local confirm = input.confirm and not prior
    prior=input.confirm
    if clicked==1 or (confirm and not clicked) then orbit=not orbit; seq=t end
    if clicked==2 then model=3-model end
    if clicked==3 then inspect=not inspect; seq=t end
    local commands={
        {kind="rect",x=27,y=27,w=299,h=109,radius=14,color="#121E25EF"},
        text(48,46,251,22,"WATERENGINE / CALIBRATION",15,eyebrow),
        text(47,72,252,46,"3D Studio",31,"#F1F4F3FF"),
        {kind="rect",x=26,y=648,w=1228,h=47,radius=12,color="#121E25F2"},
        text(46,657,420,30,"MATTE / PORCELAIN / POLISHED / ROUGH METAL",14,eyebrow),
        {kind="button",id=1,x=872,y=658,w=154,h=29,radius=5,color="#314A55FF",focus=true},
        text(884,660,132,26,orbit and "Lock camera" or "Orbit [Enter]",15,"#F1F4F3FF"),
    }
    commands[#commands+1]={kind="button",id=3,x=705,y=658,w=152,h=29,radius=5,color="#314A55FF",focus=true}
    commands[#commands+1]=text(715,660,134,26,inspect and "Back to samples" or "Inspect silver",15,"#F1F4F3FF")
    if capable then
        commands[#commands+1]={kind="button",id=2,x=1044,y=658,w=187,h=29,radius=5,color="#314A55FF",focus=true}
        commands[#commands+1]=text(1056,660,165,26,model==1 and "Swap: ceramic" or "Swap: copper",15,"#F1F4F3FF")
    end
    local frame={layout_id="studio-3d",preview_arena="studio",preview_paused=false}
    if capable then
        frame.scene_models={{id=1,model=model,x=-3.25,y=.138,z=2.05,yaw_deg=18,pbr=true}}
    end
    assert(engine.set_ui_frame(commands,true,frame))
    local q=orbit and ((t-seq)/60) or 0
    local swing=math.sin(q*.70)
    local eye=inspect and {x=3.45+1.13*swing,y=1.94,z=2.82} or {x=.68+2.00*swing,y=2.75,z=8.4}
    local target=inspect and {x=3,y=1.24,z=-.25} or {x=0,y=1.28,z=-.62}
    assert(engine.set_camera_cue(0,0,0,{mode="absolute",eye=eye,
        target=target,fov_deg=inspect and 31 or 40,duration_ticks=0,hold_ticks=120,easing="linear"}))
end
