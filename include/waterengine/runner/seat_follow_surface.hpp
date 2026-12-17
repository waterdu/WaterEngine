#pragma once
#include "waterengine/level/level_manifest.hpp"
#include "waterengine/runner/seat_follow.hpp"

namespace waterengine::runner {
struct SeatFollowSurface {
    level::LevelManifest world;
    std::uint32_t ground_mask=0, ceiling_mask=0;
    double units_per_metre=100;
};
struct SeatSurfaceResult {
    bool ground=false, ceiling=false, moved=false;
};
// Only CPU-authored static collider data is queried. Colliders of unrelated
// layers, and the rendered objects' bounding boxes, cannot supply a floor.
inline SeatSurfaceResult correct_seat_surface(const SeatFollowSurface& surface, CameraPoint anchor,
                                              SeatFollowShot& shot) {
    SeatSurfaceResult result;
    const auto units=surface.units_per_metre;
    const auto grid=[units](double v) {return std::int32_t(std::llround(v*units));};
    const auto probe=[&](std::uint32_t mask,double reach)->std::optional<double> {
        if (!mask) return {};
        const geometry::Point3 origin{grid(anchor.x),grid(anchor.y),grid(anchor.z)};
        const geometry::Segment ray{origin,{origin.x,grid(anchor.y+reach),origin.z}};
        std::size_t index; geometry::SegmentHit hit;
        if (!level::cast_segment_colliders(surface.world,ray,mask,index,hit)) return {};
        const auto& box=surface.world.colliders[index].box;
        return double(reach<0 ? box.max.y : box.min.y)/units;
    };
    if (const auto bed=probe(surface.ground_mask,-50.)) {
        result.ground=true;
        if (const auto limit=*bed+.14;shot.eye.y<limit) {
            const auto off=shot.eye-anchor;
            if (off.y<-.0001 && anchor.y>limit) {
                shot.eye=anchor+off*std::clamp((limit-anchor.y)/off.y,0.,1.);
                if (const auto h=limit-anchor.y; std::hypot(shot.eye.x-anchor.x,h,shot.eye.z-anchor.z)<.85) {
                    auto x=off.x,z=off.z;
                    if (std::hypot(x,z)<.000001) {x=-shot.direction.x;z=-shot.direction.z;}
                    if (const auto n=std::hypot(x,z);n>=.000001) {
                        const auto r=std::sqrt(std::max(0.,.85*.85-h*h));
                        shot.eye.x=anchor.x+x*r/n;shot.eye.z=anchor.z+z*r/n;
                    }
                }
            }
            shot.eye.y=limit;result.moved=true;
        }
    }
    if (const auto lid=probe(surface.ceiling_mask,40.)) {
        result.ceiling=true;
        if (shot.eye.y>*lid-.45) {shot.eye.y=*lid-.45;result.moved=true;}
    }
    return result;
}
} // namespace waterengine::runner
