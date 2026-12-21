#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace desktop {
// Filament 1.81.2 exposes a ray distance and texel stride, not a separate
// SSR resolution. These three pairings apply before whole-view scaling and
// never exceed the author's existing physical ray limit.
struct SsrRayTier { int distance_cm; float stride_px; };
constexpr SsrRayTier budget_ssr_rays(int configured_cm, int tier) noexcept {
    if (tier>=2) return {std::min(configured_cm,std::max(80,configured_cm*3/10)),4.f};
    if (tier==1) return {std::min(configured_cm,std::max(125,configured_cm*3/5)),3.f};
    return {configured_cm,2.f};
}
// Display policy only. It owns no clock, renderer/view, game or replay state.
// Feed completed GPU durations in ascending renderer-frame-ID order.
class DesktopRenderBudget {
public:
    struct Decision {
        int scale;
        int gpu_us;
        bool down;
        int reflection_tier;
        bool reflection_changed;
    };
    void reset(int low, int high, int budget_us, uint32_t through, bool adaptive_ssr=false) noexcept {
        low_=low; high_=high; scale_=high; budget_us_=budget_us; through_=through;
        failed_raise_ceiling_=101;
        was_raise_=false;
        use_reflection_tiers_=adaptive_ssr;
        reflection_tier_=0;
        failed_reflection_gear_=-1;
        last_reflection_raise_=false;
        restart_window(through);
    }
    void restart_window(uint32_t through) noexcept {
        through_=std::max(through,through);
        cursor_=count_=checks_=down_streak_=0;
        age_=0;
        settled_=0;
    }
    [[nodiscard]] int scale() const noexcept { return scale_; }
    [[nodiscard]] int reflection_tier() const noexcept { return reflection_tier_; }

    [[nodiscard]] std::optional<Decision> observe(uint32_t frame, int64_t gpu_ns) noexcept {
        // Pending, invalid, duplicated and old samples do not progress the
        // controller. After a transition discard queued/warm-up history.
        if (gpu_ns<=0 || frame<=through_) return std::nullopt;
        through_=frame;
        if (settled_<6) { ++settled_; return std::nullopt; }
        const auto us=static_cast<int>(std::min<int64_t>(gpu_ns/1000,1'000'000));
        samples_[cursor_]=us;
        cursor_=(cursor_+1)%samples_.size();
        count_=std::min(count_+1,samples_.size());
        age_=std::min(age_+1,256u);
        checks_=(checks_+1)%8;
        if (checks_!=0 || count_<down_window) return std::nullopt;
        const int busy=percentile(down_window,3,4);
        down_streak_=busy*100>budget_us_*105 ? std::min(down_streak_+1,2u) : 0;
        if (use_reflection_tiers_ && reflection_tier_<2 && down_streak_>=2) {
            if (last_reflection_raise_ && age_<=72)
                failed_reflection_gear_=std::max(failed_reflection_gear_,reflection_tier_);
            ++reflection_tier_;
            last_reflection_raise_=false;
            return Decision{scale_,busy,true,reflection_tier_,true};
        }
        if (scale_>low_ && down_streak_>=2) {
            // Do not retry a recently failed higher gear at the same load.
            if (was_raise_ && age_<=72)
                failed_raise_ceiling_=std::min(failed_raise_ceiling_,scale_);
            scale_=std::max(low_,scale_-(busy*100>budget_us_*118 ? 10 : 5));
            was_raise_=false;
            return Decision{scale_,busy,true,reflection_tier_,false};
        }
        if (scale_<high_ && count_>=up_window) {
            const int quiet=percentile(up_window,4,5);
            const int next=std::min(high_,scale_+5);
            // Assume all time scales with pixel area. Ask for extra headroom
            // to retry a failed gear, not a blind periodic oscillator.
            const int raise_headroom=next>=failed_raise_ceiling_ ? 74 : 88;
            if (int64_t(quiet)*100*next*next <
                int64_t(budget_us_)*raise_headroom*scale_*scale_) {
                scale_=next;
                was_raise_=true;
                if (scale_>=failed_raise_ceiling_) failed_raise_ceiling_=101;
                return Decision{scale_,quiet,false,reflection_tier_,false};
            }
        }
        if (use_reflection_tiers_ && reflection_tier_>0 && scale_==high_ && count_>=up_window) {
            const int quiet=percentile(up_window,4,5);
            const int target=reflection_tier_-1;
            const int required_headroom=target<=failed_reflection_gear_ ? 61 : 77;
            if (quiet*100<budget_us_*required_headroom) {
                reflection_tier_=target;
                last_reflection_raise_=true;
                if (target<failed_reflection_gear_) failed_reflection_gear_=target;
                return Decision{scale_,quiet,false,reflection_tier_,true};
            }
        }
        return std::nullopt;
    }
private:
    static constexpr std::size_t down_window=16, up_window=64;
    int percentile(std::size_t n,unsigned numerator,unsigned denominator) const noexcept {
        auto buffer=std::array<int,up_window>{};
        for (std::size_t i=0;i<n;++i)
            buffer[i]=samples_[(cursor_+samples_.size()-1-i)%samples_.size()];
        const auto kth=buffer.begin()+((numerator*n+denominator-1)/denominator-1);
        std::nth_element(buffer.begin(),kth,buffer.begin()+n);
        return *kth;
    }
    std::array<int,up_window> samples_{};
    std::size_t cursor_=0, count_=0, checks_=0;
    unsigned settled_=0, age_=0, down_streak_=0;
    int low_=100, high_=100, scale_=100, budget_us_=0, failed_raise_ceiling_=101;
    bool was_raise_=false;
    bool use_reflection_tiers_=false,last_reflection_raise_=false;
    int reflection_tier_=0,failed_reflection_gear_=-1;
    uint32_t through_=0;
};
} // namespace desktop
