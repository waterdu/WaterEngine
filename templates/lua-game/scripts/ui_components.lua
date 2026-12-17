-- WaterEngine optional Lua author helpers. Prefix the project's flow script with
-- this source; WEUI stays local, and no runtime module loader is required.
---@class WEUIButtonOptions
---@field id integer
---@field x number
---@field y number
---@field w number
---@field h number
---@field label string?
---@field color string?
---@field text_color string?
---@field radius number?
---@field disabled boolean?
---@field focus boolean?
---@field region integer?

---@class WEUIRow
---@field id integer
---@field label string
---@field disabled boolean?

---@class WEUIListOptions
---@field x number
---@field y number
---@field w number
---@field row_height number
---@field gap number?
---@field first integer?
---@field last integer?
---@field focused integer?
---@field region integer?

---@class WEUIProgressOptions
---@field x number
---@field y number
---@field w number
---@field h number
---@field value number
---@field reverse boolean?
---@field color string?
---@field to string?
---@field fill_to string?
---@field radius number?
---@field region integer?

local WEUI = {}

---@param out UiCommand[]
---@param o WEUIButtonOptions
function WEUI.button(out, o)
    assert(math.type(o.id) == "integer" and o.id >= 1 and o.id <= 255, "button id must be 1..255")
    local label = o.label ~= nil and o.label ~= ""
    assert(#out + (label and 2 or 1) <= 128, "UI command budget exceeded")
    out[#out + 1] = {
        kind="button", id=o.id, x=o.x, y=o.y, w=o.w, h=o.h, color=o.color or "#203049FF",
        radius=o.radius or 6, disabled=o.disabled, focus=o.focus, region=o.region,
    }
    if label then
        -- Decorative text does not claim the button's hit target.
        out[#out + 1] = {
            kind="text", x=o.x, y=o.y, w=o.w, h=o.h,
            text=o.label, size=math.max(12,math.min(24,math.floor(o.h * 0.55))),
            align="center", overflow="ellipsis", color=o.text_color or "#FFFFFFFF", region=o.region,
        }
    end
end

---@param out UiCommand[]
---@param rows WEUIRow[]
---@param o WEUIListOptions
function WEUI.list(out, rows, o)
    local first, last = o.first or 1, o.last or #rows
    assert(math.type(first) == "integer" and math.type(last) == "integer" and
        first >= 1 and last <= #rows and first <= last + 1, "invalid list range")
    local stride = o.row_height + (o.gap or 4)
    for i = first,last do
        local row = rows[i]
        WEUI.button(out, {
            id=row.id, label=row.label, disabled=row.disabled, focus=row.id == o.focused,
            x=o.x, y=o.y+(i-first)*stride, w=o.w, h=o.row_height, region=o.region,
        })
    end
end

---@param out UiCommand[]
---@param o WEUIProgressOptions
function WEUI.progress(out, o)
    assert(#out < 128, "UI command budget exceeded")
    assert(o.value >= 0 and o.value <= 1, "progress value must be finite and in 0..1")
    out[#out + 1] = {
        kind="progress", x=o.x, y=o.y, w=o.w, h=o.h, value=o.value, reverse=o.reverse,
        color=o.color or "#142036FF", to=o.to or "#69B6FFFF", fill_to=o.fill_to,
        radius=o.radius or 4, region=o.region,
    }
end

---@param id integer?
---@param rows WEUIRow[]?
---@return integer?
local function enabled_id(id, rows)
    if type(id) ~= "number" or math.type(id) ~= "integer" or id < 1 or id > 255 then return nil end
    if not rows then return id end
    for _, row in ipairs(rows) do
        if row.id == id then return not row.disabled and id or nil end
    end
end

-- Call once per Runner update for the current screen. Never dispatch
-- menu_item and ui_event separately; they can carry the same activation.
---@param input RunnerInput
---@param rows WEUIRow[]?
---@param keyboard_focus integer?
---@return integer?
function WEUI.activation(input, rows, keyboard_focus)
    if input.back then return nil end
    if input.menu_item ~= nil then return enabled_id(input.menu_item, rows) end
    local event = input.ui_event
    if event and event.kind == 3 then return enabled_id(event.id, rows) end
    if input.confirm and (not event or event.kind == 1) then return enabled_id(keyboard_focus, rows) end
end

---@param input RunnerInput
---@param rows WEUIRow[]
---@param current integer?
---@param wrap boolean?
---@return integer?
function WEUI.focus(input, rows, current, wrap)
    local event = input.ui_event
    if event and event.kind == 1 then
        return enabled_id(event.id, rows) or enabled_id(current, rows)
    end
    local direction = (input.down and 1 or 0) - (input.up and 1 or 0)
    if direction == 0 then return enabled_id(current, rows) end
    local active = {}
    local found = 0
    for _, row in ipairs(rows) do
        if not row.disabled then
            active[#active + 1] = row.id
            if row.id == current then found = #active end
        end
    end
    if #active == 0 then return nil end
    if found == 0 then return active[direction < 0 and #active or 1] end
    local i = found + direction
    if wrap == false then i = math.max(1,math.min(#active,i)) else i = (i - 1) % #active + 1 end
    return active[i]
end

---@param submit fun(commands:UiCommand[],hide_legacy:boolean?,options:UiFrameOptions?):boolean,string?
---@param commands UiCommand[]
---@param hide_legacy boolean?
---@param options UiFrameOptions?
---@return boolean ok, string? err, boolean without_images
function WEUI.submit(submit, commands, hide_legacy, options)
    local ok, err = submit(commands, hide_legacy, options)
    if ok or (err ~= "unknown_ui_image" and err ~= "invalid_ui_command") then
        return ok, err, false
    end
    local no_images = {}
    for _, c in ipairs(commands) do
        if c.kind ~= "image" then no_images[#no_images + 1] = c end
    end
    if #no_images == 0 or #no_images == #commands then return false, err, false end
    local recovered, failure = submit(no_images, hide_legacy, options)
    if not recovered then return false, failure or err, false end
    return true, nil, true
end
