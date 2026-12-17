-- D02a/D02b positive sample script: strictly typed against tools/lua_defs/waterengine.lua.

---@param summary SimSummary
---@return string?
function on_sim_summary(summary)
    if summary.rules_version < 3 or summary.p1_max_hp <= 0 then
        return nil
    end
    if summary.health * 100 <= 50 * summary.p1_max_hp then
        local text = string.format("LOW_HP tick=%d hp=%d/%d", summary.tick, summary.p1_hp, summary.p1_max_hp)
        local ok = engine.emit_hint("low_hp_warn", text, "ui.hint.low_hp")
        if ok then
            return text
        end
    end
    return nil
end
