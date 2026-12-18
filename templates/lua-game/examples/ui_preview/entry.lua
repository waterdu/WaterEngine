local function settings(confirm)
    local title=confirm and "Keep this resolution?" or "Settings"
    assert(engine.set_ui_frame({
        {kind="rect",x=0,y=0,w=1280,h=720,color="#10243AFF"},
        {kind="text",x=84,y=139,w=1112,h=95,text=title,size=56,color="#FFFFFFFF"},
    },true,{layout_id=confirm and "settings-confirm" or "settings"}))
end
function on_sim_summary(_) print("EXAMPLE_NORMAL_START") end
