# Optional Runner combat HUD

Read these fields in the existing on_runner_update(state, input) callback. The [generated signatures](LUA_API_SIGNATURES.md) come from api_manifest.json.

- local_seat is the native provider's local **input** seat (1 or 2), not the active camera target, a screen side, or a character ID. It can be nil, including older providers, previews, and modes whose local seat the provider cannot prove.
- p1_head / p2_head are projected anchor points (x,y); p1_body / p2_body are approximate projected body rectangles (left,top,right,bottom). Coordinates use 1280×720 design space, from the last rendered camera, not window pixels. In-front values may be outside the viewport; clip or clamp as a UI design decision. A point behind the near side is omitted, not projected backwards. The bounds are for arranging HUD, not a gameplay hitbox or an occlusion test. Projection is supplied by a graphical desktop match; it can be absent, including on first render and in headless mode. Older pN_screen coordinates still have their original clipped-center contract.
- p1_received / p2_received are optional last-confirmed observations grouped by **receiver**. Each has the attacking seat (source), settlement tick, damage in game HP units, hits, rate_bp (10000 = 100%), limit_percent, counter and limit_break flags. This is not an animation's chain_stage. A value may be retained after the chain ends so a display can decay; a provider defines combo and guard semantics. Use a new round or return to menu to clear visual age. Lua cannot modify simulation through these tables.
- A game plugin may expose the separately versioned we_read_match_combat_hud_v1 C symbol. The Runner checks struct size, round, tick, bounded flags/values and seat direction. Unknown or missing support does not affect a game's required ABI, simulation, netcode or older UI. Never infer a confirmed combo from differences in HP, animation or input.

~~~lua
function on_runner_update(s)
    if (s.mode ~= "versus" and s.mode ~= "practice") or not s.local_seat then return end
    local enemy = 3 - s.local_seat
    local head, dealt
    if enemy == 2 then
        head, dealt = s.p2_head, s.p2_received
    else
        head, dealt = s.p1_head, s.p1_received
    end
    if not head or not dealt then return end
    local x = math.max(50, math.min(1230, head.x))
    local y = math.max(20, math.min(700, head.y))
    engine.set_ui_frame({ {
        kind = "text", x = x - 50, y = y, w = 100, h = 22,
        text = tostring(dealt.hits) .. " HIT", size = 15, align = "center"
    } })
end
~~~

Regression: lua_host_test exercises populated P2 ownership, offscreen projection and true-hit fields as well as nil on a legacy callback frame. A provider should additionally check real hit, guard, stale tick, round restart and unrecognized ABI data on its integration suite. No mobile rendering claim is made.
