-- Optional author-only adapter. Reuse the exact same Studio screen renderer.
local function register_studio_review()
    local render_normal=on_runner_update
    local last=""
    ---@type RunnerInput
    local no_input={up=false,down=false,left=false,right=false,confirm=false,back=false,restart=false}
    ---@param page string
    ---@param fixture string
    ---@param language string
    ---@param frame RunnerState
    function on_author_ui_preview(page,fixture,language,frame,_)
        if page~="calibration" or language~="en" then return false end
        if last~=fixture then
            last=fixture
            orbit=fixture=="orbit"
            inspect=fixture=="detail"
            model=fixture=="copper" and 2 or 1
            seq=t
        end
        render_normal(frame,no_input)
        return true
    end
end
register_studio_review()
