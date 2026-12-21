#pragma once

#include "waterengine/vfx/vfx_runtime.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace waterengine::vfx {

// A declarative visual clip has no mutable age. Repeated frames, a backward
// seek and a paused render all produce the same sample for a given tick.
struct EffectTrackCue {
    uint32_t id{}, at{};
    std::string effect;
    Vec3 position{};
    bool operator==(const EffectTrackCue& c) const noexcept {
        return id==c.id && at==c.at && effect==c.effect &&
            position.x==c.position.x && position.y==c.position.y && position.z==c.position.z &&
            yaw_deg==c.yaw_deg && gain==c.gain;
    }
    float yaw_deg{}, gain{1.f};
};
struct EffectTrack {
    static constexpr size_t max_cues=16;
    uint32_t tick{};
    bool reduced_flash{};
    std::array<EffectTrackCue,max_cues> cues{};
    size_t count{};
    bool operator==(const EffectTrack&) const = default;
    bool valid() const noexcept {
        if (tick>216000 || count>max_cues) return false;
        for (size_t i=0;i<count;++i) {
            const auto& c=cues[i];
            if (!c.id || c.at>216000 || c.effect.empty() || c.effect.size()>64 ||
                !std::isfinite(c.position.x) || !std::isfinite(c.position.y) || !std::isfinite(c.position.z) ||
                !std::isfinite(c.yaw_deg) || !std::isfinite(c.gain) || c.gain<0 || c.gain>2) return false;
            for(size_t j=0;j<i;++j) if(cues[j].id==c.id) return false;
        }
        return true;
    }
};
constexpr std::optional<uint32_t> effect_age_ticks(uint64_t now,uint64_t start,
                                                  uint32_t life) noexcept {
    if (now<start || now-start>=life) return std::nullopt;
    return static_cast<uint32_t>(now-start);
}
constexpr float fx_gain(float age,float normal_gain,float reduced_gain,
                        bool reduced) noexcept {
    if (age<0 || age>=1) return 0.f;
    // Shorten the shoulder without adding an instantaneous repeat.
    return normal_gain*(reduced?reduced_gain:1.f)*(1.f-age)*(1.f-age);
}
struct LocalEffectLight {
    Vec3 pos;
    Vec3 rgb;
    float radius_m{}, strength{};
};
struct LocalLightSlots {
    static constexpr size_t capacity=4;
    std::array<LocalEffectLight,capacity> lights{};
    size_t count{};
    unsigned dropped{};
    void submit(const LocalEffectLight& light) noexcept {
        if (!(light.radius_m>0.f && light.strength>0.f) ||
            !std::isfinite(light.radius_m) || !std::isfinite(light.strength)) return;
        const auto before=std::find_if(lights.begin(),lights.begin()+count,
            [&](const auto& l){return l.strength < light.strength;});
        const auto n=static_cast<size_t>(before-lights.begin());
        if(count==capacity) {
            ++dropped;
            if(n==capacity)return;
            for(size_t i=capacity-1;i>n;--i) lights[i]=lights[i-1];
        } else {
            for(size_t i=count;i>n;--i) lights[i]=lights[i-1];
            ++count;
        }
        lights[n]=light;
    }
    std::span<const LocalEffectLight> active() const noexcept {
        return {lights.data(),count};
    }
};

} // namespace waterengine::vfx
