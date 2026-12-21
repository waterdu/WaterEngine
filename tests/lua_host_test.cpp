#include "waterengine/lua_host.hpp"
#include "waterengine/runner/duel_intro.hpp"
#include "waterengine/config/atomic_save.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <iterator>
#include <string>

int main(int argc, char** argv) {
    using namespace waterengine::script;
    using namespace waterengine::config;

    if (argc < 2) {
        std::cerr << "Usage: lua_host_test <path_to_guide_readonly_sample.lua>\n";
        return 2;
    }
    const std::string script_path = argv[1];

    // 1. Positive: VM startup, version check, and positive hint emission (once).
    const auto t0 = std::chrono::steady_clock::now();
    LuaHost host;
    const auto t1 = std::chrono::steady_clock::now();
    if (!host.valid() || host.lua_runtime_version() != kLuaVersion) {
        std::cerr << "FAIL [init]: expected Lua " << kLuaVersion
                  << ", got " << host.lua_runtime_version() << '\n';
        return 1;
    }
    host.register_resource("ui.hint.low_hp");
    const auto load_res = host.load_file(script_path);
    if (!load_res.ok) {
        std::cerr << "FAIL [load_file]: " << load_res.error << '\n';
        return 1;
    }
    const SimSummary full_hp{3, 10, 10000, 10000, 10000, 10000, 1000};
    const auto r_full = host.eval_summary(full_hp);
    if (!r_full.ok || r_full.prompt.has_value() || !host.emitted_hints().empty()) {
        std::cerr << "FAIL [full_hp]: unexpected prompt or error: " << r_full.error << '\n';
        return 1;
    }
    const SimSummary low_hp{3, 200, 4500, 10000, 9500, 10000, 600};
    const auto r_low = host.eval_summary(low_hp);
    if (!r_low.ok || !r_low.prompt || *r_low.prompt != "LOW_HP tick=200 hp=4500/10000" ||
        host.emitted_hints().size() != 1 || host.emitted_hints()[0].resource_id != "ui.hint.low_hp") {
        std::cerr << "FAIL [low_hp]: got ok=" << r_low.ok
                  << " hints=" << host.emitted_hints().size()
                  << " err=" << r_low.error << '\n';
        return 1;
    }

    // 2. Negative (resource validation): invalid resource ID rejected by host binding.
    {
        LuaHost h;
        h.register_resource("ui.hint.low_hp");
        const auto l = h.load_chunk("bad_res.lua",
            "function on_sim_summary(s)\n"
            "  local ok, err = engine.emit_hint('low_hp_warn', 'msg', 'ui.hint.nonexistent')\n"
            "  if not ok then return err end\n"
            "  return 'unexpected_ok'\n"
            "end");
        const auto r = h.eval_summary(low_hp);
        if (!l.ok || !r.ok || !r.prompt || *r.prompt != "invalid_resource_id" ||
            !h.emitted_hints().empty() || h.last_rejected_reason() != "invalid_resource_id") {
            std::cerr << "FAIL [invalid_resource_id]: expected rejection\n";
            return 1;
        }
    }

    // 3. Negative (runtime handle guard): stale object handle rejected after destroy & reuse.
    {
        LuaHost h;
        const auto h1 = h.create_entity(8800);
        const auto l = h.load_chunk("handle_check.lua",
            "function on_sim_summary(s)\n"
            "  local hp, err = engine.get_entity_health(1, 1)\n"
            "  if hp then return tostring(hp) end\n"
            "  return err\n"
            "end");
        const auto r_alive = h.eval_summary(low_hp);
        if (!l.ok || !r_alive.ok || !r_alive.prompt || *r_alive.prompt != "8800") {
            std::cerr << "FAIL [handle_alive]: expected 8800\n";
            return 1;
        }
        if (!h.destroy_entity(h1)) {
            std::cerr << "FAIL [destroy_entity]: expected true\n";
            return 1;
        }
        const auto h2 = h.create_entity(3300); // Reuses slot 1 with generation 2.
        if (h2.id != 1 || h2.generation != 2) {
            std::cerr << "FAIL [reuse_slot]: expected slot 1 gen 2\n";
            return 1;
        }
        const auto r_stale = h.eval_summary(low_hp);
        if (!r_stale.ok || !r_stale.prompt || *r_stale.prompt != "stale_object_handle" ||
            h.last_rejected_reason() != "stale_object_handle") {
            std::cerr << "FAIL [stale_handle]: expected stale_object_handle, got: "
                      << (r_stale.prompt ? *r_stale.prompt : r_stale.error) << '\n';
            return 1;
        }
    }

    // 4. Negative (runtime type guard): wrong parameter type rejected by binding even if static check bypassed.
    {
        LuaHost h;
        const auto l = h.load_chunk("bad_arg.lua",
            "function on_sim_summary(s) engine.emit_hint(123, 'msg', 'ui.hint.low_hp') return nil end");
        const auto r = h.eval_summary(low_hp);
        if (!l.ok || r.ok || r.error.find("expects (string, string, string)") == std::string::npos) {
            std::cerr << "FAIL [runtime_param_type]: expected binding type error, got: " << r.error << '\n';
            return 1;
        }
    }

    // 5. Negative: mutating read-only SimSummary must fail.
    {
        LuaHost h;
        const auto l = h.load_chunk("mutate.lua", "function on_sim_summary(s) s.p1_hp = 9999 return 'bad' end");
        const auto r = h.eval_summary(low_hp);
        if (!l.ok || r.ok || r.error.find("read-only table") == std::string::npos) {
            std::cerr << "FAIL [readonly_guard]: expected mutation rejection, got: " << r.error << '\n';
            return 1;
        }
    }

    // 6. Negative: blocked libraries (os, io, debug, package, dofile, loadfile) must be nil.
    {
        LuaHost h;
        const auto l = h.load_chunk("sandbox.lua",
            "assert(os == nil and io == nil and debug == nil and package == nil and dofile == nil and loadfile == nil)\n"
            "function on_sim_summary(s) return nil end");
        if (!l.ok) {
            std::cerr << "FAIL [sandbox_libs]: " << l.error << '\n';
            return 1;
        }
    }

    // 7. Negative: syntax error reports module name and line number.
    {
        LuaHost h;
        const auto l = h.load_chunk("broken_syntax.lua", "function on_sim_summary(s)\n  if s.tick == 1 then\n    return 'x'\n");
        if (l.ok || l.error.find("broken_syntax.lua") == std::string::npos) {
            std::cerr << "FAIL [syntax_err]: expected module name in error, got: " << l.error << '\n';
            return 1;
        }
    }

    // 8. Negative: infinite loop stopped by instruction limit.
    {
        LuaHost h(HostLimits{2u * 1024u * 1024u, 10000});
        const auto l = h.load_chunk("loop.lua", "function on_sim_summary(s) while true do end end");
        const auto r = h.eval_summary(low_hp);
        if (!l.ok || r.ok || r.error.find("instruction limit") == std::string::npos) {
            std::cerr << "FAIL [infinite_loop]: expected instruction limit error, got: " << r.error << '\n';
            return 1;
        }
    }

    // 9. Negative: memory bomb stopped by memory limit.
    {
        LuaHost h(HostLimits{128u * 1024u, 500000});
        const auto l = h.load_chunk("mem.lua",
            "function on_sim_summary(s)\n"
            "  local t = {}\n"
            "  for i = 1, 5000 do t[i] = string.rep('A', 256) end\n"
            "  return 'ok'\n"
            "end");
        const auto r = h.eval_summary(low_hp);
        if (!l.ok || r.ok) {
            std::cerr << "FAIL [memory_limit]: expected memory failure\n";
            return 1;
        }
    }

    // 10. Negative: invalid return type rejected by C++ binding.
    {
        LuaHost h;
        const auto l = h.load_chunk("badret.lua", "function on_sim_summary(s) return {1, 2} end");
        const auto r = h.eval_summary(low_hp);
        if (!l.ok || r.ok || r.error.find("invalid return type") == std::string::npos) {
            std::cerr << "FAIL [bad_return_type]: expected type rejection, got: " << r.error << '\n';
            return 1;
        }
    }

    // 11. Director cues: play_audio_cue + set_camera_cue buffering and validation.
    {
        LuaHost h;
        const auto l = h.load_chunk("cues.lua", R"lua(
            function on_sim_summary(s)
                local ok1 = engine.play_audio_cue("sfx.hit.heavy", 0.85)
                local ok2 = engine.set_camera_cue(0.4, -5.0, 180)
                if not (ok1 and ok2) then error("cue call failed") end
                local bad1 = engine.play_audio_cue("", 0.5)
                local bad2 = engine.set_camera_cue(0.1, 0.0, -10)
                if bad1 or bad2 then error("invalid cue should return false") end
            end
        )lua");
        const auto r = h.eval_summary(low_hp);
        if (!l.ok || !r.ok || h.audio_cues().size() != 1 ||
            h.audio_cues()[0].cue_id != "sfx.hit.heavy" ||
            !h.camera_cue().active || h.camera_cue().duration_ms != 180) {
            std::cerr << "FAIL [director_cues]: unexpected cue state: " << r.error << '\n';
            return 1;
        }
        h.clear_audio_cues();
        h.clear_camera_cue();
        if (!h.audio_cues().empty() || h.camera_cue().active) {
            std::cerr << "FAIL [director_cues_clear]\n";
            return 1;
        }
    }

    // 12. W2-07 & W2-08: spawn_vfx, load_level, play_anim, read_json, save_kv, load_kv.
    {
        namespace fs = std::filesystem;
        const fs::path tmpRoot = fs::temp_directory_path() / "we_lua_host_w2_test";
        std::error_code ec;
        fs::remove_all(tmpRoot, ec);
        fs::create_directories(tmpRoot / "data", ec);
        waterengine::config::write_file_atomic((tmpRoot / "data" / "test.json").string(), "{\"ok\":true}");

        LuaHost h;
        h.set_data_root(tmpRoot.string());
        h.set_save_root((tmpRoot / "saves").string());
        const auto l = h.load_chunk("w2.lua", R"lua(
            function on_sim_summary(s)
                local ok1 = engine.spawn_vfx("slash_arc", 1.0, 0.5, -2.0, 1.57)
                local ok2 = engine.load_level("council_hall")
                local ok3 = engine.play_anim(1, "attack_a", 80)
                if not (ok1 and ok2 and ok3) then error("w2 cue failed") end
                local raw, jerr = engine.read_json("data/test.json")
                if not raw or raw ~= "{\"ok\":true}" then error("read_json failed: " .. tostring(jerr)) end
                local trav, _ = engine.read_json("../secret.json")
                if trav ~= nil then error("traversal should be blocked") end
                local sok = engine.save_kv("prefs", "vol=80|lang=zh")
                if not sok then error("save_kv failed") end
                local loaded = engine.load_kv("prefs")
                if loaded ~= "vol=80|lang=zh" then error("load_kv mismatch") end
            end
        )lua");
        const auto r = h.eval_summary(low_hp);
        fs::remove_all(tmpRoot, ec);
        if (!l.ok || !r.ok ||
            h.vfx_spawns().size() != 1 || h.vfx_spawns()[0].vfx_id != "slash_arc" ||
            h.pending_level_id() != "council_hall" ||
            h.anim_cues().size() != 1 || h.anim_cues()[0].clip_name != "attack_a") {
            std::cerr << "FAIL [w2_07_08]: " << r.error << '\n';
            return 1;
        }
    }

    // 13. Author-facing presentation: typed commands, allowlist, and old calls.
    {
        LuaHost h;
        h.register_resource("portraits/not_an_image");
        h.register_ui_image("portraits/hero");
        h.register_ui_image("../escape");
        const auto load = h.load_chunk("presentation.lua", R"lua(
            function on_runner_update(s, input)
                assert(input.ui_event and input.ui_event.id == 7)
                if s.tick == 0 then
                    assert(input.ui_event.kind == 3 and input.menu_item == 7)
                    assert(s.p1_action == nil and s.p2_action == nil)
                    assert(s.local_seat == nil and s.p1_head == nil and s.p2_body == nil)
                    assert(s.p1_received == nil and s.p2_received == nil)
                else
                    assert(input.ui_event.kind == 2 and input.menu_item == nil)
                    local a, b = s.p1_action, s.p2_action
                    assert(a and a.pose == "attack_3" and a.serial == 42 and a.chain_stage == 3)
                    assert(a.action_tick == 8 and a.contact and a.skill_slot == 8)
                    assert(s.local_seat == 2 and s.p2_head.y == -8 and s.p2_head.x == 615)
                    assert(s.p1_body.right == 120 and s.p1_body.bottom == 660 and s.p2_body == nil)
                    local hit = s.p1_received
                    assert(hit and hit.source == 2 and hit.tick == 0 and hit.damage == 888 and hit.hits == 2)
                    assert(hit.rate_bp == 9600 and hit.limit_percent == 100 and hit.counter and hit.limit_break)
                    assert(s.p2_received == nil)
                    assert(b and b.pose == "guard" and b.chain_stage == nil and not b.contact and b.skill_slot == nil)
                end
                local image = {kind="image", asset="portraits/hero", x=-20,y=5,w=100,h=90,
                    anchor={x=1,y=0},pivot={x=1,y=0},fit="cover",space="safe",radius=8,crop={x=0.1,y=0.2,w=0.5,h=0.7}}
                local button = {kind="button",id=7,x=20,y=40,w=100,h=30,color="#77AAFFFF",focus=true}
                local rect = {kind="rect",x=0,y=0,w=1,h=1,color="#FFFFFFFF"}
                local progress = {kind="progress",x=50,y=50,w=20,h=8,color="#000000FF",to="#FFFFFFFF",fill_to="#8899AAFF",reverse=true,value=0.25}
                local text = {kind="text",text="demo",x=2,y=2,w=30,h=20,size=12,color="#FFFFFFFF",
                    overflow="ellipsis",font_family="mono",bold=false}
                button.focus_color = "#225588FF"
                assert(engine.set_ui_frame({rect,image,button,progress,text}, nil, {preview_fighter=1, preview_arena="demo"}))
                image.asset = "portraits/not_an_image"
                local ok, err = engine.set_ui_frame({image})
                assert(not ok and err == "unknown_ui_image")
                for _, invalid in ipairs({"../escape","dir//hero","D:/hero","/assets/hero","./hero","hero.png","dir\\hero"}) do
                    image.asset = invalid
                    ok, err = engine.set_ui_frame({image})
                    assert(not ok and err == "invalid_ui_image_id")
                end
                image.asset = "portraits/hero"
                image.crop = {x=0.8,y=0,w=0.3,h=1}
                assert(not engine.set_ui_frame({image}))
                image.crop = {x=0,y=0,w=0,h=1}
                assert(not engine.set_ui_frame({image}))
                button.id = nil
                assert(not engine.set_ui_frame({button}))
                progress.value = -1
                assert(not engine.set_ui_frame({progress}))
                text.font_family = "path/to/font"
                assert(not engine.set_ui_frame({text}))
                assert(engine.set_camera_cue(0, 0, 0, {mode="absolute", eye={x=1,y=2,z=3},
                    fov_deg=42,duration_ticks=12,hold_ticks=6,easing="smoothstep"}))
                assert(not engine.set_camera_cue(0,0,0,{eye={x=1/0,y=0,z=0}}))
                assert(not engine.set_camera_cue(0,0,0,{fov_deg=180}))
                assert(not engine.set_camera_cue(0,0,0,{fov_deg=60,hold_tick=1}))
                assert(not engine.set_camera_cue(0,0,0,{target={x=1,y=2,z=3},duration_ticks=3601}))
                assert(engine.set_camera_overlay({shake_intensity=0.6,shake_ms=120,fov_delta_deg=6,fov_ms=200,easing="smoothstep"}))
                assert(not engine.set_camera_overlay({shake_ms=-1}))
                assert(engine.set_screen_fx({exposure=-0.45,contrast=1.12,saturation=0.3,filter_r=0.72,filter_g=0.80,
                    filter_b=1.0,vignette=0.42,chromatic=0.16,lens_distortion=-0.22,grain=0.10,flash_rgb=0xffffff,
                    flash_alpha=0.42,weight=0.8}))
                assert(not engine.set_screen_fx({weight=2}))
                assert(engine.set_audio_filter({lowpass_hz=900,gain_percent=35,attack_ms=20,release_ms=120}))
                assert(not engine.set_audio_filter({lowpass_hz=5}))
                assert(engine.play_anim(1,"clip",125,{start=0.25,finish=0.75,speed=0.5,loop=true}))
                assert(not engine.play_anim(1,"clip",10,{start=0.8,finish=0.2}))
                assert(not engine.play_anim(1,"clip",10,{speed="1"}))
                assert(not engine.play_anim(1,"clip",10,{speeed=1}))
                assert(not engine.play_anim(2147483648,"clip",10))
            end
        )lua");
        RunnerInput input;
        input.ui_event = UiInputEvent{7, UiInputEvent::Kind::activate};
        const auto r = h.eval_runner_update({}, input);
        if (!load.ok || !r.ok) {
            std::cerr << "FAIL [author_presentation]: " << load.error << " " << r.error << '\n';
            return 1;
        }
        const auto& ui = h.ui_frame();
        if (ui.commands.size() != 5 || !ui.hide_legacy || ui.preview_fighter != 1 ||
            ui.commands[1].asset != "portraits/hero" || ui.commands[1].kind != UiCommand::Kind::image ||
            ui.commands[1].fit != UiCommand::Fit::cover || !ui.commands[1].crop || ui.commands[1].radius != 8 ||
            ui.commands[1].space != UiCommand::Space::safe || ui.commands[1].anchor.x != 1 ||
            ui.commands[1].color != 0xffffffffu || !ui.commands[2].focus || ui.commands[2].id != 7 ||
            ui.commands[2].focus_color != 0x225588ffu ||
            ui.commands[3].kind != UiCommand::Kind::progress || ui.commands[3].value != 0.25f ||
            !ui.commands[3].reverse || ui.commands[3].fill_to != 0x8899aaffu ||
            ui.commands[4].overflow != UiCommand::Overflow::ellipsis ||
            ui.commands[4].font_family != "mono" || ui.commands[4].bold ||
            !h.camera_cue().active || !h.camera_cue().options ||
            h.camera_cue().options->eye != CameraPoint{1,2,3} ||
            h.camera_cue().options->mode != CameraCueOptions::Mode::absolute ||
            h.camera_cue().options->hold_ticks != 6 || h.camera_cue().options->fov_deg != 42 ||
            !h.camera_overlay().active || h.camera_overlay().shake_ms != 120 ||
            h.camera_overlay().fov_delta_deg != 6 || !h.camera_overlay().smoothstep ||
            !h.screen_fx().active || h.screen_fx().saturation != 0.3f || h.screen_fx().weight != 0.8f ||
            h.screen_fx().flash_rgb != 0xffffffu || h.screen_fx().flash_alpha != 0.42f ||
            !h.audio_filter().active || h.audio_filter().lowpass_hz != 900.0f ||
            h.audio_filter().gain != 0.35f || h.audio_filter().attack_ms != 20 ||
            h.anim_cues().size() != 1 || !h.anim_cues()[0].options ||
            !h.anim_cues()[0].options->loop || h.anim_cues()[0].options->finish != 0.75f) {
            std::cerr << "FAIL [author_presentation_dto]\n";
            return 1;
        }
        input.ui_event->kind = UiInputEvent::Kind::press;
        RunnerState state;
        state.tick = 1;
        state.p1_action = RunnerAction{"attack_3", 3, 42, 8, true, 8};
        state.local_seat = 2;
        state.screen_head[1] = RunnerHudPoint{615, -8};
        state.screen_body[0] = RunnerHudBox{0, 40, 120, 660};
        state.received[0] = RunnerCombo{0, 888, 2, 9600, 100, 2, true, true};
        state.p2_action = RunnerAction{"guard", std::nullopt, 1, 2, false, 0};
        if (const auto press = h.eval_runner_update(state, input); !press.ok) {
            std::cerr << "FAIL [author_presentation_press]: " << press.error << '\n';
            return 1;
        }
    }

    // 14. Region tree validation and independent persistent mixer state.
    {
        LuaHost h;
        if (h.audio_mix() != AudioMixState{1,1,false}) return 1;
        const auto load = h.load_chunk("rolling.lua", R"lua(
            assert(engine.ui_layout_version() == 1)
            local rect = {kind="rect",x=0,y=1200,w=10,h=10,color="#FFFFFFFF",region=2}
            local parent = {id=1,parent=0,x=10,y=10,w=200,h=120,content_h=500,space="safe"}
            local child = {id=2,parent=1,x=0,y=140,w=100,h=80,content_h=2000}
            function on_runner_update(state)
                if state.tick == 1 then
                    assert(engine.set_audio_mix(0,0.75,true))
                    assert(engine.set_audio_mix(0.25,0.75))
                    for _, bad in ipairs({
                        {"1",0}, {0,1,"true"}, {-0.01,0}, {0,1.01}, {0/0,0}, {0,math.huge}
                    }) do
                        local ok, err = engine.set_audio_mix(table.unpack(bad))
                        assert(not ok and (err == "invalid_audio_mix_argument_type" or err == "invalid_audio_mix_range"))
                    end
                else
                    assert(engine.set_audio_mix(0.25,0,false))
                end
                local long = {kind="text",x=0,y=0,w=100,h=16,size=16,color="#FFFFFFFF",text=string.rep("A",1024)}
                assert(engine.set_ui_frame({rect,long},nil,{layout_id="settings",regions={parent,child},locale="zh-Hans"}))
                for _, bad in ipairs({"", "x", "en--US", "12", "ABC" .. string.char(195,169), "en_US"}) do
                    local ok, err = engine.set_ui_frame({long},nil,{locale=bad})
                    assert(not ok and err == "invalid_ui_locale")
                end
                long.text = string.rep("A",1025)
                assert(not engine.set_ui_frame({long}))
                assert(not engine.set_ui_frame({rect},nil,{regions={parent,child}}))
                assert(not engine.set_ui_frame({rect},nil,{layout_id="settings",regions={child,parent}}))
                assert(not engine.set_ui_frame({rect},nil,{layout_id="settings",regions={parent,parent}}))
                assert(not engine.set_ui_frame({rect},nil,{layout_id="settings",regions={[2]=parent}}))
                assert(not engine.set_ui_frame({rect},nil,{layout_id="settings",regions={parent}}))
                child.space = "design"
                assert(not engine.set_ui_frame({rect},nil,{layout_id="settings",regions={parent,child}}))
                child.space = nil
                rect.space = "design"
                assert(not engine.set_ui_frame({rect},nil,{layout_id="settings",regions={parent,child}}))
                rect.space = nil
                local deep = {parent}
                for id = 2,9 do deep[id] = {id=id,parent=id-1,x=1,y=1,w=10,h=10} end
                assert(not engine.set_ui_frame({rect},nil,{layout_id="settings",regions=deep}))
            end
        )lua");
        RunnerState state;
        state.tick = 1;
        const auto output = h.eval_runner_update(state, {});
        const auto& frame = h.ui_frame();
        if (!load.ok || !output.ok || h.audio_mix() != AudioMixState{0.25f,0.75f,true} ||
            frame.layout_id != "settings" || frame.locale != "zh-Hans" || frame.regions.size() != 2 ||
            frame.regions[0].content_w != 200 || frame.regions[1].content_h != 2000 ||
            frame.commands.size() != 2 || frame.commands[0].region != 2 ||
            frame.commands[0].y != 1200 || frame.commands[1].text.size() != 1024) {
            std::cerr << "FAIL [rolling_regions_audio]: " << load.error << " " << output.error << '\n';
            return 1;
        }
        h.clear_audio_cues();
        if (h.audio_mix() != AudioMixState{0.25f,0.75f,true}) return 1;
        state.tick = 2;
        if (!h.eval_runner_update(state, {}).ok || h.audio_mix() != AudioMixState{0.25f,0,false}) return 1;
    }

    // 15. The packaged author library is copy/prefix-only, with no runtime module loader.
    {
        const auto root = std::filesystem::path(script_path).parent_path().parent_path().parent_path();
        std::ifstream prefix(root / "templates/lua-game/scripts/ui_components.lua", std::ios::binary);
        if (!prefix) return 1;
        std::string code((std::istreambuf_iterator<char>(prefix)), std::istreambuf_iterator<char>());
        code += R"lua(
            local rows = {{id=1,label="Start"},{id=2,label="Locked",disabled=true},{id=3,label="Options"}}
            assert(WEUI.focus({down=true},rows,1) == 3)
            assert(WEUI.focus({up=true},rows,1) == 3)
            assert(WEUI.focus({up=true},rows,1,false) == 1)
            assert(WEUI.focus({ui_event={kind=1,id=3}},rows,1) == 3)
            assert(WEUI.activation({menu_item=3,ui_event={kind=3,id=3},confirm=true},rows,1) == 3)
            assert(WEUI.activation({ui_event={kind=3,id=3}},rows) == 3)
            assert(WEUI.activation({menu_item=3},rows) == 3)
            assert(WEUI.activation({confirm=true},rows,3) == 3)
            assert(not WEUI.activation({menu_item=2},rows))
            assert(not WEUI.activation({back=true,menu_item=3},rows))
            for _,kind in ipairs({1,2,4}) do
                assert(not WEUI.activation({ui_event={kind=kind,id=3}},rows))
            end
            function on_runner_update()
                local commands = {{kind="image",asset="icons/missing",x=40,y=2,w=30,h=30}}
                WEUI.list(commands,rows,{x=2,y=42,w=150,row_height=32,first=2,last=3,focused=3})
                WEUI.progress(commands,{x=2,y=116,w=150,h=9,value=0.75,reverse=true})
                local ok, err, dropped = WEUI.submit(engine.set_ui_frame,commands)
                assert(ok and not err and dropped and #commands == 6)
                local calls = 0
                ok = WEUI.submit(function() calls=calls+1; return false,"invalid_ui_frame_arguments" end,commands)
                assert(not ok and calls == 1)
                local old_ok, _, old_dropped = WEUI.submit(function(candidate)
                    if candidate[1].kind == "image" then return false,"invalid_ui_command" end
                    return true,nil
                end,commands)
                assert(old_ok and old_dropped)
            end
        )lua";
        LuaHost h;
        const auto loaded = h.load_chunk("component_library_probe.lua", code);
        const auto output = h.eval_runner_update({}, {});
        const auto& out = h.ui_frame().commands;
        if (!loaded.ok || !output.ok || out.size() != 5 || out[0].id != 2 || !out[0].disabled ||
            out[1].text != "Locked" || out[2].id != 3 || !out[2].focus ||
            out[3].text != "Options" || out[4].kind != UiCommand::Kind::progress || !out[4].reverse) {
            std::cerr << "FAIL [component_library]: " << loaded.error << " " << output.error << '\n';
            return 1;
        }
    }

    // Preview stand-in must point at a registered image in a deferred frame.
    {
        LuaHost h;
        h.register_ui_image("portraits/hero");
        auto loaded=h.load_chunk("preview_standin_probe.lua",R"lua(
            function on_runner_update()
                local image={kind="image",asset="portraits/hero",x=1,y=1,w=100,h=100}
                local rect={kind="rect",x=1,y=1,w=100,h=100,color="#000000FF"}
                local opts={preview_fighter=1,preview_deferred=true,preview_standin=2}
                assert(engine.set_ui_frame({rect,image},true,opts))
                local function bad(frame,options)
                    local ok,err=engine.set_ui_frame(frame,true,options)
                    assert(not ok and err=="invalid_preview_standin")
                end
                opts.preview_standin=1; bad({rect,image},opts)
                opts.preview_standin=3; bad({rect,image},opts)
                opts.preview_standin=2; opts.preview_deferred=false; bad({rect,image},opts)
            end
        )lua");
        auto output=h.eval_runner_update({}, {});
        if (!loaded.ok || !output.ok || h.ui_frame().preview_standin!=2) {
            std::cerr << "FAIL [preview_standin]: " << loaded.error << " " << output.error << '\n';
            return 1;
        }
    }

    // Preview pointer events are presentation-only; malformed author options
    // fail atomically, without destroying the last accepted frame.
    {
        LuaHost h;
        auto loaded=h.load_chunk("preview_inspection_probe.lua", R"lua(
            assert(engine.preview_pointer_version()==1 and engine.material_fabric_version()==1)
            function on_runner_update(state,input)
                local commands={{kind="rect",x=1,y=1,w=20,h=20,color="#000000FF"}}
                if state.tick==2 then
                    assert(input.preview_pointer==nil)
                    assert(engine.set_ui_frame(commands))
                    return
                end
                local e=input.preview_pointer
                assert(#e==3 and e[1].kind=="down" and not e[1].touch)
                assert(e[2].kind=="move" and e[2].dx==0.25 and e[2].view_x==0.5)
                assert(e[3].kind=="wheel" and e[3].wheel==-1 and input.menu_item==nil)
                local p={x=10,y=15,w=600,h=300}
                local layers={{slot="Exact cloth",optical_depth=1.25,seat=2,mask_from_base_alpha=true}}
                local opts={layout_id="inspection",preview_fighter=1,preview_pointer=p,preview_rotation={yaw_deg=120,pitch_deg=22,pivot_y=1.6},material_fabric=layers}
                assert(engine.set_ui_frame(commands,true,opts))
                local bad,err=engine.set_ui_frame(commands,true,{preview_fighter=1,preview_pointer=p})
                assert(not bad and err=="invalid_preview_pointer_region")
                bad,err=engine.set_ui_frame(commands,true,{layout_id="x",preview_pointer=p})
                assert(not bad and err=="invalid_preview_pointer_region")
                opts.preview_rotation.pitch_deg=91
                assert(not engine.set_ui_frame(commands,true,opts))
                opts.preview_rotation.pitch_deg=22
                p.w=1278
                assert(not engine.set_ui_frame(commands,true,opts))
                p.w=600
                p.x=0/0
                assert(not engine.set_ui_frame(commands,true,opts))
                p.x=10
                layers[2]=layers[1]
                bad,err=engine.set_ui_frame(commands,true,opts)
                assert(not bad and err=="invalid_material_fabric")
                layers[2]=nil
                layers[1].slot=""
                assert(not engine.set_ui_frame(commands,true,opts))
                layers[1].slot="Exact cloth"
                layers[1].optical_depth=math.huge
                assert(not engine.set_ui_frame(commands,true,opts))
            end
        )lua");
        RunnerState state; state.tick=1;
        RunnerInput in;
        using Kind=PreviewPointerEvent::Kind;
        in.preview_pointer={{Kind::down,false}, {Kind::move,false,.25f,.5f,.25f,0,0,.5f}, {Kind::wheel,false,0,0,0,0,-1.f}};
        const auto eval=h.eval_runner_update(state,in);
        const auto& f=h.ui_frame();
        if (!loaded.ok || !eval.ok || !f.preview_pointer || f.preview_pointer->w!=600 ||
            !f.preview_rotation || f.preview_rotation->yaw_deg!=120 || f.material_fabric.size()!=1 || f.material_fabric[0].seat!=2 || f.material_fabric[0].slot!="Exact cloth") {
            std::cerr << "FAIL [preview_inspection]: " << loaded.error << " " << eval.error << '\n';
            return 1;
        }
        state.tick=2;
        if (!h.eval_runner_update(state,{}).ok || h.ui_frame().preview_pointer || !h.ui_frame().material_fabric.empty())
            return 1;
    }

    // Desktop settings are optional, bounded and completely separate from simulation.
    {
        LuaHost h;
        const auto loaded=h.load_chunk("desktop_settings_probe.lua",R"lua(
            function on_runner_update(state,input)
                local cmds={{kind="button",id=1,x=1,y=1,w=50,h=20,color="#00000000",slider=true,value=.5}}
                if state.tick==2 then assert(input.desktop_window==nil) end
                if state.tick==1 then
                    local d=input.desktop_window
                    assert(d.width==1280 and d.pixel_width==1920 and not d.fullscreen)
                    assert(d.serial==3 and d.error=="window_size_not_available")
                    local a=input.ui_event
                    assert(a.id==1 and a.kind==5 and a.value==.25 and input.menu_item==nil)
                end
                local opts={layout_id="audio",desktop_window={serial=4,width=1600,height=900,fullscreen=false}}
                assert(engine.set_ui_frame(cmds,true,opts))
                opts.desktop_window.width=1
                local ok,err=engine.set_ui_frame(cmds,true,opts)
                assert(not ok and err=="invalid_desktop_window")
                opts.desktop_window.width=1600
                opts.desktop_window.fullscreen=true
                assert(not engine.set_ui_frame(cmds,true,opts))
                opts.desktop_window={serial=5,fullscreen=true}
                assert(engine.set_ui_frame(cmds,true,opts))
                opts.desktop_window.serial=0
                assert(not engine.set_ui_frame(cmds,true,opts))
                opts.desktop_window=nil
                opts.layout_id=nil
                assert(not engine.set_ui_frame(cmds,true,opts))
                opts.layout_id="audio"
                cmds[1].value=1.001
                assert(not engine.set_ui_frame(cmds,true,opts))
            end
        )lua");
        RunnerState frame; frame.tick=1;
        RunnerInput in;
        DesktopWindowState desktop;
        desktop.width=1280;desktop.pixel_width=1920;desktop.serial=3;desktop.error="window_size_not_available";
        in.desktop_window=desktop;in.ui_event=UiInputEvent{1,UiInputEvent::Kind::change,.25f};
        const auto eval=h.eval_runner_update(frame,in);
        const auto& out=h.ui_frame();
        if (!loaded.ok || !eval.ok || !out.desktop_window || !out.desktop_window->fullscreen ||
            out.desktop_window->serial!=5 || out.commands.size()!=1 || !out.commands[0].slider) {
            std::cerr << "FAIL [desktop_settings]: " << loaded.error << " " << eval.error << '\n';
            return 1;
        }
        frame.tick=2;
        if (!h.eval_runner_update(frame,{}).ok) return 1;
    }

    // Head-anchored commands take negative offsets but never accept input targets
    // or mixed coordinate spaces. Headless callers see an absent capability.
    {
        LuaHost h;
        const auto loaded=h.load_chunk("head_ui_probe.lua",R"lua(
            function on_runner_update(state)
                if state.tick==0 then
                    assert(state.head_ui_anchors==nil)
                    return
                end
                assert(state.head_ui_anchors==true)
                local bar={kind="rect",x=-53,y=-15,w=106,h=12,color="#123456FF",head_seat=2}
                local text={kind="text",x=8,y=-39,w=104,h=24,size=16,color="#FFFFFFFF",text="Seat 1",head_seat=1}
                local function reject(key,value)
                    local prev=bar[key]
                    bar[key]=value
                    local ok,reason=engine.set_ui_frame({bar})
                    assert(not ok and reason=="invalid_ui_command",key)
                    bar[key]=prev
                end
                reject("head_seat",3)
                reject("head_seat",0)
                reject("head_seat","2")
                reject("id",1)
                reject("kind","button")
                reject("region",1)
                reject("anchor",{x=0,y=0})
                reject("pivot",{x=0,y=0})
                reject("space","safe")
                reject("space","viewport")
                assert(engine.set_ui_frame({bar,text}))
            end
        )lua");
        RunnerState state{};
        const auto legacy=h.eval_runner_update(state,{});
        state.tick=1;
        state.head_ui_anchors=true;
        const auto eval=h.eval_runner_update(state,{});
        const auto& cmds=h.ui_frame().commands;
        if (!loaded.ok || !legacy.ok || !eval.ok || cmds.size()!=2 ||
            cmds[0].head_seat!=2 || cmds[0].x!=-53 || cmds[0].y!=-15 || cmds[1].head_seat!=1) {
            std::cerr << "FAIL [head_ui]: " << loaded.error << " " << legacy.error << " " << eval.error << '\n';
            return 1;
        }
    }

    // The optional fifth CPU slot is passed through without assigning its policy.
    {
        LuaHost h;
        const auto loaded=h.load_chunk("optional_cpu_slot_probe.lua",R"lua(
            function on_runner_update()
                local ok,reason=engine.start_match(1,2,"arena","versus",6)
                assert(not ok and reason=="invalid_match_selection")
                ok,reason=engine.start_match(1,2,"arena","versus",0)
                assert(not ok and reason=="invalid_match_selection")
                assert(engine.start_match(1,2,"arena","versus",5))
            end
        )lua");
        const auto result=h.eval_runner_update(RunnerState{},{});
        const auto request=h.take_runner_request();
        if(!loaded.ok || !result.ok || !request || request->cpu!=5 || request->mode!="versus") {
            std::cerr << "FAIL [optional_cpu_slot]: " << loaded.error << " " << result.error << '\n';
            return 1;
        }
    }

    // Offline intro is a host presentation clock, with an independent input gate.
    {
        LuaHost h;
        const auto loaded=h.load_chunk("duel_intro_probe.lua",R"lua(
            function on_runner_update(frame)
                assert(frame.duel_intro_step==0)
                local ok,err=engine.start_match(1,2,"arena","practice",1,240)
                assert(not ok and err=="invalid_duel_intro")
                ok,err=engine.start_match(1,2,"arena","versus",3,361)
                assert(not ok and err=="invalid_duel_intro")
                assert(engine.start_match(1,2,"arena","versus",3,240))
            end
        )lua");
        RunnerState frame{};
        frame.duel_intro_step=0;
        const auto result=h.eval_runner_update(frame,{});
        const auto request=h.take_runner_request();
        if(!loaded.ok || !result.ok || !request || request->duel_intro_steps!=240 ||
           request->cpu!=3 || request->mode!="versus") return 1;
        waterengine::runner::DuelIntro intro;
        constexpr we_match_input_v1 held{98,-70,5,5,0}, none{}, released{0,0,0,0,5},
                                   fresh{-80,30,1,1,0};
        if(intro.locked() || intro.cue() || intro.route(fresh).pressed!=1) return 1;
        intro.start(240);
        for(uint32_t i=0;i<240;++i) {
            if(!intro.locked() || intro.cue()!=i) return 1;
            const auto gated=intro.route(held);
            if(gated.x || gated.z || gated.held || gated.pressed || gated.released) return 1;
        }
        if(intro.locked() || intro.cue()!=240) return 1;
        const auto gated=intro.route(held);
        const auto clean_release=intro.route(released);
        const auto forwarded=intro.route(fresh);
        if(gated.x || gated.z || gated.held || gated.pressed ||
           clean_release.released || forwarded.pressed!=1 || forwarded.x!=-80 || forwarded.z!=30) return 1;
        for(uint32_t i=243;i<360;++i) {
            if(intro.cue()!=i) return 1;
            intro.route(none);
        }
        if(intro.cue() || intro.route(fresh).pressed!=1) return 1;
    }
    const auto init_us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
    std::cout << "lua_host_test PASS lua=" << host.lua_runtime_version()
              << " manifest_sha=" << api::kManifestSha256.substr(0, 12)
              << " init_us=" << init_us
              << " mem_bytes=" << host.memory_used_bytes() << '\n';
    return 0;
}
