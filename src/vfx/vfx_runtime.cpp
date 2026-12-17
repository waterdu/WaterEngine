#include "waterengine/vfx/vfx_runtime.hpp"

#include <algorithm>
#include <cmath>

namespace waterengine::vfx {
namespace {

bool is_finite(float v) noexcept {
    return std::isfinite(v);
}

bool is_finite(const Vec3& v) noexcept {
    return is_finite(v.x) && is_finite(v.y) && is_finite(v.z);
}

bool is_finite(const Color4& c) noexcept {
    return is_finite(c.r) && is_finite(c.g) && is_finite(c.b) && is_finite(c.a);
}

float lerp_f(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

Vec3 lerp_v3(const Vec3& a, const Vec3& b, float t) noexcept {
    return {lerp_f(a.x, b.x, t), lerp_f(a.y, b.y, t), lerp_f(a.z, b.z, t)};
}

Color4 lerp_c4(const Color4& a, const Color4& b, float t) noexcept {
    return {
        lerp_f(a.r, b.r, t),
        lerp_f(a.g, b.g, t),
        lerp_f(a.b, b.b, t),
        lerp_f(a.a, b.a, t),
    };
}

} // namespace

VfxRuntime::VfxRuntime(VfxRuntimeConfig cfg) noexcept {
    cfg_.max_active_cues = std::clamp<size_t>(cfg.max_active_cues, 1, kMaxActiveCues);
    cfg_.max_transients = std::clamp<size_t>(cfg.max_transients, 1, kMaxTransients);
    cfg_.dedup_window_ticks = std::max<uint32_t>(1u, cfg.dedup_window_ticks);
}

bool VfxRuntime::is_valid_clip(const VfxClipDef& clip) noexcept {
    if (clip.clip_id == 0) return false;
    if (clip.sheet.cols == 0 || clip.sheet.rows == 0 || clip.sheet.frame_count == 0) return false;
    const uint32_t max_frames = uint32_t(clip.sheet.cols) * uint32_t(clip.sheet.rows);
    if (clip.sheet.frame_count > max_frames) return false;
    if (!is_finite(clip.color_start) || !is_finite(clip.color_end)) return false;
    if (!is_finite(clip.emissive_start) || !is_finite(clip.emissive_end)) return false;
    if (!is_finite(clip.scale_start) || !is_finite(clip.scale_end)) return false;
    if (!is_finite(clip.spin_rad_per_tick) || !is_finite(clip.arc_sweep_rad)) return false;
    if (!is_finite(clip.screen_shake_meters) || clip.screen_shake_meters < 0.0f) return false;
    return true;
}

bool VfxRuntime::is_valid_params(const VfxCueParams& params) noexcept {
    if (!is_finite(params.transform.position)) return false;
    if (!is_finite(params.transform.direction)) return false;
    if (!is_finite(params.transform.euler_rad)) return false;
    if (!is_finite(params.transform.scale)) return false;
    if (!is_finite(params.transform.length) || params.transform.length < 0.0f) return false;
    if (!is_finite(params.tint) || !is_finite(params.emissive_scale)) return false;
    if (!is_finite(params.facing_sign)) return false;
    return true;
}

float VfxRuntime::apply_ease(EaseKind ease, float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    switch (ease) {
        case EaseKind::Linear:
            return t;
        case EaseKind::EaseOut: {
            const float inv = 1.0f - t;
            return 1.0f - inv * inv;
        }
        case EaseKind::EaseIn:
            return t * t;
        case EaseKind::Pulse:
            // Rises smoothly 0->1->0 across [0, 1].
            return 4.0f * t * (1.0f - t);
    }
    return t;
}

int VfxRuntime::find_clip_index(uint32_t clip_id) const noexcept {
    if (clip_id == 0) return -1;
    for (size_t i = 0; i < clip_count_; ++i) {
        if (clips_[i].clip_id == clip_id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool VfxRuntime::register_clip(const VfxClipDef& clip) noexcept {
    if (!is_valid_clip(clip)) {
        ++rejected_inputs_;
        return false;
    }
    const int existing = find_clip_index(clip.clip_id);
    if (existing >= 0) {
        clips_[static_cast<size_t>(existing)] = clip;
        return true;
    }
    if (clip_count_ >= kMaxClips) {
        ++rejected_inputs_;
        return false;
    }
    clips_[clip_count_++] = clip;
    return true;
}

const VfxClipDef* VfxRuntime::find_clip(uint32_t clip_id) const noexcept {
    const int idx = find_clip_index(clip_id);
    return idx >= 0 ? &clips_[static_cast<size_t>(idx)] : nullptr;
}

bool VfxRuntime::is_confirmed_dedup(const VfxCueKey& key) const noexcept {
    for (const auto& entry : confirmed_) {
        if (entry.occupied && entry.key == key) {
            return true;
        }
    }
    return false;
}

void VfxRuntime::record_confirmed(const VfxCueKey& key) noexcept {
    if (is_confirmed_dedup(key)) return;
    // Prefer an empty slot first; otherwise overwrite oldest ring cursor.
    for (auto& entry : confirmed_) {
        if (!entry.occupied) {
            entry.occupied = true;
            entry.key = key;
            ++confirmed_count_;
            return;
        }
    }
    confirmed_[confirmed_cursor_].occupied = true;
    confirmed_[confirmed_cursor_].key = key;
    confirmed_cursor_ = (confirmed_cursor_ + 1) % kMaxConfirmedDedup;
}

void VfxRuntime::prune_confirmed(uint32_t min_keep_tick) noexcept {
    for (auto& entry : confirmed_) {
        if (entry.occupied && entry.key.tick < min_keep_tick) {
            entry.occupied = false;
            if (confirmed_count_ > 0) --confirmed_count_;
        }
    }
}

bool VfxRuntime::submit_cue(const VfxCueKey& key, const VfxCueParams& params) noexcept {
    const int clip_idx = find_clip_index(key.clip_id);
    if (clip_idx < 0 || !is_valid_params(params)) {
        ++rejected_inputs_;
        return false;
    }
    const auto& clip = clips_[static_cast<size_t>(clip_idx)];
    const uint32_t duration = params.duration_override > 0 ? params.duration_override : clip.duration_ticks;
    if (duration == 0) {
        ++rejected_inputs_;
        return false;
    }

    // Deduplicate against confirmed history.
    if (has_confirmed_tick_ && key.tick <= confirmed_tick_) {
        if (is_confirmed_dedup(key)) {
            ++deduped_cues_;
            return false;
        }
        // Also prevent resurrecting expired confirmed cues older than the dedup window.
        if (confirmed_tick_ > cfg_.dedup_window_ticks &&
            key.tick < confirmed_tick_ - cfg_.dedup_window_ticks) {
            ++deduped_cues_;
            return false;
        }
    }

    // Deduplicate against currently active instances with identical key.
    for (size_t i = 0; i < cfg_.max_active_cues; ++i) {
        if (cues_[i].occupied && cues_[i].key == key) {
            ++deduped_cues_;
            return false;
        }
    }

    // Find a free slot in the bounded active pool.
    size_t target_slot = cfg_.max_active_cues;
    for (size_t i = 0; i < cfg_.max_active_cues; ++i) {
        if (!cues_[i].occupied) {
            target_slot = i;
            break;
        }
    }

    // Deterministic eviction if full: lowest priority, then oldest spawn tick, then lowest slot index.
    if (target_slot == cfg_.max_active_cues) {
        size_t victim = 0;
        for (size_t i = 1; i < cfg_.max_active_cues; ++i) {
            const auto& cand = cues_[i];
            const auto& best = cues_[victim];
            if (cand.priority < best.priority ||
                (cand.priority == best.priority && cand.key.tick < best.key.tick)) {
                victim = i;
            }
        }
        // If incoming cue has strictly lower priority than all active cues, still allow deterministic
        // policy: reject only if victim has higher priority and same or newer tick.
        if (cues_[victim].priority > clip.priority) {
            ++evicted_cues_;
            return false;
        }
        target_slot = victim;
        ++evicted_cues_;
        if (active_cue_count_ > 0) --active_cue_count_;
    }

    cues_[target_slot] = ActiveCue{
        true,
        key,
        params,
        duration,
        clip.priority,
        static_cast<uint32_t>(clip_idx),
    };
    ++active_cue_count_;
    ++submitted_cues_;

    if (has_confirmed_tick_ && key.tick <= confirmed_tick_) {
        record_confirmed(key);
    }
    return true;
}

void VfxRuntime::clear_transients() noexcept {
    transient_count_ = 0;
}

bool VfxRuntime::submit_transient(uint32_t clip_id,
                                  const VfxCueParams& params,
                                  float normalized_age,
                                  float age_ticks) noexcept {
    const int clip_idx = find_clip_index(clip_id);
    if (clip_idx < 0 || !is_valid_params(params) || !is_finite(normalized_age) || !is_finite(age_ticks)) {
        ++rejected_inputs_;
        return false;
    }
    if (transient_count_ >= cfg_.max_transients) {
        ++evicted_cues_;
        return false;
    }
    transients_[transient_count_++] = TransientItem{
        static_cast<uint32_t>(clip_idx),
        params,
        std::clamp(normalized_age, 0.0f, 1.0f),
        std::max(0.0f, age_ticks),
    };
    return true;
}

size_t VfxRuntime::on_rollback(uint32_t rollback_to_tick) noexcept {
    // Confirmed cues cannot be rolled back.
    uint32_t effective_floor = rollback_to_tick;
    if (has_confirmed_tick_ && effective_floor <= confirmed_tick_) {
        effective_floor = confirmed_tick_ + 1u;
    }

    size_t revoked = 0;
    for (size_t i = 0; i < cfg_.max_active_cues; ++i) {
        if (cues_[i].occupied && cues_[i].key.tick >= effective_floor) {
            cues_[i].occupied = false;
            if (active_cue_count_ > 0) --active_cue_count_;
            ++revoked;
            ++revoked_cues_;
        }
    }
    clear_transients();
    return revoked;
}

void VfxRuntime::on_confirmed_tick(uint32_t confirmed_tick) noexcept {
    if (has_confirmed_tick_ && confirmed_tick < confirmed_tick_) {
        return; // Confirmed cursor is monotonic.
    }
    has_confirmed_tick_ = true;
    confirmed_tick_ = confirmed_tick;

    for (size_t i = 0; i < cfg_.max_active_cues; ++i) {
        if (cues_[i].occupied && cues_[i].key.tick <= confirmed_tick_) {
            record_confirmed(cues_[i].key);
        }
    }

    if (confirmed_tick_ > cfg_.dedup_window_ticks) {
        prune_confirmed(confirmed_tick_ - cfg_.dedup_window_ticks);
    }
}

VfxDrawItem VfxRuntime::build_draw_item(const VfxClipDef& clip,
                                        const VfxCueParams& params,
                                        float t,
                                        float age_ticks) const noexcept {
    const float clamped_t = std::clamp(t, 0.0f, 1.0f);
    const float st = apply_ease(clip.scale_ease, clamped_t);
    const float at = apply_ease(clip.alpha_ease, clamped_t);

    const Vec3 base_scale = lerp_v3(clip.scale_start, clip.scale_end, st);
    const Color4 base_color = lerp_c4(clip.color_start, clip.color_end, at);
    const Vec3 base_emissive = lerp_v3(clip.emissive_start, clip.emissive_end, at);

    // Sprite sheet frame selection.
    const uint16_t cols = clip.sheet.cols;
    const uint16_t rows = clip.sheet.rows;
    const uint16_t fcount = clip.sheet.frame_count;
    uint32_t frame_idx = 0;
    if (fcount > 1) {
        const uint32_t raw_idx = static_cast<uint32_t>(std::floor(clamped_t * static_cast<float>(fcount)));
        frame_idx = clip.sheet.loop ? (raw_idx % fcount) : std::min<uint32_t>(raw_idx, fcount - 1u);
    }
    const uint32_t col = frame_idx % cols;
    const uint32_t row = frame_idx / cols;

    VfxDrawItem item{};
    item.clip_id = clip.clip_id;
    item.primitive = clip.primitive;
    item.shape = clip.shape;
    item.blend = clip.blend;
    item.falloff = clip.falloff;
    item.texture_slot = clip.texture_slot;
    item.position = params.transform.position;
    item.direction = params.transform.direction;

    const float sign = (params.facing_sign < 0.0f) ? -1.0f : 1.0f;
    item.euler_rad = {
        params.transform.euler_rad.x,
        params.transform.euler_rad.y + clip.spin_rad_per_tick * age_ticks +
            sign * clip.arc_sweep_rad * (clamped_t - 0.5f),
        params.transform.euler_rad.z,
    };
    item.scale = {
        base_scale.x * params.transform.scale.x,
        base_scale.y * params.transform.scale.y,
        base_scale.z * params.transform.scale.z,
    };
    item.length = params.transform.length;
    item.color = {
        std::max(0.0f, base_color.r * params.tint.r),
        std::max(0.0f, base_color.g * params.tint.g),
        std::max(0.0f, base_color.b * params.tint.b),
        std::clamp(base_color.a * params.tint.a, 0.0f, 1.0f),
    };
    item.emissive = {
        std::max(0.0f, base_emissive.x * params.emissive_scale.x),
        std::max(0.0f, base_emissive.y * params.emissive_scale.y),
        std::max(0.0f, base_emissive.z * params.emissive_scale.z),
    };
    item.uv_scale_x = 1.0f / static_cast<float>(cols);
    item.uv_scale_y = 1.0f / static_cast<float>(rows);
    item.uv_offset_x = static_cast<float>(col) * item.uv_scale_x;
    item.uv_offset_y = static_cast<float>(row) * item.uv_scale_y;
    item.normalized_age = clamped_t;
    return item;
}

VfxEvalStats VfxRuntime::evaluate(uint32_t current_tick, std::span<VfxDrawItem> out_items) noexcept {
    VfxEvalStats stats{};
    float max_shake = 0.0f;

    auto push_item = [&](const VfxDrawItem& item) {
        if (stats.draw_count < out_items.size()) {
            out_items[stats.draw_count++] = item;
        } else {
            ++stats.truncated_count;
        }
    };

    // 1. Evaluate tick-driven cue instances, retiring expired ones.
    for (size_t i = 0; i < cfg_.max_active_cues; ++i) {
        auto& inst = cues_[i];
        if (!inst.occupied) continue;
        if (current_tick < inst.key.tick) {
            continue;
        }
        const uint32_t age = current_tick - inst.key.tick;
        if (age >= inst.duration_ticks) {
            inst.occupied = false;
            if (active_cue_count_ > 0) --active_cue_count_;
            continue;
        }
        const auto& clip = clips_[inst.clip_index];
        const float t = static_cast<float>(age) / static_cast<float>(inst.duration_ticks);
        push_item(build_draw_item(clip, inst.params, t, static_cast<float>(age)));

        if (clip.screen_shake_meters > 0.0f && clip.shake_ticks > 0 && age < clip.shake_ticks) {
            const float fade = static_cast<float>(clip.shake_ticks - age) / static_cast<float>(clip.shake_ticks);
            max_shake = std::max(max_shake, clip.screen_shake_meters * fade);
        }
    }

    // 2. Evaluate state-driven transient instances.
    for (size_t i = 0; i < transient_count_; ++i) {
        const auto& tr = transients_[i];
        const auto& clip = clips_[tr.clip_index];
        push_item(build_draw_item(clip, tr.params, tr.normalized_age, tr.age_ticks));
    }

    stats.camera_shake_meters = (current_tick & 1u) ? -max_shake : max_shake;
    return stats;
}

void VfxRuntime::reset() noexcept {
    for (auto& c : cues_) c.occupied = false;
    active_cue_count_ = 0;
    transient_count_ = 0;
    for (auto& e : confirmed_) e.occupied = false;
    confirmed_cursor_ = 0;
    confirmed_count_ = 0;
    has_confirmed_tick_ = false;
    confirmed_tick_ = 0;
    submitted_cues_ = 0;
    deduped_cues_ = 0;
    evicted_cues_ = 0;
    revoked_cues_ = 0;
    rejected_inputs_ = 0;
}

void VfxRuntime::reset_all() noexcept {
    reset();
    clip_count_ = 0;
}

VfxTelemetry VfxRuntime::telemetry() const noexcept {
    return VfxTelemetry{
        submitted_cues_,
        deduped_cues_,
        evicted_cues_,
        revoked_cues_,
        rejected_inputs_,
        active_cue_count_,
        transient_count_,
        confirmed_count_,
    };
}

} // namespace waterengine::vfx
