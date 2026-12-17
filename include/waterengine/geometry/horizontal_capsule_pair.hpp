#pragma once
#include "waterengine/geometry/overlap.hpp"
#include <algorithm>
#include <array>
#include <cstdint>

namespace waterengine::geometry {
// Fixed-grid, two kinematic upright capsules. This does not select game
// collision layers, trigger volumes, hitboxes, or platforming policies.
struct UprightMotion {
    Point3 previous{}, desired{}; // feet at the base of the capsule
    std::int32_t radius{}, height{};
};
struct HorizontalLimits {
    std::int32_t min_x{}, max_x{}, min_z{}, max_z{};
};
struct CapsulePairResult {
    std::array<Point3,2> feet{};
    bool contact=false, resolved=true;
};
inline constexpr std::int64_t integer_length(std::uint64_t square) noexcept {
    std::uint64_t n=0, bit=std::uint64_t{1}<<62;
    while (bit>square) bit>>=2;
    while (bit) {
        if (square>=n+bit) {square-=n+bit;n=(n>>1)+bit;}
        else n>>=1;
        bit>>=2;
    }
    return static_cast<std::int64_t>(n);
}
inline CapsulePairResult resolve_horizontal_capsules(const std::array<UprightMotion,2>& bodies,
    HorizontalLimits room,bool ignore_pair=false) noexcept {
    using I=std::int64_t;
    constexpr I scale=65536;
    CapsulePairResult answer{{bodies[0].desired,bodies[1].desired}};
    const auto sq=[](I x,I z) {return x*x+z*z;};
    const auto clip=[room](Point3& p) {
        p.x=std::clamp(p.x,room.min_x,room.max_x);p.z=std::clamp(p.z,room.min_z,room.max_z);
    };
    if (room.min_x>room.max_x || room.min_z>room.max_z ||
            room.min_x< -30'000'000 || room.min_z< -30'000'000 ||
            room.max_x>30'000'000 || room.max_z>30'000'000) {answer.resolved=false;return answer;}
    for (const auto& b:bodies) {
        const auto in=[](I v) {return v>=-30'000'000 && v<=30'000'000;};
        if (b.previous.x<room.min_x || b.previous.x>room.max_x ||
            b.previous.z<room.min_z || b.previous.z>room.max_z ||
            b.radius<=0 || b.radius>1'000'000 || b.height<I(2)*b.radius ||
            b.height>2'000'000 || !in(b.previous.x) || !in(b.previous.y) || !in(b.previous.z) ||
            !in(b.desired.x) || !in(b.desired.y) || !in(b.desired.z) ||
            I(b.desired.x)-b.previous.x>200000 || I(b.previous.x)-b.desired.x>200000 ||
            I(b.desired.z)-b.previous.z>200000 || I(b.previous.z)-b.desired.z>200000) {answer.resolved=false;return answer;}
    }
    for (auto& p:answer.feet) clip(p);
    if (ignore_pair) return answer;
    const auto& a=bodies[0];const auto& b=bodies[1];
    const I r=I(a.radius)+b.radius;
    // Gap between the two vertical spine segments after the respective Y
    // steps. If it exceeds both radii, the actors can pass above/below.
    const I low_a=I(a.desired.y)+a.radius, low_b=I(b.desired.y)+b.radius;
    const I high_a=I(a.desired.y)+a.height-a.radius, high_b=I(b.desired.y)+b.height-b.radius;
    const I gap=std::max({I(0),low_a-high_b,low_b-high_a});
    if (gap>=r) return answer;
    const I required_sq=r*r-gap*gap;
    const I floor_radius=integer_length(static_cast<std::uint64_t>(required_sq));
    const I radius=floor_radius+(floor_radius*floor_radius<required_sq ? 1 : 0);
    const auto ends=answer.feet;
    const I ax=I(a.previous.x)-b.previous.x, az=I(a.previous.z)-b.previous.z;
    const I dx=I(ends[0].x)-ends[1].x-ax,dz=I(ends[0].z)-ends[1].z-az;
    const I d2=sq(dx,dz),approach=-(ax*dx+az*dz);
    const auto partial=[](I n,I d) {
        if (n>=d) return scale;
        I q=0;
        for (int i=0;i<16;++i) {n*=2;q*=2;if(n>=d){n-=d;++q;}}
        return q;
    };
    const auto at=[&](I q) {
        std::array<Point3,2> p{};
        for (std::size_t i=0;i<2;++i) {
            const auto src=bodies[i].previous;const auto dst=ends[i];
            p[i]={std::int32_t(src.x+(I(dst.x)-src.x)*q/scale),dst.y,
                  std::int32_t(src.z+(I(dst.z)-src.z)*q/scale)};
        }
        return p;
    };
    const auto separation=[&](std::array<Point3,2> p) {
        return sq(I(p[0].x)-p[1].x,I(p[0].z)-p[1].z);
    };
    if (d2 && approach>0 && sq(ax,az)>=required_sq) {
        I lo=0,hi=partial(approach,d2);
        if (hi<scale && separation(at(hi))>=required_sq && separation(at(hi+1))<required_sq) ++hi;
        if (separation(at(hi))<required_sq) {
            answer.contact=true;
            while (hi-lo>1) {
                const I mid=(hi+lo)/2;
                if (separation(at(mid))<required_sq) hi=mid; else lo=mid;
            }
            answer.feet=at(lo);
            const I nx=I(answer.feet[0].x)-answer.feet[1].x,nz=I(answer.feet[0].z)-answer.feet[1].z;
            const I n2=std::max(I(1),sq(nx,nz));
            for (std::size_t i=0;i<2;++i) {
                auto& p=answer.feet[i];
                I x=I(ends[i].x)-p.x,z=I(ends[i].z)-p.z;
                const I dot=x*nx+z*nz;
                if ((i==0 && dot<0) || (i==1 && dot>0)) {
                    x-=dot*nx/n2;z-=dot*nz/n2;
                }
                p.x+=static_cast<std::int32_t>(x);p.z+=static_cast<std::int32_t>(z);clip(p);
            }
        }
    }
    // For landing/initial overlap, resolve a residual geometrically rather than
    // exchanging seats. Prefer to leave an unmoving actor where it is.
    const bool moved0=ends[0].x!=a.previous.x || ends[0].z!=a.previous.z;
    const bool moved1=ends[1].x!=b.previous.x || ends[1].z!=b.previous.z;
    for (int pass=0;pass<4 && separation(answer.feet)<required_sq;++pass) {
        answer.contact=true;
        I x=I(answer.feet[0].x)-answer.feet[1].x,z=I(answer.feet[0].z)-answer.feet[1].z;
        const I separation_now=integer_length(static_cast<std::uint64_t>(sq(x,z)));
        if (!(x||z)) {x=ax;z=az;if (!(x||z)) x=-1;}
        const I size=std::max<I>(1,integer_length(static_cast<std::uint64_t>(sq(x,z))));
        const I n=radius-separation_now+2;
        const auto move=[&](std::size_t i,I s) {
            auto& p=answer.feet[i];
            p.x+=std::int32_t(x*s/size);p.z+=std::int32_t(z*s/size);clip(p);
        };
        if (pass==0 && moved0!=moved1) move(moved0?0:1,moved0?n:-n);
        else if (pass==1) move(0,n);
        else if (pass==2) move(1,-n);
        else {move(0,(n+1)/2);move(1,-(n+1)/2);}
    }
    answer.resolved=separation(answer.feet)>=required_sq;
    return answer;
}
} // namespace waterengine::geometry
