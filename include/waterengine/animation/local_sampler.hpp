#pragma once

#include <optional>
#include <vector>

namespace waterengine::animation {

// Parent-local, right-handed, +Y up. Apply scale, rotation, translation in order.
struct Vec3 {
    float x{}, y{}, z{};
};

struct Quaternion {
    float x{}, y{}, z{}, w{1};
};

struct LocalPose {
    Vec3 translation{}; // meters
    Quaternion rotation{};
    Vec3 scale{1, 1, 1};
};

enum class Interpolation { Step, Linear };
enum class Playback { Hold, Loop };
[[nodiscard]] std::optional<double> clip_time(double seconds, double duration, Playback playback) noexcept;

template<class T>
struct Key {
    double seconds{};
    T value{};
};

template<class T>
struct Track {
    Interpolation interpolation{Interpolation::Linear};
    std::vector<Key<T>> keys;
};

struct LocalClip {
    double duration_seconds{};
    LocalPose bind_pose;
    Track<Vec3> translation;
    Track<Quaternion> rotation;
    Track<Vec3> scale;
};

class LocalSampler {
public:
    // Takes ownership. Keys must be strictly increasing in [0, duration].
    // Finite rotations with norm >= 1e-8 are normalized once at load time.
    [[nodiscard]] static std::optional<LocalSampler> create(LocalClip clip);

    // Presentation time, not simulation ticks. Hold clamps, Loop wraps into
    // [0, duration). Zero duration always samples t=0. Invalid input returns nullopt.
    [[nodiscard]] std::optional<LocalPose> sample(
        double seconds, Playback playback = Playback::Hold) const noexcept;

private:
    explicit LocalSampler(LocalClip&& clip) noexcept;
    LocalClip clip_;
};

} // namespace waterengine::animation
