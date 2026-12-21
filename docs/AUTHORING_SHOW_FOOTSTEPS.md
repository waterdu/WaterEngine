# Windows authored footsteps (footstep-fx-v1)

This is an opt-in effects track for an explicit WaterEngine show tick, not a movement controller, sound generator, or contact-based combat event. It does not change ordinary game movement or the standard arena preview. The 60 Hz show timeline and the footstep rows must use the same timeline origin as the staged character's movement.

## Level JSON

Add the following alongside the level's show_timeline. If disabled, the events can be omitted; with an active track a timeline and at least one event are required. A partial file is not treated as a completed stage.

    "show_footsteps": {
      "enabled": true,
      "dust": true,
      "trample": true,
      "stamps": true,
      "dust_rgb": 14349463,
      "stamp_rgb": 5849138,
      "quality_percent": 100,
      "wind_follow_percent": 90,
      "events": [
        {"id":1, "tick":58, "position_cm":[-111,-10,50], "yaw_deg":12,
         "shape":"hoof", "strength_percent":96},
        {"id":2, "tick":72, "position_cm":[-132,-10,74], "yaw_deg":12,
         "shape":"hoof", "strength_percent":85, "dust":false}
      ]
    }

Rows are strictly ordered by (tick,id) and limited to 4,096. ID 1–65,535; tick within the show; signed integer XYZ in centimeters (each ±100,000). Shape shoe (default) or hoof. Optional per-event pitch_deg / roll_deg ±45 orient the mark on an authored slope; yaw_deg ±360. Strength 1–100. Each event can selectively disable dust, trample, or stamp; an event cannot disable every channel. Colors are RGB integers; quality_percent 10–100 sets the dust work cap (does not change sparse contacts or alter the stage pose), and wind_follow_percent 0–200 scales the inherited W4 wind motion.

Enable footstep_grass on a scene model or standalone world-pack model to opt that plant geometry into the newest three compressed footprints with rebound. Marked material instances still use their normal wind settings. The grass roots are pinned to the authored ground height. Do not mark characters, walls, or a whole multimesh level as grass. These material edits are opt-in; disabled tracks keep the ordinary image.

## Create a contact track

Use the original fixture's make-step-fixture.cpp as a tiny author tool or call the pure footstep_track.hpp helper from your importer. Supply same-clip phase landmarks in ticks (for example, one at 0 and one at 60 for a two-step 120-tick cycle), select the same speed and phase offset as the staged role, and project the marker through its keyed world root. The helper makes sorted replayable events from authored markers; it does not infer foot IK or terrain elevation. Use a truthfully keyed ground height and pitch/roll wherever the terrain changes slope. Check final observed contact in the game, especially when blending unsynchronized gaits. The same event array subsequently carries authoritative cinematic timing for optional baked or authored audio; this render-only capability does not trigger that audio itself.

The particle batch is bounded to 2,048 camera-facing soft-edged particles across the last 109 ticks (about 1.82 s) with distance perspective and W4 wind, camera depth-testing, no fake filmed plates. The stamp batch keeps up to 24 recent positions for 480 ticks; it uses an ordinary lit depth-tested imprint overlay with procedural edge, roughness and local normal. It is not displacement of underlying terrain, physics, wetting, or a global decorator. Trampling uses up to three newest contacts for 80 ticks. The dust/imprints are direct-view only in this version; reflection and animated-object exposure of the contact effects are not verified. A missing material degrades the specific instanced draw, not the stage simulation.

For reproducible compare use actual Windows render replay, TAA off, dithering off and PCF. Compare on, recent seek to identical tick, each independent channel off, no/disabled track, invalid event order and expiry. Do not infer Android from desktop film timings.

