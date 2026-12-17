-- Portable author-only fixture. The platform supplies Surface pixels and input.
local activations = 0
local last_id = 0
function on_runner_update(_, input)
    if input.ui_event then
        local edge = input.ui_event
        if edge.kind == 3 then
            assert(input.menu_item == edge.id)
            activations, last_id = activations + 1, edge.id
        else
            assert(input.menu_item == nil)
        end
    end
    assert(engine.ui_layout_version() >= 1)
    assert(engine.set_ui_frame({
        {kind="rect",x=0,y=0,w=280,h=248,region=1,color="#10243AFF"},
        {kind="button",id=239,x=10,y=10,w=250,h=42,region=2,focus=true,color="#295175FF"},
        {kind="text",x=20,y=10,w=230,h=42,region=2,size=20,text="設定 • 選択",color="#FFFFFFFF"},
        {kind="image",x=20,y=62,w=90,h=42,region=2,asset="ui/atlas",fit="cover",
            crop={x=0.5,y=0,w=0.5,h=1}},
        {kind="button",id=211,x=10,y=170,w=250,h=46,region=2,focus=true,color="#80651FFF"},
        {kind="text",x=20,y=170,w=230,h=46,region=2,size=19,text="変更を確定",color="#FFFFFFFF"},
    },true,{
        layout_id="mobile_settings",locale="ja-JP",
        regions={
            {id=1,x=30,y=40,w=280,h=130,content_h=248,space="safe"},
            {id=2,parent=1,x=4,y=4,w=272,h=230},
        },
    }))
    assert(engine.set_menu_state("Probe","",{"Activations: "..activations..", id: "..last_id},1,""))
end