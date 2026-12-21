#include "waterengine/lua_host.hpp"
#include <cassert>
#include <iostream>

int main() {
    using namespace waterengine::script;
    LuaHost h;
    assert(h.camera_look_scale()==1.);
    const auto ready = h.load_chunk("runner_menu",R"(
    local accepted,reason=engine.set_frame_rate_overlay("true")
    assert(not accepted and reason=="invalid_frame_rate_overlay_type")
    accepted,reason=engine.set_frame_rate_overlay(true)
    assert(not accepted and reason=="frame_rate_overlay_unavailable")
    assert(engine.set_camera_look_scale(.5))
    local ok,why=engine.set_camera_look_scale("2")
    assert(not ok and why=="invalid_camera_look_scale_type")
    ok,why=engine.set_camera_look_scale(0/0)
    assert(not ok and why=="invalid_camera_look_scale_range")
    function on_runner_update(s, input)
        assert(s.p1_buttons == 15 and s.p2_buttons == nil)
        assert(s.p1_mana == 10 and s.p2_mana == 0 and s.p1_screen_x == 640 and s.p2_screen_y == nil)
        assert(input.menu_item == 2 or input.menu_item == nil)
        if input.menu_item then
            local bad, reason = engine.set_menu_state("broken","",{"ok",false},2,"")
            assert(not bad and reason == "invalid_menu_row")
            assert(engine.set_hud_state("Title","HP",1,"Mana",0,"","","C available",false,false))
            local invalid, e = engine.set_ui_frame({{kind="rect",x=1280,y=0,w=50,h=20,color="#FF0000FF"}})
            assert(not invalid and e == "invalid_ui_command")
            local valid = engine.set_ui_frame({
                {kind="rect",x=0,y=0,w=1280,h=720,color="#F2C15BFF",to="#D19433FF",id=2,space="viewport"},
                {kind="text",x=5,y=6,w=140,h=42,color="#EAF0FAFF",size=24,text="Ready",align="center"},
            },true,{preview_fighter=4,preview_arena="stage",preview_epoch=12,preview_paused=true,scale_mode="balanced",block_battle_controls=true})
            assert(valid)
            for _,v in ipairs({-1, 4294967296, "12"}) do
                local ok,why=engine.set_ui_frame({{kind="rect",x=4,y=5,w=15,h=44,color="#F2C15BFF"}},true,
                    {preview_arena="stage",preview_epoch=v})
                assert(not ok and why=="invalid_ui_preview")
            end
            local ok,why=engine.set_ui_frame({{kind="rect",x=4,y=5,w=15,h=44,color="#F2C15BFF"}},true,
                {preview_arena="stage",preview_paused=1})
            assert(not ok and why=="invalid_ui_preview")
            ok,why=engine.set_ui_frame({{kind="rect",x=4,y=5,w=15,h=44,color="#F2C15BFF"}},true,{scale_mode="mystery"})
            assert(not ok and why=="invalid_ui_scale_mode")
            ok,why=engine.set_ui_frame({{kind="rect",x=4,y=5,w=15,h=44,color="#F2C15BFF"}},true,{block_battle_controls=1})
            assert(not ok and why=="invalid_ui_battle_control_gate")
            ok,why=engine.set_ui_frame({{kind="text",x=4,y=5,w=15,h=44,color="#F2C15BFF",text="no",space="viewport"}})
            assert(not ok and why=="invalid_ui_command")
            ok,why=engine.set_ui_frame({{kind="rect",x=0,y=0,w=1280,h=720,color="#F2C15BFF",space="viewport",anchor={x=.5,y=.5}}})
            assert(not ok and why=="invalid_ui_command")
            for i=1,128 do assert(engine.spawn_vfx("dot",0,0,0,0)) end
            ok,why=engine.spawn_vfx("dot",0,0,0,0)
            assert(not ok and why=="vfx_queue_limit")
            assert(engine.set_menu_state("Title","Subtitle",{"Start","Settings"},2,"Back"))
        end
    end
    )");
    if (!ready.ok) { std::cerr << ready.error; return 1; }
    RunnerState state;
    state.p1_buttons=15; state.p1_mana=10; state.p2_mana=0; state.p1_screen_x=640;
    RunnerInput in;
    in.menu_item=2;
    const auto one = h.eval_runner_update(state,in);
    if (!one.ok || h.runner_menu().rows.size()!=2 || h.runner_menu().selected!=2 ||
        h.runner_menu().show_hud || h.hud_state().disabled_badge_visible) {
        std::cerr << one.error; return 2;
    }
    const auto& ui=h.ui_frame();
    if(ui.commands.size()!=2 || ui.commands[0].id!=2 || ui.commands[0].space!=UiCommand::Space::viewport ||
       !ui.hide_legacy || ui.preview_fighter!=4 || ui.preview_arena!="stage" ||
       ui.preview_epoch!=12 || !ui.preview_paused || ui.scale_mode!=UiFrame::ScaleMode::balanced ||
       !ui.block_battle_controls || h.vfx_spawns().size()!=128) return 4;
    h.clear_vfx_spawns();
    const auto two = h.eval_runner_update(state,{});
    if (!two.ok || !h.runner_menu().rows.empty() || !h.ui_frame().commands.empty() || h.ui_frame().preview_fighter ||
        h.ui_frame().preview_epoch || h.ui_frame().preview_paused || !h.vfx_spawns().empty() ||
        h.ui_frame().scale_mode!=UiFrame::ScaleMode::fit || h.ui_frame().block_battle_controls) return 3;
    LuaHost direct;
    const auto policy=direct.load_chunk("direct_menu",R"(
        local ok,err=engine.start_direct_match("join","127.0.0.1",4056,1,2,"stage")
        assert(not ok and err=="runner_request_unavailable")
        function on_runner_update(state,input)
            assert(state.direct_available == input.confirm)
            local ok,err=engine.start_direct_match("join","192.0.2.5",4056,1,2,"stage")
            assert(not ok and err=="direct_loopback_required")
            ok,err=engine.start_direct_match("join","127.0.0.1",1023,1,2,"stage")
            assert(not ok and err=="invalid_direct_selection")
            ok,err=engine.start_direct_match("join","127.0.0.1",4056.2,1,2,"stage")
            assert(not ok and err=="invalid_direct_arguments")
            if state.direct_available then
                assert(engine.start_direct_match("join","127.0.0.1",4056,1,2,"stage"))
                ok,err=engine.start_direct_match("host","127.0.0.1",4056,1,2,"stage")
                assert(not ok and err=="runner_request_unavailable")
            end
        end
    )");
    auto check=direct.eval_runner_update({},{});
    if (!policy.ok || !check.ok || direct.take_runner_request()) {
        std::cerr << policy.error << check.error; return 6;
    }
    RunnerState opt_in;
    RunnerInput click;
    opt_in.direct_available=true;
    click.confirm=true;
    check=direct.eval_runner_update(opt_in,click);
    const auto request=direct.take_runner_request();
    if (!check.ok || !request || request->kind!=RunnerRequest::Kind::direct || request->p1!=1 || request->p2!=2 ||
        request->level!="stage" || request->mode!="join" || request->direct_port!=4056) {
        std::cerr << check.error; return 7;
    }
    std::cout << "RUNNER_MENU_OK selected=2 capmask=15 hidden_badge=1 stale_cleared=1\n";
}
