---@type { warned: boolean, loaded: boolean }
local state = {
    warned = false,
    loaded = false
}

---@param sim SimSummary
---@return nil
function on_sim_summary(sim)
    if not state.loaded then
        engine.load_level("starter_arena")
        engine.play_audio_cue("bgm.starter", 0.7)
        assert(engine.set_hud_state(
            "WaterEngine Lua starter", "Lua project running", 1.0,
            "", 0.0, "", "", "", false))
        state.loaded = true
    end

    if sim.p1_hp < 30 and not state.warned then
        engine.emit_hint("low_hp", "Low health, watch out!", "sfx.warning")
        engine.spawn_vfx("hit_spark", 0.0, 1.0, 0.0, 0.0)
        engine.set_camera_cue(0.25, -4.0, 150)
        state.warned = true
    end

    return nil
end
