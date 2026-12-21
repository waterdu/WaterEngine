#include "waterengine/animation/local_sampler.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace waterengine::animation {
namespace {

bool finite(Vec3 v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

double dot(Quaternion a, Quaternion b) noexcept {
    return double(a.x) * b.x + double(a.y) * b.y + double(a.z) * b.z + double(a.w) * b.w;
}

bool normalize(Quaternion& q) noexcept {
    const double squared = dot(q, q);
    if (!std::isfinite(squared) || squared < 1e-16) return false;
    const double inv = 1.0 / std::sqrt(squared);
    q = {float(q.x * inv), float(q.y * inv), float(q.z * inv), float(q.w * inv)};
    return true;
}

template<class T, class Prepare>
bool prepare(Track<T>& track, double duration, Prepare prepare_value) {
    if (track.interpolation != Interpolation::Step &&
        track.interpolation != Interpolation::Linear) return false;
    double previous = -1.0;
    for (auto& key : track.keys) {
        if (!(key.seconds >= 0 && key.seconds <= duration && key.seconds > previous) ||
            !prepare_value(key.value)) return false;
        previous = key.seconds;
    }
    return true;
}

Vec3 interpolate(Vec3 a, Vec3 b, double t) noexcept {
    return {float(std::lerp(double(a.x), double(b.x), t)),
            float(std::lerp(double(a.y), double(b.y), t)),
            float(std::lerp(double(a.z), double(b.z), t))};
}

Quaternion interpolate(Quaternion a, Quaternion b, double t) noexcept {
    // Adjacent keys already share a hemisphere. Near zero angle use normalized
    // linear interpolation to avoid dividing by a vanishing sine.
    const double cosine = dot(a, b);
    double left = 1.0 - t, right = t;
    if (cosine < 0.9995) {
        const double angle = std::acos(cosine);
        const double inv_sine = 1.0 / std::sin(angle);
        left = std::sin(left * angle) * inv_sine;
        right = std::sin(right * angle) * inv_sine;
    }
    Quaternion q{float(left * a.x + right * b.x), float(left * a.y + right * b.y),
                 float(left * a.z + right * b.z), float(left * a.w + right * b.w)};
    normalize(q);
    return q;
}

template<class T>
T evaluate(const Track<T>& track, double seconds, T bind) noexcept {
    const auto& keys = track.keys;
    if (keys.empty()) return bind;
    if (seconds <= keys.front().seconds) return keys.front().value;
    if (seconds >= keys.back().seconds) return keys.back().value;
    const auto next = std::upper_bound(keys.begin(), keys.end(), seconds,
        [](double time, const Key<T>& key) { return time < key.seconds; });
    const auto& prev = *(next - 1);
    if (track.interpolation == Interpolation::Step || seconds == prev.seconds)
        return prev.value;
    const double t = (seconds - prev.seconds) / (next->seconds - prev.seconds);
    return interpolate(prev.value, next->value, t);
}

} // namespace

LocalSampler::LocalSampler(LocalClip&& clip) noexcept : clip_(std::move(clip)) {}

std::optional<LocalSampler> LocalSampler::create(LocalClip clip) {
    const double duration = clip.duration_seconds;
    auto& bind = clip.bind_pose;
    if (!std::isfinite(duration) || duration < 0 || !finite(bind.translation) ||
        !finite(bind.scale) || !normalize(bind.rotation) ||
        !prepare(clip.translation, duration, finite) ||
        !prepare(clip.scale, duration, finite)) return std::nullopt;

    Quaternion previous{};
    bool first = true;
    if (!prepare(clip.rotation, duration, [&](Quaternion& q) {
        if (!normalize(q)) return false;
        if (!first && dot(previous, q) < 0) q = {-q.x, -q.y, -q.z, -q.w};
        previous = q;
        first = false;
        return true;
    })) return std::nullopt;
    return LocalSampler(std::move(clip));
}

std::optional<double> clip_time(double seconds, double duration, Playback playback) noexcept {
    if (!std::isfinite(seconds) || !std::isfinite(duration) || duration < 0) return std::nullopt;
    switch (playback) {
    case Playback::Hold:
        seconds = std::clamp(seconds, 0.0, duration);
        break;
    case Playback::Loop:
        if (duration == 0) seconds = 0;
        else if (seconds < 0 || seconds >= duration) {
            seconds = std::fmod(seconds, duration);
            if (seconds < 0) {
                seconds += duration;
                // A tiny negative remainder can round up to the excluded endpoint.
                if (seconds == duration) seconds = std::nextafter(duration, 0.0);
            }
        }
        break;
    default:
        return std::nullopt;
    }
    return seconds;
}

std::optional<LocalPose> LocalSampler::sample(double seconds, Playback playback) const noexcept {
    const auto t = clip_time(seconds, clip_.duration_seconds, playback);
    if (!t) return std::nullopt;
    seconds = *t;
    const auto& bind = clip_.bind_pose;
    return LocalPose{evaluate(clip_.translation, seconds, bind.translation),
                     evaluate(clip_.rotation, seconds, bind.rotation),
                     evaluate(clip_.scale, seconds, bind.scale)};
}

} // namespace waterengine::animation
