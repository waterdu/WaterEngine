#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace desktop {

// Consumption is per ordered confirmed round/seat. Repeated render frames or
// correction callbacks cannot turn the same action serial into more flashes.
class DeclarationSchedule {
public:
    void round(uint32_t generation,uint32_t r) noexcept {
        if (generation==generation_ && r==round_) return;
        *this={}; generation_=generation; round_=r;
    }
    [[nodiscard]] bool observe(unsigned seat,uint32_t serial,uint32_t age,
                               uint32_t tick,unsigned duration) noexcept {
        if(seat>=seen_.size() || !serial || serial<=seen_[seat] || age>4 ||
           duration<6 || duration>24) return false;
        seen_[seat]=serial;
        if(active_ && (tick<start_ || tick-start_<duration_+6u)) return false;
        start_=tick;duration_=duration;active_=true;
        return true;
    }
    [[nodiscard]] float weight(uint32_t tick) const noexcept {
        if(!active_ || tick<start_ || tick-start_>=duration_) return 0.f;
        const float p=float(tick-start_)/float(duration_);
        const float a=std::clamp(p/.25f,0.f,1.f);
        const float b=std::clamp((p-.42f)/.58f,0.f,1.f);
        return a*a*(3.f-2.f*a)*(1.f-b*b*(3.f-2.f*b));
    }
private:
    uint32_t generation_{},round_{},start_{},duration_{};
    std::array<uint32_t,2> seen_{};
    bool active_{};
};

} // namespace desktop
