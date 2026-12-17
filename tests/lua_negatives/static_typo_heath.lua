-- Negative test (static analysis): typo 'heath' instead of 'health'. Rejected by LuaLS undefined-field.
---@param summary SimSummary
---@return string?
function on_sim_summary(summary)
    if summary.heath < 5000 then
        return "low"
    end
    return nil
end
