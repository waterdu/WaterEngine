#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace desktop {
class FrameIntervals {
public:
    static constexpr std::size_t capacity = 120;
    struct Summary {
        unsigned samples{};
        double fps{}, p95_ms{}, worst_ms{};
    };
    void reset() { size_=cursor_=0; stamp_=0; newest_=last_update_=0; }
    void add(std::uint64_t id,std::int64_t timestamp,std::uint64_t now) {
        if (timestamp<=0 || id<=newest_) return;
        if (stamp_) {
            if(timestamp<=stamp_) { newest_=id; return; }
            const auto interval=timestamp-stamp_;
            intervals_[cursor_]=interval;
            cursor_=(cursor_+1)%capacity;
            size_=std::min(size_+1,capacity);
        }
        stamp_=timestamp;
        newest_=id;
        last_update_=now;
    }
    Summary summary(std::uint64_t now) const {
        if(size_<8 || now<last_update_ || now-last_update_>1'500'000'000ull) return {};
        std::array<std::int64_t,capacity> order=intervals_;
        const auto k=(size_*95+99)/100-1;
        std::nth_element(order.begin(),order.begin()+k,order.begin()+size_);
        double sum=0;
        std::int64_t worst=0;
        for(std::size_t i=0;i<size_;++i) {sum+=intervals_[i];worst=std::max(worst,intervals_[i]);}
        return {static_cast<unsigned>(size_),size_*1.e9/sum,order[k]*1.e-6,worst*1.e-6};
    }
    // Rate of observed frame boundaries over the most recent ~1s, independent
    // of simulation refresh and of the debug percentile calculation.
    double recent_rate(std::uint64_t now) const {
        if (!size_ || now<last_update_ || now-last_update_>1'500'000'000ull) return 0;
        constexpr std::int64_t window=1'000'000'000;
        std::int64_t span=0;
        std::size_t samples=0;
        while (samples<size_ && span<window) {
            span+=intervals_[(cursor_+capacity-1-samples)%capacity];
            ++samples;
        }
        return span>=500'000'000 && samples>0 ? samples*1.e9/span : 0;
    }
private:
    std::array<std::int64_t,capacity> intervals_{};
    std::size_t size_{},cursor_{};
    std::int64_t stamp_{};
    std::uint64_t newest_{},last_update_{};
};
} // namespace desktop
