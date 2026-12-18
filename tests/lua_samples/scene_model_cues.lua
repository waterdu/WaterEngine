local function valid(id,model,x)
    return {id=id,model=model,x=x,y=.25,z=-2.8,yaw_deg=135,scale=.7,
            clip="idle",tick=91,loop=false,pbr=true}
end
local function check_bad(o)
    local ok,why=engine.set_ui_frame({{kind="rect",x=0,y=0,w=1,h=1,color="#00000000"}},true,o)
    assert(not ok and why=="invalid_scene_models",why)
end
function on_runner_update()
    assert(engine.scene_models_version()==1)
    local a,b=valid(13,1,-3),valid(14,1,3)
    assert(engine.set_ui_frame({{kind="rect",x=0,y=0,w=1,h=1,color="#00000000"}},true,{preview_arena="any_registered_level",scene_models={a,b}}))
    check_bad({scene_models={a}})
    check_bad({preview_arena="map",preview_fighter=1,scene_models={a}})
    check_bad({preview_arena="map",scene_models={a,a}})
    check_bad({preview_arena="map",scene_models={a,[3]=b}})
    check_bad({preview_arena="map",scene_models={a,foo=b}})
    check_bad({preview_arena="map",scene_models={false}})
    local list={};for i=1,17 do list[i]=valid(i,1,0) end
    check_bad({preview_arena="map",scene_models=list})
    for _,q in ipairs({{"x",0/0},{"z",211},{"id",0},{"model",1.5},{"y",-81},{"yaw_deg",361},
                        {"scale",0},{"tick",216001},{"pbr","true"},{"loop",1},{"path","../bad.glb"}}) do
         local bad=valid(14,2,4)
         bad[q[1]]=q[2]
         check_bad({preview_arena="map",scene_models={a,bad}})
    end
end
