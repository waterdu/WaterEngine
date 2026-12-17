# Desktop display settings and authored sliders

The Lua source of truth is [`src/script/api_manifest.json`](../src/script/api_manifest.json). The definitions are optional. Older or non-desktop hosts omit `input.desktop_window`; authors must hide desktop-only controls and can use discrete button controls for portable audio adjustment.

## Display

Check `input.desktop_window` in `on_runner_update`. The snapshot contains `serial`, `width`, `height` (SDL logical dimensions), `pixel_width`, `pixel_height` (actual drawable dimensions), `fullscreen`, available `max_width/max_height` in the current usable display area, and an optional `error`. The launcher keeps the project manifest's initial window size unless the game submits an override.

Add `desktop_window={serial=1,fullscreen=false,width=1600,height=900}` to the third argument of `engine.set_ui_frame`. For borderless fullscreen submit only `{serial=2,fullscreen=true}`. It uses the current desktop and never switches the physical monitor's video mode. Window sizes are limited to 640–7680 × 360–4320 and must fit the current usable area. The acknowledgement with the same `serial` reports actual values; an unsafe fit returns `window_size_not_available` without changing the window. A failed SDL apply reports `window_change_failed` and tries to restore the previous mode. Invalid Lua shapes are rejected with `invalid_desktop_window`. Use a new serial per request; the engine ignores repeats of the last acknowledged serial.

The request does not save user preferences, implement an application confirmation dialog or modify simulation. Authors should remember the previous snapshot, wait for the matching successful acknowledgement, and preview with a time limit and an explicit Keep/Revert UI. Escape and timeout should send the previous snapshot as a new serial; saving must wait for confirmation. In replay, an unshown desktop window can be resized to the monitor's logical rectangle to render the correct fullscreen drawable without taking the user's display or changing its video mode.

## Slider input

Submit a button command with `id`, `slider=true`, and `value=0..1`, and use a nonempty frame `layout_id`. The button rectangle is the interaction area; the author draws the track/thumb (for example, a `progress` and a `rect`). Acquired left-mouse or primary-touch drags emit `input.ui_event={id=...,kind=5,value=...}`. Changes are coalesced and clamped; releasing does not activate the button. Changes do not synthesize `menu_item`. Layout change or focus loss cancels capture. A focused slider sends raw left/right controls for author keyboard increments. Existing button `kind=1..4` behavior is unchanged. The SDL implementation is not an Android touch-compatibility claim.

Example: submit `{kind='button',id=5,x=720,y=220,w=300,h=32,color='#00000000',focus=true,slider=true,value=volume}` in layout `audio`; on `kind=5,id=5` set `volume=input.ui_event.value`. Older engines need an explicit `-` / `+` fallback when no desktop capability is reported.
