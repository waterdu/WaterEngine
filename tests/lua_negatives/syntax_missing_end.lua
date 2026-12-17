-- Negative test (syntax): missing 'end' keyword. Rejected by luac -p.
---@param summary SimSummary
---@return string?
function on_sim_summary(summary)
    if summary.health < 5000 then
        return "low"
end
