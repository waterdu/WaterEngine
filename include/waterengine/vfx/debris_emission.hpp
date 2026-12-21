#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace waterengine::vfx {
inline constexpr uint32_t max_debris_particles = 8192;
inline constexpr uint32_t max_debris_spread_ticks = 600;
inline constexpr uint32_t max_debris_lifetime_ticks = 3600;

struct DebrisEmission {
    bool enabled = false;
    uint32_t seed = 1, count = 1024, start_tick = 0, spread_ticks = 12, lifetime_ticks = 240;
    int32_t spread_cm = 220, speed_cm_s = 650, size_cm = 4;
    bool operator==(const DebrisEmission&) const = default;
};

struct DebrisDrawSpan {
    uint32_t first = 0, count = 0;
    bool operator==(const DebrisDrawSpan&) const = default;
};

// Pure integer birth schedule. The ground effect and geometry are not part of
// this state. In particular, seeking does not integrate or advance a PRNG.
constexpr bool valid_debris_emission(const DebrisEmission& e) noexcept {
    return e.count >= 1 && e.count <= max_debris_particles && e.lifetime_ticks >= 1 &&
        e.lifetime_ticks <= max_debris_lifetime_ticks && e.spread_ticks <= max_debris_spread_ticks &&
        e.spread_cm >= 1 && e.spread_cm <= 1600 && e.speed_cm_s >= 10 && e.speed_cm_s <= 1800 &&
        e.size_cm >= 1 && e.size_cm <= 30;
}
constexpr uint32_t debris_birth(const DebrisEmission& e, uint32_t id) noexcept {
    return e.spread_ticks * id / e.count;
}
DebrisDrawSpan debris_draw_span(const DebrisEmission& e, uint64_t tick) noexcept;

// Layout is simulation data, not a graph/GPU resource: offsets in meters,
// birth in ticks; velocity in m/s, size in meters; phase/spin and hue.
struct DebrisInitial {
    std::array<float,4> origin_birth{};
    std::array<float,4> velocity_size{};
    std::array<float,4> spin_hue{};
    bool operator==(const DebrisInitial&) const = default;
};
static_assert(sizeof(DebrisInitial) == 12 * sizeof(float));

DebrisInitial debris_initial(const DebrisEmission& e, uint32_t id) noexcept;
size_t write_debris_initial(const DebrisEmission& e, std::span<DebrisInitial> dst) noexcept;
} // namespace waterengine::vfx
