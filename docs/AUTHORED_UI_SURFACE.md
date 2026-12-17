# Authored UI: platform-surface integration

This layer is for platform hosts, not for game scripts. Game authors keep using
Lua, JSON and project assets. No game-specific state or renderer is required in
the shared layout/input backend.

## Lifetime and coordinate contract

- One waterengine::ui::SurfaceUi per interactive surface. Serialize all access
  to the controller. The host copies a SurfaceSnapshot before publishing it
  to another thread; it must not pass a borrowed reference after unlocking.
- set_metrics takes a nonzero monotonically increasing generation, the actual
  canvas view's local pixel size, and local integer safe insets. Width or height
  zero suspends UI; old generations are ignored. Increment generation on
  surface replacement; changes to size/insets also cancel transient input
  even without a generation change. The scroll offset is in design units and
  persists through rotation or temporary suspension on the same layout.
- By default, the 1280 by 720 design viewport is fitted inside the safe region,
  with equal scale and no stretch. Set fit_design_to_safe false only for a
  deliberate edge-to-edge policy; explicitly safe-anchored content still uses
  the safe rect. Pixel positions are local to the canvas view. Convert dp,
  global screen points, or scaled swap-chain coordinates before calling.
- Use set_frame with the latest parsed Lua UiFrame. Each semantic page needs
  its own stable layout_id while active. Reusing the same layout id for
  unrelated pages also reuses focus/scroll scope. A new layout clears focus
  and scroll; closing/canceling never synthesizes a selection.

## Paint and input

- Paint snapshot.draw in order. Each item refers to snapshot.frame.commands by
  command_index. Draw at box and clip to clip, already intersected with its
  own bounds, ancestor regions and design/safe viewport. Do not round before
  clipping or recompute anchors or nesting in the platform renderer. The host
  handles text reflow, texture decoding and drawing style. Locale selects
  shaping/font hints, not a translation.
- The snapshot also provides hit rectangles (reverse paint order is topmost),
  scroll_clips, and optional paint-only scroll_regions describing visible
  fractions and 0..1 scroll positions. Draw scroll indicators without making
  them additional controls unless the author explicitly requests controls.
  surface_image_geometry applies the common atlas/crop/fit math with actual
  decoded dimensions; argb_from_rgba converts Lua colors for ARGB hosts.
- Handle UI down with native pointer({presented_stamp, pointer_id, down,
  local_px}). Pointer phases are down/move/up/cancel (0..3); results are
  ignored/consumed/stale (0..2). On a down only, ignored means another input
  lane may take ownership; consumed and stale must not pass down to combat.
  Keep each pointer's chosen owner until up/cancel, regardless of visibility
  changes. A stale down is dropped, not replayed in the new scene. On Android,
  dispatch based on pointer ID, not its current MotionEvent array index.
- Stamp revision versions input routing: clipped hit ids/bounds/order, scroll
  clips, layout and metrics. Colors and text alone do not invalidate a stamp.
  Revision zero opts out of the presented-mask check. Only down/wheel need the
  revision; a captured gesture continues across revisions, not generations.
- One UI pointer may drag. If it travels 8 design pixels in a scroll region,
  it ceases to be a tap even at the limit. Scroll uses the region captured
  at down and may continue outside it, bubbling remaining travel to parents.
  A press that moves out of its hit rectangle is canceled, even if it returns
  before up. Use cancel_all(generation) for OS ACTION_CANCEL/interruptions;
  it keeps page scroll. Extra GUI fingers do not replace the first; fingers
  starting outside UI may use the separate gameplay lane.
- move_focus and confirm report whether the UI handled a key. With focus outside
  view, the first confirm only reveals that item. Forward the next confirm to
  activate. Do not treat a held confirm's OS repeat as fresh activation edges.
  wheel accepts positive later-content deltas in design units.
- apply_next transfers at most one ordered edge per RunnerInput callback:
  1 focus, 2 press, 3 activate, 4 cancel. Only activate includes the optional
  legacy menu_item; the author consumes the activation once. The engine caps
  the backlog at 32; overload clears unreliable queued edges, cancels an
  in-flight activation, and increments dropped_event_batches.

## Acceptance

- tests/ui_canvas_test.cpp includes the shared surface fixture. Exercise
  portrait/landscape insets and nested clipping, painter/target agreement,
  pointer-owner split, capture and cancellation, hidden-focus confirm guard,
  old generation or revision rejection, and event overload failure-closed.
- tests/ui_surface_lua_test.cpp links the usual script, Lua and core libraries
  and takes tests/lua_samples/surface_ui_flow.lua as its argument. It submits
  a real Lua-authored Japanese UI, two regions and an atlas id, returns ordered
  activations 239 and 211 to Lua exactly once, and verifies preserved offsets
  and stale rejection after rotation. Neither test requires a game plugin.
- On a physical Android device, run the authored frame and check clipped text,
  atlas alpha, hidden rows, safe areas, pointer leaving or canceled by the OS,
  split touch owners, D-pad reveal/confirm, rotation with an active finger,
  background/foreground re-entry, and that a combat gesture still works.
  Host and device verification is distinct from an ARM64 cross-build.