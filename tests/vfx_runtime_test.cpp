#include "waterengine/vfx/vfx_runtime.hpp"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>

namespace {

std::atomic<uint64_t> g_alloc_count{0};
std::atomic<bool> g_track_allocs{false};

} // namespace

void* operator new(std::size_t sz) {
    if (g_track_allocs.load(std::memory_order_relaxed)) {
        g_alloc_count.fetch_add(1, std::memory_order_relaxed);
    }
    if (void* p = std::malloc(sz == 0 ? 1 : sz)) return p;
    throw std::bad_alloc{};
}

void operator delete(void* p) noexcept {
    std::free(p);
}

void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}

namespace {

using namespace waterengine::vfx;

bool near_f(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

bool check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << '\n';
        return false;
    }
    return true;
}

VfxClipDef make_hit_clip() {
    VfxClipDef c{};
    c.clip_id = 101;
    c.primitive = PrimitiveKind::Billboard;
    c.shape = MeshShape::Quad;
    c.blend = BlendMode::Additive;
    c.falloff = FalloffMode::Radial;
    c.duration_ticks = 8;
    c.sheet = {2, 2, 4, false};
    c.color_start = {1.0f, 0.9f, 0.4f, 1.0f};
    c.color_end = {1.0f, 0.3f, 0.1f, 0.0f};
    c.emissive_start = {3.0f, 2.0f, 0.5f};
    c.emissive_end = {0.0f, 0.0f, 0.0f};
    c.scale_start = {0.5f, 0.5f, 0.5f};
    c.scale_end = {1.5f, 1.5f, 1.5f};
    c.screen_shake_meters = 0.04f;
    c.shake_ticks = 4;
    c.scale_ease = EaseKind::EaseOut;
    c.alpha_ease = EaseKind::Linear;
    c.priority = 2;
    return c;
}

VfxClipDef make_slash_clip() {
    VfxClipDef c{};
    c.clip_id = 102;
    c.primitive = PrimitiveKind::Mesh;
    c.shape = MeshShape::Crescent;
    c.blend = BlendMode::Alpha;
    c.falloff = FalloffMode::RingBand;
    c.duration_ticks = 10;
    c.arc_sweep_rad = 1.6f;
    c.color_start = {0.9f, 0.8f, 0.4f, 0.9f};
    c.color_end = {0.9f, 0.8f, 0.4f, 0.0f};
    c.priority = 1;
    return c;
}

VfxClipDef make_trail_clip() {
    VfxClipDef c{};
    c.clip_id = 103;
    c.primitive = PrimitiveKind::Trail;
    c.blend = BlendMode::Additive;
    c.falloff = FalloffMode::Ribbon;
    c.duration_ticks = 1;
    c.color_start = {0.4f, 0.9f, 1.0f, 0.8f};
    c.color_end = {0.4f, 0.9f, 1.0f, 0.8f};
    c.priority = 0;
    return c;
}

VfxClipDef make_beam_clip() {
    VfxClipDef c{};
    c.clip_id = 104;
    c.primitive = PrimitiveKind::Beam;
    c.blend = BlendMode::Additive;
    c.falloff = FalloffMode::Ribbon;
    c.duration_ticks = 6;
    c.scale_start = {1.0f, 0.12f, 0.12f};
    c.scale_end = {1.0f, 0.04f, 0.04f};
    c.priority = 3;
    return c;
}

bool test_validation_and_negatives() {
    VfxRuntime rt;

    VfxClipDef bad_id = make_hit_clip();
    bad_id.clip_id = 0;
    if (!check(!rt.register_clip(bad_id), "reject clip_id == 0")) return false;

    VfxClipDef bad_sheet = make_hit_clip();
    bad_sheet.sheet = {2, 2, 5, false};
    if (!check(!rt.register_clip(bad_sheet), "reject frame_count > cols*rows")) return false;

    VfxClipDef bad_nan = make_hit_clip();
    bad_nan.scale_start.x = std::numeric_limits<float>::quiet_NaN();
    if (!check(!rt.register_clip(bad_nan), "reject NaN clip scale")) return false;

    VfxClipDef bad_shake = make_hit_clip();
    bad_shake.screen_shake_meters = -0.1f;
    if (!check(!rt.register_clip(bad_shake), "reject negative shake")) return false;

    if (!check(rt.register_clip(make_hit_clip()), "register valid hit clip")) return false;

    // Unregistered clip id
    if (!check(!rt.submit_cue({10, 1, 999, 0}), "reject unregistered clip")) return false;

    // NaN position
    VfxCueParams bad_params{};
    bad_params.transform.position.x = std::numeric_limits<float>::infinity();
    if (!check(!rt.submit_cue({10, 1, 101, 0}, bad_params), "reject inf position")) return false;

    // Negative length
    VfxCueParams bad_len{};
    bad_len.transform.length = -1.0f;
    if (!check(!rt.submit_cue({10, 1, 101, 1}, bad_len), "reject negative length")) return false;

    // Zero duration clip cannot be submitted as cue without override
    VfxClipDef zero_dur = make_trail_clip();
    zero_dur.clip_id = 105;
    zero_dur.duration_ticks = 0;
    if (!check(rt.register_clip(zero_dur), "register transient-only clip with duration=0")) return false;
    if (!check(!rt.submit_cue({10, 1, 105, 0}), "reject zero duration cue")) return false;
    if (!check(rt.submit_transient(105, {}), "accept transient for duration=0 clip")) return false;

    const auto tel = rt.telemetry();
    if (!check(tel.rejected_inputs >= 8, "telemetry counts rejected inputs")) return false;
    return true;
}

bool test_sprite_sheet_and_easing() {
    VfxRuntime rt;
    if (!check(rt.register_clip(make_hit_clip()), "register hit clip")) return false;

    VfxCueParams params{};
    params.transform.position = {1.0f, 2.0f, 3.0f};
    if (!check(rt.submit_cue({10, 1, 101, 0}, params), "submit hit cue at tick 10")) return false;

    std::array<VfxDrawItem, 8> out{};
    // Age 0 (tick 10): frame 0 -> (0, 0), shake = +0.04 (even tick)
    auto s0 = rt.evaluate(10, out);
    if (!check(s0.draw_count == 1, "age 0 draw_count == 1")) return false;
    if (!check(near_f(out[0].uv_scale_x, 0.5f) && near_f(out[0].uv_scale_y, 0.5f), "2x2 uv scale")) return false;
    if (!check(near_f(out[0].uv_offset_x, 0.0f) && near_f(out[0].uv_offset_y, 0.0f), "frame 0 uv offset")) return false;
    if (!check(near_f(s0.camera_shake_meters, 0.04f), "even tick positive shake")) return false;

    // Age 2 (tick 12): t=0.25 -> frame 1 -> col=1, row=0 -> (0.5, 0.0), EaseOut(0.25)=0.4375
    auto s2 = rt.evaluate(12, out);
    if (!check(s2.draw_count == 1, "age 2 draw_count == 1")) return false;
    if (!check(near_f(out[0].uv_offset_x, 0.5f) && near_f(out[0].uv_offset_y, 0.0f), "frame 1 uv offset")) return false;
    if (!check(near_f(out[0].scale.x, 0.5f + 1.0f * 0.4375f), "EaseOut scale at t=0.25")) return false;

    // Age 3 (tick 13): odd tick -> negative shake
    auto s3 = rt.evaluate(13, out);
    if (!check(s3.camera_shake_meters < 0.0f && near_f(s3.camera_shake_meters, -0.01f), "odd tick negative shake")) return false;

    // Age 6 (tick 16): t=0.75 -> frame 3 -> col=1, row=1 -> (0.5, 0.5), shake expired
    auto s6 = rt.evaluate(16, out);
    if (!check(near_f(out[0].uv_offset_x, 0.5f) && near_f(out[0].uv_offset_y, 0.5f), "frame 3 uv offset")) return false;
    if (!check(near_f(s6.camera_shake_meters, 0.0f), "shake expired after shake_ticks")) return false;

    // Age 8 (tick 18): expired and retired
    auto s8 = rt.evaluate(18, out);
    if (!check(s8.draw_count == 0, "cue expired at tick 18")) return false;
    if (!check(rt.telemetry().active_cues == 0, "retired cue freed slot")) return false;
    return true;
}

bool test_bounded_pool_and_eviction() {
    VfxRuntime rt({.max_active_cues = 3, .max_transients = 2, .dedup_window_ticks = 60});
    if (!check(rt.register_clip(make_slash_clip()), "reg slash prio=1")) return false;
    if (!check(rt.register_clip(make_hit_clip()), "reg hit prio=2")) return false;
    if (!check(rt.register_clip(make_beam_clip()), "reg beam prio=3")) return false;

    // Fill pool with 3 cues: prio 1 @t=1, prio 2 @t=2, prio 1 @t=3
    if (!check(rt.submit_cue({1, 1, 102, 0}), "slot 0")) return false;
    if (!check(rt.submit_cue({2, 1, 101, 0}), "slot 1")) return false;
    if (!check(rt.submit_cue({3, 1, 102, 1}), "slot 2")) return false;

    // Incoming high-priority beam @t=4 should evict oldest lowest-priority cue (prio 1 @t=1)
    if (!check(rt.submit_cue({4, 1, 104, 0}), "evict oldest low-priority")) return false;
    if (!check(rt.telemetry().evicted_cues == 1, "evicted_cues == 1")) return false;
    if (!check(rt.telemetry().active_cues == 3, "active_cues bounded at 3")) return false;

    // Evaluate into a smaller buffer (size 2) to verify truncation reporting without overrun
    std::array<VfxDrawItem, 2> small_buf{};
    auto stats = rt.evaluate(4, small_buf);
    if (!check(stats.draw_count == 2 && stats.truncated_count == 1, "truncation reported accurately")) return false;
    return true;
}

bool test_rollback_and_confirmed_dedup() {
    VfxRuntime rt;
    rt.register_clip(make_hit_clip());
    rt.register_clip(make_slash_clip());

    // Tick 5: confirmed slash
    if (!check(rt.submit_cue({5, 0, 102, 1}), "submit slash t=5")) return false;
    rt.on_confirmed_tick(6);

    // Tick 8: predicted hit (unconfirmed)
    if (!check(rt.submit_cue({8, 1, 101, 1}), "submit predicted hit t=8")) return false;

    std::array<VfxDrawItem, 16> buf{};
    auto before_rb = rt.evaluate(9, buf);
    if (!check(before_rb.draw_count == 2 && std::fabs(before_rb.camera_shake_meters) > 0.0f,
               "before rollback has slash + hit + shake")) return false;

    // Roll back to tick 4 (below confirmed_tick 6!): must only revoke tick >= 7 (the hit at t=8),
    // keeping confirmed slash at t=5 intact!
    const size_t revoked = rt.on_rollback(4);
    if (!check(revoked == 1, "revoked only unconfirmed cue")) return false;

    auto after_rb = rt.evaluate(9, buf);
    if (!check(after_rb.draw_count == 1 && buf[0].clip_id == 102, "confirmed slash preserved")) return false;
    if (!check(near_f(after_rb.camera_shake_meters, 0.0f), "revoked hit withdrew camera shake")) return false;

    // Re-submitting confirmed slash at t=5 must be deduplicated
    if (!check(!rt.submit_cue({5, 0, 102, 1}), "re-submitting confirmed cue deduped")) return false;
    if (!check(rt.telemetry().deduped_cues == 1, "deduped counter incremented")) return false;

    // Replay equivalence: baseline vs rollback-and-resimulate
    VfxRuntime baseline, rolled;
    baseline.register_clip(make_hit_clip());
    baseline.register_clip(make_slash_clip());
    rolled.register_clip(make_hit_clip());
    rolled.register_clip(make_slash_clip());

    auto run_truth = [](VfxRuntime& r, uint32_t t) {
        if (t == 10) r.submit_cue({10, 0, 102, 1});
        if (t == 14) r.submit_cue({14, 1, 101, 2});
    };

    for (uint32_t t = 0; t <= 20; ++t) {
        run_truth(baseline, t);
    }

    for (uint32_t t = 0; t <= 16; ++t) {
        run_truth(rolled, t);
        if (t == 12) {
            // Misprediction: bogus hit at tick 12
            rolled.submit_cue({12, 0, 101, 9});
        }
    }
    rolled.on_confirmed_tick(10);
    rolled.on_rollback(11);
    for (uint32_t t = 11; t <= 20; ++t) {
        run_truth(rolled, t);
    }

    std::array<VfxDrawItem, 16> out_a{}, out_b{};
    const auto sa = baseline.evaluate(20, out_a);
    const auto sb = rolled.evaluate(20, out_b);
    if (!check(sa.draw_count == sb.draw_count && near_f(sa.camera_shake_meters, sb.camera_shake_meters),
               "replay equivalence stats match")) return false;
    for (size_t i = 0; i < sa.draw_count; ++i) {
        if (!check(out_a[i].clip_id == out_b[i].clip_id &&
                   near_f(out_a[i].color.a, out_b[i].color.a) &&
                   near_f(out_a[i].scale.x, out_b[i].scale.x),
                   "replay equivalence draw items match")) return false;
    }

    rolled.reset();
    if (!check(rolled.telemetry().active_cues == 0 && rolled.clip_count() == 2,
               "reset clears instances and preserves clips")) return false;
    return true;
}

bool test_zero_heap_alloc_hot_path() {
    VfxRuntime rt;
    rt.register_clip(make_hit_clip());
    rt.register_clip(make_slash_clip());
    rt.register_clip(make_trail_clip());
    rt.register_clip(make_beam_clip());

    std::array<VfxDrawItem, 64> out{};

    g_alloc_count.store(0, std::memory_order_seq_cst);
    g_track_allocs.store(true, std::memory_order_seq_cst);

    for (uint32_t tick = 1; tick <= 120; ++tick) {
        rt.clear_transients();
        if (tick % 5 == 0) {
            rt.submit_cue({tick, 0, 101, uint16_t(tick)});
            rt.submit_cue({tick, 1, 102, uint16_t(tick)});
            rt.submit_cue({tick, 0, 104, uint16_t(tick)});
        }
        rt.submit_transient(103, {.transform = {.position = {float(tick) * 0.05f, 1.0f, 0.0f}, .length = 0.6f}}, 0.5f, float(tick));
        if (tick % 17 == 0) {
            rt.on_rollback(tick - 4);
        }
        if (tick > 8) {
            rt.on_confirmed_tick(tick - 8);
        }
        (void)rt.evaluate(tick, out);
    }
    rt.reset();

    g_track_allocs.store(false, std::memory_order_seq_cst);
    const uint64_t allocs = g_alloc_count.load(std::memory_order_seq_cst);
    if (!check(allocs == 0, "hot path performs zero heap allocations")) {
        std::cerr << "Observed heap allocations: " << allocs << '\n';
        return false;
    }
    return true;
}

} // namespace

int main() {
    if (!test_validation_and_negatives()) return 1;
    if (!test_sprite_sheet_and_easing()) return 1;
    if (!test_bounded_pool_and_eviction()) return 1;
    if (!test_rollback_and_confirmed_dedup()) return 1;
    if (!test_zero_heap_alloc_hot_path()) return 1;
    std::cout << "WE_VFX_RUNTIME_TEST PASS (0 heap allocs on hot path)\n";
    return 0;
}
