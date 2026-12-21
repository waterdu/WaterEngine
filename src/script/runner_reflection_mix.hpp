#pragma once

#include "runner_reflection_probes.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>

namespace waterengine::runner {
inline constexpr unsigned probe_mix_quanta=1024;
inline constexpr std::size_t probe_mix_sources=max_reflection_probes+1;
inline constexpr std::size_t probe_mix_many=probe_mix_sources;

// Positions are API-level world XYZ in centimetres. Weights are deterministic
// and depend only on the camera and authored volumes, never elapsed time.
struct ProbeMixWeights {
    std::array<unsigned,probe_mix_sources> value{};
    bool operator==(const ProbeMixWeights&) const = default;
    [[nodiscard]] std::size_t only_source() const noexcept {
        for (std::size_t i=0;i<value.size();++i) if (value[i]==probe_mix_quanta) return i;
        return probe_mix_many;
    }
};

inline double probe_smooth(double t) noexcept {
    t=std::clamp(t,0.,1.);
    return t*t*(3.-2.*t);
}

inline ProbeMixWeights probe_mix_weights(std::span<const SceneReflectionProbe> boxes,
        unsigned availability,const std::array<double,3>& eye_cm,int fade_cm) noexcept {
    ProbeMixWeights out;
    out.value[global_reflection_probe]=probe_mix_quanta;
    if (fade_cm<=0 || !std::isfinite(eye_cm[0]) || !std::isfinite(eye_cm[1]) || !std::isfinite(eye_cm[2])) return out;
    std::array<double,probe_mix_sources> mass{};
    double local_cover=0., remaining=1., weighted=0.;
    const std::size_t n=std::min(boxes.size(),max_reflection_probes);
    for (std::size_t i=0;i<n;++i) {
        if (!(availability&(1u<<i))) continue;
        double depth=std::numeric_limits<double>::infinity();
        for (std::size_t a=0;a<3;++a) {
            depth=std::min(depth,std::min(eye_cm[a]-boxes[i].min_cm[a],boxes[i].max_cm[a]-eye_cm[a]));
        }
        const auto t=probe_smooth(.5+.5*depth/double(fade_cm));
        local_cover+=t;
        mass[i]=remaining*t;
        weighted+=mass[i];
        // Earlier volumes retain priority only as they approach full interior.
        // At a shared doorway both can take part without injecting global light.
        remaining*=1.-probe_smooth(2.*t-1.);
    }
    if (weighted<=0.) return out;
    const double coverage=std::min(1.,local_cover);
    for (std::size_t i=0;i<n;++i) mass[i]*=coverage/weighted;
    mass[global_reflection_probe]=1.-coverage;
    unsigned q=0;
    for (std::size_t i=0;i<mass.size();++i) {
        mass[i]*=probe_mix_quanta;
        out.value[i]=static_cast<unsigned>(mass[i]);
        mass[i]-=out.value[i];
        q+=out.value[i];
    }
    while (q<probe_mix_quanta) {
        const auto next=std::max_element(mass.begin(),mass.end());
        ++out.value[std::size_t(next-mass.begin())];
        *next=-1.;
        ++q;
    }
    return out;
}

// Same slab rule used by the opt-in material. Start outside, degenerate ray or
// projected zero vector falls back to the ordinary material sample direction.
inline std::array<double,3> box_projected_direction(const std::array<double,3>& origin,
        const std::array<double,3>& direction,const std::array<double,3>& lo,
        const std::array<double,3>& hi,const std::array<double,3>& capture) noexcept {
    auto t=std::numeric_limits<double>::infinity();
    for (std::size_t a=0;a<3;++a) {
        if (!std::isfinite(origin[a]) || !std::isfinite(direction[a]) || !std::isfinite(capture[a]) ||
            !(hi[a]>lo[a]) || origin[a]<lo[a] || origin[a]>hi[a]) return direction;
        const auto axis=direction[a];
        if (std::abs(axis)<=1.e-8) continue;
        t=std::min(t, ((axis>0. ? hi[a] : lo[a])-origin[a])/axis);
    }
    if (!std::isfinite(t) || t<0.) return direction;
    std::array<double,3> projected{};
    double length_sq=0.;
    for (std::size_t a=0;a<3;++a) {
        projected[a]=origin[a]+t*direction[a]-capture[a];
        length_sq+=projected[a]*projected[a];
    }
    return length_sq>1.e-12 ? projected : direction;
}

// R11G11B10F (unsigned mini-floats). Only finite little-endian KTX1 data
// enters this path. Linear decode does not interpolate the encoded bits.
template<unsigned Mantissa> inline float probe_decode(unsigned x) noexcept {
    const unsigned e=x>>Mantissa, m=x&((1u<<Mantissa)-1u);
    if (e>=31) return 0.f;
    return e ? std::ldexp(float((1u<<Mantissa)|m),int(e)-15-int(Mantissa))
             : std::ldexp(float(m),-14-int(Mantissa));
}
template<unsigned Mantissa> inline unsigned probe_encode(float x) noexcept {
    if (!(x>0.f)) return 0u;
    const auto word=std::bit_cast<std::uint32_t>(x);
    auto e=int((word>>23)&255u)-112;
    constexpr std::uint32_t mask=(1u<<Mantissa)-1u;
    if (e<=0) return std::min(1u<<Mantissa,static_cast<unsigned>(x*float(1u<<(14+Mantissa))+.5f));
    if (e>=31) return (30u<<Mantissa)|mask;
    constexpr auto shift=23-Mantissa;
    auto m=word&0x7fffffu;
    m=(m+(1u<<(shift-1))-1u+((m>>shift)&1u))>>shift;
    if (m>mask) { m=0; ++e; }
    if (e>=31) return (30u<<Mantissa)|mask;
    return (unsigned(e)<<Mantissa)|m;
}
inline std::array<float,3> probe_unpack(std::uint32_t encoded) noexcept {
    static const auto r=[]{
        std::array<float,2048> f{};
        for (unsigned i=0;i<f.size();++i) f[i]=probe_decode<6>(i);
        return f;
    }();
    static const auto b=[]{
        std::array<float,1024> f{};
        for (unsigned i=0;i<f.size();++i) f[i]=probe_decode<5>(i);
        return f;
    }();
    return {r[encoded&2047u],r[(encoded>>11)&2047u],b[(encoded>>22)&1023u]};
}
inline std::uint32_t probe_pack(const std::array<float,3>& x) noexcept {
    return probe_encode<6>(x[0])|(probe_encode<6>(x[1])<<11)|(probe_encode<5>(x[2])<<22);
}
} // namespace waterengine::runner

