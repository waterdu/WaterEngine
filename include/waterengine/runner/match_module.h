#ifndef WATERENGINE_RUNNER_MATCH_MODULE_H
#define WATERENGINE_RUNNER_MATCH_MODULE_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#define WE_MATCH_EXPORT __declspec(dllexport)
#elif defined(__GNUC__)
#define WE_MATCH_EXPORT __attribute__((visibility("default")))
#else
#define WE_MATCH_EXPORT
#endif

enum { WE_MATCH_ABI_V1 = 1 };
enum { WE_MATCH_FIGHTING = 0, WE_MATCH_P1_WIN = 1, WE_MATCH_P2_WIN = 2, WE_MATCH_DRAW = 3 };

typedef struct we_match_setup_v1 {
    uint32_t seed;
    uint32_t start_hp; /* 0 = authored default */
    const char* arena_json;
    uint32_t arena_json_size;
} we_match_setup_v1;

typedef struct we_match_input_v1 {
    int32_t x, z;
    uint32_t held, pressed, released;
} we_match_input_v1;

typedef struct we_match_frame_v1 {
    uint32_t tick, round, phase, rules_version;
    uint32_t hp[2], max_hp[2], mana[2];
    int32_t x[2], z[2];
    int32_t min_x, max_x, min_z, max_z;
    uint64_t state_digest, event_digest;
} we_match_frame_v1;

/* Win64 C ABI. No ownership crosses modules. Setup and input pointers last for
   the call only; the plugin creates and destroys its own opaque session. The
   caller supplies each output frame. 0 is success, other values are failures.
   P2 == NULL requests the module's local opponent. No callbacks or exceptions. */
typedef struct we_match_module_v1 {
    uint32_t abi_version;
    uint32_t api_size;
    int32_t (*create)(const we_match_setup_v1*, void**);
    void (*destroy)(void*);
    int32_t (*read)(void*, we_match_frame_v1*);
    int32_t (*step)(void*, const we_match_input_v1*, const we_match_input_v1*, we_match_frame_v1*);
    int32_t (*restart)(void*, we_match_frame_v1*);
} we_match_module_v1;

typedef const we_match_module_v1* (*we_query_match_module_v1)(void);

/* Optional export: we_create_match_with_recipe_v1. The host passes a
   canonical content recipe and owns both borrowed buffers. On error the
   module may copy a diagnostic into the caller-owned buffer. */
typedef int32_t (*we_match_create_with_recipe_v1)(
    const we_match_setup_v1*, const char*, uint32_t, void**, char*, uint32_t);

/* Optional configured launch export. ABI v1 query remains unchanged.
   Mode is 1 = versus or 2 = practice. CPU is 1..4. */
typedef struct we_match_launch_v1 {
    uint32_t struct_size;
    uint32_t character_ids[2];
    uint32_t mode;
    uint32_t cpu;
    const char* catalog_json; /* optional, canonical scope checked by the host */
    uint32_t catalog_size;
} we_match_launch_v1;

typedef int32_t (*we_match_create_configured_v1)(
    const we_match_setup_v1*, const we_match_launch_v1*, const char*, uint32_t, void**, char*, uint32_t);

/* Optional export we_read_match_actions_v1: supported input-button bits per seat.
   The values describe capability, not cooldown or current action readiness. */
typedef int32_t (*we_match_read_actions_v1)(void*, uint32_t out_buttons[2]);

/* Optional read-only presentation extension. Existing ABI v1 tables, digests
   and saved states are unchanged. A host may ignore this symbol. */
enum {
    WE_POSE_IDLE, WE_POSE_WALK, WE_POSE_ATTACK, WE_POSE_HIT, WE_POSE_KO,
    WE_POSE_GUARD, WE_POSE_ATTACK_2, WE_POSE_ATTACK_3, WE_POSE_ATTACK_4,
    WE_POSE_CAST, WE_POSE_DODGE, WE_POSE_RISE, WE_POSE_DOWN, WE_POSE_CHARGE,
    WE_POSE_COUNT
};
enum {
    WE_VISUAL_CONTACT_ACTIVE = 1u,
    /* action_tick is phase-local presentation age from the authority, and does
       not advance during actual hit-stop. Older or unsampled providers omit it. */
    WE_VISUAL_ACTION_TICK_AUTHORITATIVE = 2u,
    /* The dodge caught an incoming hit inside its perfect window. Presentation
       only: never changes simulation, rollback snapshots or event digests. */
    WE_VISUAL_PERFECT_DODGE = 4u,
    /* Optional presentation direction; absent providers keep the shared dodge clip. */
    WE_VISUAL_DODGE_RIGHT = 8u,
    WE_VISUAL_MAX_PROJECTILES = 16
};
typedef struct we_visual_projectile_v1 {
    int32_t x, z;
    uint32_t seat;
} we_visual_projectile_v1;
typedef struct we_match_visual_v1 {
    uint32_t struct_size;
    uint32_t pose[2], action_serial[2], action_tick[2], flags[2];
    uint32_t projectile_count;
    we_visual_projectile_v1 projectiles[WE_VISUAL_MAX_PROJECTILES];
} we_match_visual_v1;
typedef int32_t (*we_match_read_visual_v1)(void*, we_match_visual_v1*);

/* Optional we_read_match_clock_v1: same authoritative tick/round as frame v1.
   combat_tick counts gameplay steps; it can hold while tick and network
   rollback continue. freeze_remaining counts further fixed steps on hold.
   Readers never apply this display clock to transport or simulation. */
typedef struct we_match_clock_v1 {
    uint32_t struct_size, tick, round, combat_tick, freeze_remaining, reserved;
} we_match_clock_v1;
typedef int32_t (*we_match_read_clock_v1)(void*, we_match_clock_v1*);

/* Optional export we_read_match_presentation_v2. Does not replace visual v1.
   Stable nonzero event ID (id_hi,id_lo) is unique within a match/round and must
   be identical when an already confirmed event is returned again. No speculative
   events; every event.tick <= confirmed_tick. Hosts may query more than once or
   return to a previously sampled tick. The provider should return a bounded
   recent confirmation window rather than destructively popping events.
   Seat 1/2 or 0 unknown. Slot 0 unknown, otherwise opaque game-author ID
   1..65535. With HAS_POSITION, xyz uses the same 6000 units/metre as the frame. */
enum {
    WE_PRESENT_EVENT_HIT = 1u, WE_PRESENT_EVENT_BLOCK = 2u, WE_PRESENT_EVENT_GRAZE = 3u,
    WE_PRESENT_EVENT_PERFECT_DODGE = 4u, WE_PRESENT_EVENT_DODGE = 5u,
    WE_PRESENT_EVENT_MELEE_CLASH = 6u,
    WE_PRESENT_EVENT_MAX = WE_PRESENT_EVENT_MELEE_CLASH,
    WE_PRESENT_EVENT_HAS_POSITION = 1u,
    WE_PRESENT_EVENT_CLASH_PROXY = 2u, /* accepted attack-to-hurt proxy, not two-hull witness */
    WE_PRESENT_EVENT_EARLY_MELEE_COUNTER = 4u, /* existing single confirmed HIT; optional */
    WE_PRESENT_MAX_EVENTS = 32
};
typedef struct we_present_event_v2 {
    uint64_t id_hi, id_lo;
    uint32_t tick, kind, source, target;
    int32_t x, y, z;
    uint32_t flags, action_slot, reserved;
    /* Only for MELEE_CLASH: reserved packs grade 1..3 [0,7], target
       action slot [8,15], and two three-bit hull-axis octants [16,21].
       Position may be absent; never substitute a guessed actor midpoint. */
} we_present_event_v2;
typedef struct we_match_presentation_v2 {
    uint32_t struct_size, confirmed_tick, event_count, reserved;
    uint32_t action_slot[2]; /* live authoritative action; not a prediction from input */
    we_present_event_v2 events[WE_PRESENT_MAX_EVENTS];
} we_match_presentation_v2;
typedef int32_t (*we_match_read_presentation_v2)(void*, we_match_presentation_v2*);

/* Optional read-only we_read_match_motion_v1. A provider returns the exact
   same tick/round as read()/step(), never motion inferred from pressed keys.
   The two seat records are independent; an unset field does not override other
   presentation data. Y uses 6000 units per metre in world coordinates. Facing
   is signed centidegrees from +Z toward +X, in [-18000,18000].
   motion_serial changes when starting/restarting that locomotion, and
   motion_tick is its authoritative local age. No v1/v2 ABI size is changed. */
enum {
    WE_MOTION_UNKNOWN=0, WE_MOTION_IDLE, WE_MOTION_WALK, WE_MOTION_RUN, WE_MOTION_JUMP_START,
    WE_MOTION_AIR, WE_MOTION_LAND, WE_MOTION_BACK_WALK, WE_MOTION_BACK_RUN, WE_MOTION_FLIGHT, WE_MOTION_COUNT
};
enum {
    WE_MOTION_HAS_HEIGHT=1u, WE_MOTION_HAS_LOCOMOTION=2u, WE_MOTION_GROUNDED=4u,
    WE_MOTION_HAS_FACING=8u
};
typedef struct we_actor_motion_v1 {
    int32_t y, yaw_centidegrees;
    uint32_t locomotion, flags, motion_serial, motion_tick;
} we_actor_motion_v1;
typedef struct we_match_motion_v1 {
    uint32_t struct_size, tick, round, reserved;
    we_actor_motion_v1 actors[2];
} we_match_motion_v1;
typedef int32_t (*we_match_read_motion_v1)(void*, we_match_motion_v1*);


/* Optional read-only we_read_match_melee_v1. Current native melee geometry, not
   a contact report. Same tick and round as frame v1. Empty seat has flags==0.
   Center/radii are grid units (6000/metre); rotation is XYZW Q14. The active
   bit means vulnerable-target sampling may occur at this action age, not that
   it hit. Never use this render-facing snapshot to feed simulation input. */
enum { WE_MELEE_HAS_PRISM=1u, WE_MELEE_ACTIVE=2u };
typedef struct we_actor_melee_v1 {
    uint32_t flags, action_serial, action_tick, action_slot, active_from, active_until;
    int32_t x, y, z, qx, qy, qz, qw, radius_x, radius_z, half_height_y;
    uint32_t sides;
} we_actor_melee_v1;
typedef struct we_match_melee_v1 {
    uint32_t struct_size, tick, round, reserved;
    we_actor_melee_v1 actors[2];
} we_match_melee_v1;
typedef int32_t (*we_match_read_melee_v1)(void*, we_match_melee_v1*);

/* Optional read-only local-perspective combat HUD. Provider samples the
   same current round/tick as frame v1, using only adjudicated contacts.
   Index is the defender seat (zero-based); source is 1/2. No hit = zero
   initialized record. Rate uses basis points, limit percent. Local seat
   reflects input ownership, never following the current camera. */
enum { WE_HUD_COUNTER = 1u, WE_HUD_LIMIT_BREAK = 2u };
typedef struct we_match_combo_v1 {
    uint32_t hit_tick, damage, hits, rate_bp, limit_percent, flags, source;
} we_match_combo_v1;
typedef struct we_match_combat_hud_v1 {
    uint32_t struct_size, tick, round, local_seat;
    we_match_combo_v1 received[2];
} we_match_combat_hud_v1;
typedef int32_t (*we_match_read_combat_hud_v1)(void*, we_match_combat_hud_v1*);


/* Optional read-only we_read_match_projectiles_v1. One record per live
   projectile, current tick/round as frame v1. Coordinates and velocity use
   6000 units/metre (velocity per simulation tick). Identity (match round,
   owner, sequence, member, born_tick) is stable across repeated/rollback
   reads. Explicit expiry is exclusive and is an upper bound: contact or
   cancellation may remove a projectile sooner. Never feed this into physics. */
enum { WE_PROJECTILE_MAX=16 };
typedef struct we_projectile_v1 {
    uint32_t owner, skill_slot, sequence, member, born_tick, expires_tick;
    int32_t x, y, z, vx, vy, vz;
} we_projectile_v1;
typedef struct we_match_projectiles_v1 {
    uint32_t struct_size, tick, round, count;
    we_projectile_v1 live[WE_PROJECTILE_MAX];
} we_match_projectiles_v1;
typedef int32_t (*we_match_read_projectiles_v1)(void*, we_match_projectiles_v1*);

/* Optional we_read_match_projectiles_v2. Same record and semantics as v1,
   with an independent size-tagged packet. A provider which exports v2
   must supply its complete supported frame through that export. */
#define WE_HAS_PROJECTILE_SURFACE_V2 1
enum { WE_PROJECTILE_MAX_V2=64 };
typedef struct we_match_projectiles_v2 {
    uint32_t struct_size, tick, round, count;
    we_projectile_v1 live[WE_PROJECTILE_MAX_V2];
} we_match_projectiles_v2;
typedef int32_t (*we_match_read_projectiles_v2)(void*, we_match_projectiles_v2*);

/* Exported query symbol: we_query_match_v1 */
#ifdef __cplusplus
}
#endif
#endif
