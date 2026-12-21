#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace waterengine::runner::desktop {
class DesktopDoubleTap {
public:
    struct Binding { uint16_t key{}, pulse{}, edge{}; };
    static constexpr std::size_t capacity=8;
    std::array<Binding,capacity> bindings{};
    uint8_t within_ticks=18;

    void reset() noexcept { held_={}; pending_=0; when_=0; output_=0; }

    void route(uint16_t key,bool down,bool repeat,bool active,uint64_t tick) noexcept {
        if (!active) { reset(); return; }
        if (!key) return;
        for (std::size_t i=0;i<capacity;++i) if (bindings[i].key==key) {
            if (!down) { held_[i]=false; return; }
            if (repeat || held_[i]) return;
            bool other=false;
            for (std::size_t j=0;j<capacity;++j) if (j!=i && held_[j]) other=true;
            held_[i]=true;
            output_|=bindings[i].edge;
            if (other) { pending_=0; return; }
            if (pending_==key && tick>=when_ && tick-when_<=within_ticks) {
                output_|=bindings[i].pulse;
                pending_=0;
            } else {
                pending_=key;
                when_=tick;
            }
            return;
        }
    }

    uint16_t drain() noexcept { return std::exchange(output_,uint16_t(0)); }

private:
    std::array<bool,capacity> held_{};
    uint16_t pending_{},output_{};
    uint64_t when_{};
};
} // namespace waterengine::runner::desktop
