# Touch controls: floating movement and image glyphs

This is an optional extension to schema 1 for Windows `--mobile-touch-preview` and the Android project surface. It does not change ordinary desktop controls or game simulation. Windows preview is not an Android device test. See [baseline API and input bits](PUBLIC_API.md#windows-landscape-touch-preview-and-authoritative-movement) and the [working Lua-game template](../templates/lua-game/data/touch_layout.json).

```json
{"floating_move":{"width":667,"height":602,"eight_way":true},"dead_zone_permille":150}
```

Add these fields to the root of the existing touch layout. Width and height must be integers 100–1000, in thousandths of the **short** safe side. The bottom-left rectangle captures movement after authored UI and buttons. A contact appears neutral at its first press; the base then stays fixed until release and the thumb is clamped to the radius (even outside the rectangle). The base returns on release, lost focus or layout change. A second contact in the rectangle does not steal the stick or become an orbit; a second contact on a button still works. Empty-space drag and camera pinch use only unclaimed contacts. `eight_way:true` emits full eight directions outside the dead zone (diagonal x/z components 90/127); `false` uses radial analog scaling.

```json
{"id":"primary","action":"a","anchor":"bottom_right","x":259,"y":176,"radius":93,"icon":"touch/action"}
```

Pad `anchor` accepts `bottom_left` or `bottom_right`. `x` and `y` are insets from that side and bottom, in integer thousandths of the short safe side. Without an anchor, centers still use the width and height of the safe area. Radius uses the short side in either case; the idle center is clamped inside safe area and gutter. Leave out `floating_move` for fixed movement.

Register PNG/JPEG in presentation `ui_images`, for example `"ui_images":{"touch/action":"assets/ui/action.png"}`. Then `icon` refers to this ID, never a file path, and only the host's existing registered image cache may decode it. IDs are limited to 40 ASCII characters; each slash-separated segment contains only letters, digits, hyphen and underscore. Unknown or absent images do not prevent input (button text fallback). Malformed new fields are rejected by the Windows preview and Android project layout loader. Control and Lua input bits are unchanged.

Run CTest `input.touch_preview` for old and new layouts, floating capture outside the old disc, dead zone, fixed origin, saturated diagonal, simultaneous jump, focus and inset clearing, invalid geometry and icon IDs, and camera pinch.
