# Projectile surface cues (Windows desktop)

This optional effect layer reads two consecutive **confirmed, live** projectile samples; it is not a collision, damage window, change to mesh geometry, or a reason to remove a projectile. It is separate from character hit/block/graze and from projectile expiry. Works for providers supplying matching confirmed-tick and projectile readback. Default: off. Probe Windows Runner for projectile-surface-cues-v1. Windows Touch Preview shares the renderer; Android is not wired.

Add to one existing level in a presentation:

    "projectile_surfaces": {
      "enabled": true,
      "faces": [
        {"axis":"y","normal":1,"min_cm":[-2000,0,-1200],"max_cm":[2000,0,1200],
         "material":"stone","skim_effect":"dust"},
        {"axis":"x","normal":-1,"min_cm":[1500,0,-150],"max_cm":[1500,300,150],
         "material":"steel","cross_effect":"sparks","audio":"dry_ping","gain_percent":35}
      ]
    }

Then extend the applicable character's existing projectile_effects slot:

    "surface_cross": true,
    "surface_skim_cm": 24

Each face is a rectangle measured against actual author-owned visible geometry, with exactly one zero extent in the named normal axis and positive extent in the other two. Bounds are signed integer centimetres ±40000. Normal 1 or -1 describes the inward-facing free side. Define at most 8 faces per level; give each an ASCII material ID and at least one registered cross_effect/skim_effect. Explicit false disables all faces for that level, including sounds. Existing effect definitions are reusable (up to 48 registered definitions; 32 concurrent transients still shared with confirmed combat). Optional audio/gain 0–100 only plays on a crossing, never for a parallel skim. Unknown effects or audio, unknown fields, malformed coordinates, and an attempted skim on a wall are rejected.

Crossing: the actual projectile origin passes from the declared positive side through the bounded rectangle; no treatment for expiry, spawn overlap, moved camera, disappeared samples, missing data, or a jump over an unobserved interval. Skim: an actual sample on/near an upward floor by the configured 0–60cm threshold and measurable tangential motion; zero disables it, and it is logged as skim rather than impact. Incidence controls only visual intensity. Do not use the rendered billboard extents, a broad camera blocker, or a gameplay boundary as a substitute for a measured material surface.

The independent projectile visual layout opt-in visual_row_columns (0..8, default 0) and visual_row_step_y_cm (-100..100, default 0) separates overlapping groups of billboard members: e.g. columns=3, rise=55 makes a 2×3 six-shot formation read as two rows. Validated outputs may lay out up to four visual rows. This does not alter any physical position, projectile data, yaw or sample used by the surface cue.

One cue at most per round/owner/skill/action/member/born-tick/face and up to two submitted per confirmed simulation tick. On overload the game rules and contextual contact cues are unaffected. No extra shader pass, point light, decal, Lua call, ABI requirement, or gameplay inputs. Full settings are per-level / per-projectile, not character hardcoding. See presentation.projectile_surface for synthetic true crossing, reverse/missed plane, parallel skim, expiry, duplicate and forward-gap coverage.

The optional fragment_spray shape renders five small, non-emissive matte fragments. It shares the existing two-per-frame burst quota with spark_spray. Use sprite child layers for dust haze; use spark_spray for visually hard, emissive streaks, not stone powder. Neither style changes collision.

The legacy local provider may prove a frame through its current matching presentation cursor; established Direct Match providers use their distinct, validated confirmed snapshot tick, even when event settlement trails it. No speculative rendering sample enters a surface sweep. Snapshot paths that skip consecutive confirmed ticks never guess a crossing. On a live, older-than-spawn confirmed sample the optional near-floor skim can still use the actual current point and tangential velocity and is logged only as a skim. No measured overlap is implied, and stationary/expired/missing objects do not produce a skim.
