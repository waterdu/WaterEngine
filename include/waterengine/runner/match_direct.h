#ifndef WATERENGINE_RUNNER_MATCH_DIRECT_H
#define WATERENGINE_RUNNER_MATCH_DIRECT_H
#include "waterengine/runner/match_module.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Optional v1 direct-match extension. Does not change any existing match types.
   This profile is a single two-seat match on IPv4 loopback. No discovery,
   public bind, matchmaker, account, permanent secret or automatic reconnect.
   The explicit room code is only a loopback session correlator, not encryption
   or authentication for a public service. Callers must opt into this profile. */
enum { WE_DIRECT_HOST = 1, WE_DIRECT_JOIN = 2 };
enum {
    WE_DIRECT_WAITING = 1, WE_DIRECT_PLAYING = 2, WE_DIRECT_FINISHED = 3,
    WE_DIRECT_PEER_LEFT = 4, WE_DIRECT_FAILED = 5
};
enum {
    WE_DIRECT_NO_ERROR = 0, WE_DIRECT_OPEN_FAILED = 1,
    WE_DIRECT_SELECTION_MISMATCH = 2, WE_DIRECT_TIMEOUT = 3,
    WE_DIRECT_PROTOCOL_ERROR = 4, WE_DIRECT_REMOTE_CLOSED = 5, WE_DIRECT_RELAY_UNAVAILABLE = 6
};

typedef struct we_match_direct_options_v1 {
    uint32_t struct_size;
    uint32_t role;
    uint32_t port; /* 1024..65535, bound/connected exclusively via 127.0.0.1 */
    uint32_t room_code; /* 1..999999999; both peers use the same selection */
    uint32_t test_delay_ms; /* 0 normally; developer replay only, per direction (0..250) */
    uint32_t reserved;
} we_match_direct_options_v1;

/* Only confirmed state is projected by base read/step. step's first argument
   is the local device sample regardless of local_seat, second must be NULL.
   All telemetry is local; no telemetry changes combat. Once the phase is
   FINISHED, only the confirmed base phase is authoritative. A close/failure
   is not a win or draw. Use base destroy to leave; v1 has no hot restart. */
typedef struct we_match_direct_status_v1 {
    uint32_t struct_size;
    uint32_t phase;
    uint32_t local_seat; /* 1 for host, 2 for join */
    uint32_t confirmed_tick; /* S[t], not a predicted frontier */
    uint32_t error;
    uint32_t rtt_us; /* latest application-level round trip, 0 if unavailable */
    uint32_t corrections, longest_correction, window_limited_pulses;
    uint32_t last_input_tick; /* local non-idle sample that was most recently confirmed */
    uint32_t last_input_confirm_us; /* input->confirmation, NOT display time; zero if absent */
    uint32_t reserved;
} we_match_direct_status_v1;

/* Optional symbols we_create_match_direct_v1 and we_read_match_direct_v1.
   Both are required to enable this mode. The base module owns the resulting
   session and destroys it with base destroy. All pointers are borrowed. */
typedef int32_t (*we_match_create_direct_v1)(
    const we_match_setup_v1*, const we_match_launch_v1*, const we_match_direct_options_v1*,
    const char*, uint32_t, void**, char*, uint32_t);
typedef int32_t (*we_match_read_direct_v1)(void*, we_match_direct_status_v1*);

/* Optional we_read_match_direct_startup_v1. A local, speculative, pre-contact
   skeleton sample only. It never contains position, contacts, audio, effects,
   health, input acknowledgement, movement or result. Return nonzero when
   absent. An older provider may omit the symbol. */
typedef struct we_match_direct_startup_v1 {
    uint32_t struct_size, local_seat, round, input_tick;
    uint32_t pose, skill_slot, sample_tick, elapsed_us;
} we_match_direct_startup_v1;
typedef int32_t (*we_match_read_direct_startup_v1)(void*, we_match_direct_startup_v1*);

/* Opt-in authenticated peer relay. Application/provider supplies a private
   platform adapter and consented numeric identity; Engine has no SDK or service.
   No loopback fallback, port opening or automated public discovery in this ABI. */
typedef struct we_match_peer_relay_options_v1 {
    uint32_t struct_size, role, virtual_port, reserved;
    uint64_t expected_peer, build_tag;
} we_match_peer_relay_options_v1;
typedef int32_t (*we_match_create_peer_relay_v1)(
    const we_match_setup_v1*, const we_match_launch_v1*, const we_match_peer_relay_options_v1*,
    const char*, uint32_t, void**, char*, uint32_t);

#ifdef __cplusplus
}
#endif
#endif
