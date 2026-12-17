-- Negative test (static analysis): unknown global identifier. Rejected by LuaLS undefined-global.
---@param summary SimSummary
---@return string?
function on_sim_summary(summary)
    if summary.health < unknown_global_threshold then
        return "low"
    end
    return nil
end
