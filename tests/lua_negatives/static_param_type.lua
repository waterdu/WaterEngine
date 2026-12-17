-- Negative test (static analysis): wrong argument type for engine.emit_hint. Rejected by LuaLS param-type-mismatch.
---@param summary SimSummary
---@return string?
function on_sim_summary(summary)
    if summary.health < 5000 then
        engine.emit_hint(123, "low hp", "ui.hint.low_hp")
    end
    return nil
end
