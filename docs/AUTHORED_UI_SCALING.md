# Desktop authored UI scaling

WaterEngine Desktop Runner uses a 1280 × 720 design canvas. Choose a single
scale policy for each page with the third parameter of engine.set_ui_frame:

    local commands = {
        { kind="button", id=1, focus=true, space="safe",
          x=-24, y=24, w=72, h=48, anchor={x=1,y=0}, pivot={x=1,y=0},
          color="#30465EFF", hover_color="#54769BFF" },
        { kind="rect", space="safe",
          x=0, y=-32, w=320, h=16, anchor={x=.5,y=1}, pivot={x=.5,y=1},
          color="#2CCDEAFF" },
    }
    assert(engine.set_ui_frame(commands, true, {
        layout_id="in_game", scale_mode="balanced"
    }))

- *fit* (default): uniform scale = min(framebuffer width / 1280,
  framebuffer height / 720). The whole centered design fits in the framebuffer.
  Good for fixed composition, such as a full selection grid.
- *balanced*: uniform scale = sqrt((framebuffer width / 1280) ×
  (framebuffer height / 720)). Still no stretch. On a wide display it
  can crop the top and bottom of the centered design; on a tall display it
  can crop the sides. Reserve design space for center-aligned panels or
  decoration; use safe-space anchors for important edge controls.
- *space="safe"*: anchors to the physical surface's safe rectangle independently
  of the centered design. Sizes, offsets, font sizes and the touch threshold
  still follow the selected uniform scale. Anchor the button to actual safe
  top right and the bar to safe bottom center, as in the example.
- The same transform and ancestor clips apply to painting, pointer hit,
  directional focus and nested scrolling. A clipped-out element does not
  keep an invisible pointer hit box. A clipped scroll child can still receive
  directional focus when its scroll region can reveal it.
- Renderer and input use framebuffer pixels, not OS logical window points.
  For world labels, the host's screen-to-design inverse must use the same
  scale mode as the authored controls. Keep that mode stable for the lifetime
  of a page when tracked world labels are present.

At 1280 × 720 the two policies are equal; at 1920 × 720 they scale by 1 and
1.224745 respectively. Invalid option values fail with
invalid_ui_scale_mode rather than replacing the last accepted frame.
The legacy (non-authored) HUD and external surface hosts do not change from
this desktop feature. On an external host, consult that host's [surface
contract](AUTHORED_UI_SURFACE.md) and do not assume mode support.


## Full-window backdrops

For a root rectangle that deliberately ignores the design crop and safe
insets, use space="viewport". The 1280 × 720 coordinates for that rectangle
map independently to the framebuffer width and height. This makes the
following command fill the actual window in both scaling modes:

    { kind="rect", space="viewport", x=0, y=0, w=1280, h=720,
      color="#00000088", id=250 }

Append the backdrop after ordinary page content and before the modal panel.
Omit the id for paint only; with an id, the same framebuffer rectangle
receives pointer hits and later interactive controls take precedence. Only
use this mode on a root rect, with no anchor, pivot or region. Put readable
content and controls in design or safe space as usual.

## Navigation across authored pages

Use interactive button IDs from 1 to 255. A painted root rectangle can omit
its ID; if assigned one for hit testing, it stays in that same range. An
out-of-range ID rejects the **whole submitted frame**, including valid
commands next to it. Treat engine.set_ui_frame's false/error return as an
authoring error to record or assert during development:

    local ok, err = engine.set_ui_frame(commands, true, { layout_id="choose_mode" })
    assert(ok, err)

Submit a frame on every runner update that needs a visible authored page.
When an action changes the page, build the new frame in that update and
do not dispatch the input edge a second time. Keep layout_id stable while
a page is open and distinct from an unrelated page or a modal; changing
that scope clears old focus, pending pointer press and scroll state. Keep
the command geometry in the same scale policy used for drawing and hit
testing.

Use focus=true for a button in keyboard navigation and disabled=true for
an option that is visible but unavailable. Disabled elements are neither
focus targets nor clickable. Mouse down, focus, and cancellation do not commit a choice. Act on ui_event.kind==3 (activate). The legacy
menu_item is also filled for that same activation, not a separate event.
A key with no active Canvas focus may reach the Lua confirm/back fallback,
so the author should still enforce the current page and option eligibility.
For a match transition use the existing start_match, restart_match and
return_to_menu requests rather than holding on to an earlier Canvas press
or reproducing battle state inside a menu script.
