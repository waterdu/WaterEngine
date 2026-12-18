---@param page string
---@param fixture string
---@param language string
---@param frame RunnerState
---@param input AuthorUiInput
function on_author_ui_preview(page,fixture,language,frame,input)
    assert(page=="settings" and language=="en" and frame.mode=="menu" and not frame.direct_available)
    assert(type(input.touch)=="boolean")
    assert(engine.load_kv("preview_probe")==nil)
    local saved,reason=engine.save_kv("preview_probe","must not be saved")
    assert(not saved and reason=="invalid_save_kv_input")
    if fixture=="confirm" then
        -- Author host does not execute this queued native request.
        assert(engine.start_match(1,2,"synthetic","practice",1))
    end
    settings(fixture=="confirm")
end
