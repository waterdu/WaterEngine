if(NOT DEFINED RUNNER OR NOT DEFINED TEMPLATE_DIR OR NOT DEFINED FIXTURE)
    message(FATAL_ERROR "Missing runner test inputs")
endif()

function(check_run game_dir expect_success pattern)
    execute_process(COMMAND "${RUNNER}" --game "${game_dir}" --headless --ticks 3
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    string(APPEND output "\n${error}")
    if(expect_success AND NOT "${status}" STREQUAL "0")
        message(FATAL_ERROR "Expected project to start, got ${status}: ${output}")
    elseif(NOT expect_success AND NOT "${status}" STREQUAL "1")
        message(FATAL_ERROR "Expected project to fail, got ${status}: ${output}")
    endif()
    if(NOT output MATCHES "${pattern}")
        message(FATAL_ERROR "Expected '${pattern}', got: ${output}")
    endif()
endfunction()

if(CASE STREQUAL "starter")
    check_run("${TEMPLATE_DIR}" TRUE "LEVEL_REQUEST starter_arena[\r\n]+WATERENGINE_GAME_OK id=my_lua_game ticks=3")
    return()
endif()

file(MAKE_DIRECTORY "${FIXTURE}/scripts")
set(valid [=[{"schema":1,"id":"second_game","title":"Second Lua game","entry_script":"scripts/tick.lua","window":{"width":800,"height":480}}]=])
if(CASE STREQUAL "json_refs")
    file(MAKE_DIRECTORY "${FIXTURE}/config" "${FIXTURE}/data/skills")
    file(WRITE "${FIXTURE}/game.json" [=[{"$ref":"config/main.json"}]=])
    file(WRITE "${FIXTURE}/config/main.json" "${valid}")
    file(WRITE "${FIXTURE}/data/character.json" [=[{"skill":{"$ref":"skills/A.json"}}]=])
    file(WRITE "${FIXTURE}/data/skills/A.json" [=[{"$type":"skill","$id":"A","data":{"damage":500}}]=])
    file(WRITE "${FIXTURE}/scripts/tick.lua" [=[
function on_sim_summary(s)
    local bytes = assert(engine.read_json("data/character.json"))
    assert(bytes:find("$ref", 1, true))
    local a, why = engine.read_json_table("data/character.json")
    if not a then return why end
    assert(a.skill.damage == 500)
    return "RESOLVED_BY_RUNNER_AND_LUA"
end
]=])
    check_run("${FIXTURE}" TRUE "RESOLVED_BY_RUNNER_AND_LUA")
    file(WRITE "${FIXTURE}/data/skills/A.json" [=[{"$ref":"../character.json"}]=])
    check_run("${FIXTURE}" TRUE "cyclic reference")
    file(WRITE "${FIXTURE}/game.json" [=[{"$ref":"../outside.json"}]=])
    check_run("${FIXTURE}" FALSE "reference leaves project root")
elseif(CASE STREQUAL "standalone")
    file(WRITE "${FIXTURE}/game.json" "${valid}")
    file(WRITE "${FIXTURE}/scripts/tick.lua" [=[
local calls = 0
function on_sim_summary(s)
    calls = calls + 1
    assert(s.tick == calls)
    if calls == 3 then return "SECOND_GAME_REACHED_TICK_3" end
end
]=])
    check_run("${FIXTURE}" TRUE "SECOND_GAME_REACHED_TICK_3[\r\n]+WATERENGINE_GAME_OK id=second_game ticks=3 resolution=800x480")
elseif(CASE STREQUAL "script_paths")
    file(MAKE_DIRECTORY "${FIXTURE}/lua/nested")
    file(WRITE "${FIXTURE}/lua/nested/tick.lua" [=[
function on_sim_summary(s)
    if s.tick == 3 then return "CUSTOM_LUA_DIRECTORY" end
end
]=])
    string(REPLACE "scripts/tick.lua" "lua/nested/tick.lua" layout "${valid}")
    file(WRITE "${FIXTURE}/game.json" "${layout}")
    check_run("${FIXTURE}" TRUE "CUSTOM_LUA_DIRECTORY")
    file(WRITE "${FIXTURE}/tick.lua" "function on_sim_summary() return 'ROOT_LUA_OK' end")
    string(REPLACE "scripts/tick.lua" "tick.lua" root_layout "${valid}")
    file(WRITE "${FIXTURE}/game.json" "${root_layout}")
    check_run("${FIXTURE}" TRUE "ROOT_LUA_OK")
    foreach(path ../escape.lua lua/../tick.lua lua/./tick.lua lua//tick.lua /tick.lua C:/tick.lua lua/tick.json)
        string(REPLACE "scripts/tick.lua" "${path}" invalid "${valid}")
        file(WRITE "${FIXTURE}/game.json" "${invalid}")
        check_run("${FIXTURE}" FALSE "game.json.entry_script: expected a relative")
    endforeach()
    foreach(field flow_script match_recipe)
        if(field STREQUAL "flow_script")
            set(extra [=["flow_script":"../escape.lua"]=])
        else()
            set(extra [=["match_module":"fake","match_recipe":{"script":"lua/../tick.lua","data":"data/skills.json"}]=])
        endif()
        string(REPLACE [["schema":1,]] "\"schema\":1,${extra}," invalid "${layout}")
        file(WRITE "${FIXTURE}/game.json" "${invalid}")
        check_run("${FIXTURE}" FALSE "game.json.${field}: expected")
    endforeach()
elseif(CASE STREQUAL "headless_flow_cues")
    string(REPLACE [["schema":1,]] [["schema":1,"flow_script":"scripts/flow.lua",]] flow_game "${valid}")
    file(WRITE "${FIXTURE}/game.json" "${flow_game}")
    file(WRITE "${FIXTURE}/scripts/tick.lua" "function on_sim_summary(s) end")
    file(WRITE "${FIXTURE}/scripts/flow.lua" [=[
local count = 0
function on_runner_update()
    count = count + 1
    if count == 1 then
        local ok, err = engine.spawn_vfx("ring", math.huge, 1, 0, 0)
        assert(not ok and err == "invalid_spawn_vfx_value")
        for i = 1, 128 do assert(engine.spawn_vfx("ring", 0, 1, 0, 0)) end
        ok, err = engine.spawn_vfx("ring", 0, 1, 0, 0)
        assert(not ok and err == "vfx_queue_limit")
        print("HEADLESS_FLOW_VFX_LIMIT_OK")
    else
        local ok, err = engine.spawn_vfx("ring", 0, 1, 0, 0)
        assert(ok, "flow update " .. count .. ": " .. tostring(err))
    end
    assert(engine.set_camera_cue(0, 0, 80))
    if count == 130 then print("HEADLESS_FLOW_VFX_DRAIN_OK") end
end
]=])
    execute_process(COMMAND "${RUNNER}" --game "${FIXTURE}" --headless --ticks 130
        --save-dir "${FIXTURE}/profile" WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT "${status}" STREQUAL "0" OR NOT output MATCHES "HEADLESS_FLOW_VFX_LIMIT_OK" OR
        NOT output MATCHES "HEADLESS_FLOW_VFX_DRAIN_OK" OR NOT output MATCHES "WATERENGINE_GAME_OK id=second_game ticks=130")
        message(FATAL_ERROR "Expected headless cue discard without weakening same-update limits: ${status}: ${output}${error}")
    endif()
elseif(CASE STREQUAL "action_effects")
    string(REPLACE [["schema":1,]] [["schema":1,"presentation":"presentation.json",]] game "${valid}")
    file(WRITE "${FIXTURE}/game.json" "${game}")
    file(WRITE "${FIXTURE}/scripts/tick.lua" "function on_sim_summary(s) end")
    # Headless tests parse, but do not claim to load, the placeholder GLB.
    file(MAKE_DIRECTORY "${FIXTURE}/assets")
    file(WRITE "${FIXTURE}/assets/placeholder.glb" "parser-only fixture")
    set(present [=[
{"schema":1,"effects":{"arc":{"shape":"slash","rgb":65535,"life_ticks":12}},
 "characters":{"7":{"model":"assets/placeholder.glb",
 "animations":{"idle":"idle","walk":"walk","attack":"attack","hit":"hit","ko":"ko"},
 "action_effects_authority":true,"action_effects":{"1":[{"effect":"arc","start_tick":12,"opacity_percent":43,"offset_cm":[15,140,48],
 "rotation_ppm":[707107,0,0,707107],"sweep_degrees":-52,"scale_percent":115}]}}}}
]=])
    file(WRITE "${FIXTURE}/presentation.json" "${present}")
    check_run("${FIXTURE}" TRUE "WATERENGINE_GAME_OK id=second_game")
    macro(check_action_error token substitute diagnostic)
        string(REPLACE "${token}" "${substitute}" invalid "${present}")
        file(WRITE "${FIXTURE}/presentation.json" "${invalid}")
        check_run("${FIXTURE}" FALSE "${diagnostic}")
    endmacro()
    check_action_error([=["effect":"arc"]=] [=["effect":"missing"]=] "unregistered effect cue")
    check_action_error("[707107,0,0,707107]" "[0,0,0,0]" "normalized XYZW quaternion")
    check_action_error("[15,140,48]" "[15,140,501]" "component outside supported range")
    string(REPLACE [=["shape":"slash"]=] [=["shape":"slash_triple"]=] triple "${present}")
    file(WRITE "${FIXTURE}/presentation.json" "${triple}")
    check_run("${FIXTURE}" TRUE "WATERENGINE_GAME_OK id=second_game")
    check_action_error([=["shape":"slash"]=] [=["shape":"arbitrary-mesh"]=] "expected spark, ring, slash, slash_triple, impact_burst, spark_spray, or sprite")
    check_action_error([=["opacity_percent":43]=] [=["opacity_percent":101]=] "opacity_percent")
    check_action_error([=["opacity_percent":43]=] [=["opacity_percent":-1]=] "opacity_percent")
    check_action_error([=["opacity_percent":43]=] [=["opacity_percent":"43"]=] "opacity_percent")
    check_action_error([=["start_tick":12]=] [=["start_tick":-1]=] "start_tick")
    check_action_error([=["action_effects":{"1"]=] [=["action_effects":{"01"]=] "canonical skill IDs")
    check_action_error([=["action_effects_authority":true]=] [=["action_effects_authority":"true"]=] "action_effects_authority")
    check_action_error([=["action_effects":{"1"]=] [=["not_action_effects":{"1"]=] "requires authored action_effects")
    # W4 v2: curves, velocity/stretch and layered effects parse; bad refs/cycles reject.
    string(REPLACE [==[{"schema":1,"effects":{]==]
        [==[{"schema":1,"effects":{"glow":{"shape":"spark","rgb":255},]==] with_glow "${present}")
    string(REPLACE [==["shape":"slash","rgb":65535,"life_ticks":12]==]
        [==["shape":"slash","rgb":65535,"life_ticks":12,"rgb_end":16711680,"scale_curve":[100,150,100],"alpha_curve":[100,40,0],"velocity_cm":[120,-20,0],"stretch":true,"layers":[{"effect":"glow","delay_ticks":2,"scale_percent":80,"opacity_percent":60,"offset_cm":[0,10,-5],"yaw_degrees":15}]]==]
        layered "${with_glow}")
    file(WRITE "${FIXTURE}/presentation.json" "${layered}")
    check_run("${FIXTURE}" TRUE "WATERENGINE_GAME_OK id=second_game")
    check_action_error([==["life_ticks":12]==] [==["life_ticks":12,"layers":[{"effect":"missing"}]]==] "unknown effect reference")
    check_action_error([==["life_ticks":12]==] [==["life_ticks":12,"layers":[{"effect":"arc"}]]==] "effect cannot layer itself")
    check_action_error([==["life_ticks":12]==] [==["life_ticks":12,"scale_curve":[100]]==] "expected an array of 2..8 integers")
    check_action_error([==["life_ticks":12]==] [==["life_ticks":12,"velocity_cm":[1,2]]==] "expected .x,y,z. integers")
elseif(CASE STREQUAL "traversal")
    string(REPLACE "scripts/tick.lua" "scripts/../escape.lua" invalid "${valid}")
    file(WRITE "${FIXTURE}/game.json" "${invalid}")
    file(WRITE "${FIXTURE}/escape.lua" "error('outside the script directory')")
    check_run("${FIXTURE}" FALSE "entry_script: expected a relative")
elseif(CASE STREQUAL "schema")
    string(REPLACE "\"schema\":1" "\"schema\":7" invalid "${valid}")
    file(WRITE "${FIXTURE}/game.json" "${invalid}")
    check_run("${FIXTURE}" FALSE "game.json.schema: supported version is 1")
elseif(CASE STREQUAL "syntax")
    file(WRITE "${FIXTURE}/game.json" "${valid}")
    file(WRITE "${FIXTURE}/scripts/tick.lua" "function on_sim_summary(")
    check_run("${FIXTURE}" FALSE "scripts/tick.lua.*expected")
elseif(CASE STREQUAL "module_id")
    string(REPLACE "\"schema\":1" "\"schema\":1,\"match_module\":\"../module\"" invalid "${valid}")
    file(WRITE "${FIXTURE}/game.json" "${invalid}")
    check_run("${FIXTURE}" FALSE "game.json.match_module: expected a registered module ID")
elseif(CASE STREQUAL "project_dll")
    string(REPLACE "\"schema\":1" "\"schema\":1,\"match_module\":\"zz_missing_content_module\",\"default_level\":\"test_arena\"" declared "${valid}")
    file(MAKE_DIRECTORY "${FIXTURE}/data/levels" "${FIXTURE}/plugins")
    file(WRITE "${FIXTURE}/game.json" "${declared}")
    file(WRITE "${FIXTURE}/scripts/tick.lua" "function on_sim_summary(s) end")
    file(WRITE "${FIXTURE}/data/levels/test_arena.json" "{}")
    file(WRITE "${FIXTURE}/plugins/zz_missing_content_module.dll" "must not be loaded")
    check_run("${FIXTURE}" TRUE "WATERENGINE_GAME_OK id=second_game")
    execute_process(COMMAND "${RUNNER}" --game "${FIXTURE}" --native --headless
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT "${status}" STREQUAL "1" OR NOT error MATCHES "native match module is not installed|available only in the Windows preview")
        message(FATAL_ERROR "Expected project DLL to be ignored, got ${status}: ${output}${error}")
    endif()

elseif(CASE STREQUAL "duplicate")
    string(REPLACE "\"schema\":1" "\"schema\":1,\"schema\":1" invalid "${valid}")
    file(WRITE "${FIXTURE}/game.json" "${invalid}")
    check_run("${FIXTURE}" FALSE "duplicate_object_key")
else()
    message(FATAL_ERROR "Unknown test case: ${CASE}")
endif()
