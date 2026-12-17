#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <map>

namespace waterengine::ui {

// Geometry and activation are platform independent. All resolved coordinates
// are framebuffer pixels with a top-left origin; no window handle is needed.
struct Point { float x{}, y{}; bool operator==(const Point&) const = default; };
struct Rect { float x{}, y{}, w{}, h{}; bool operator==(const Rect&) const = default; };
struct Insets { int left{}, top{}, right{}, bottom{}; bool operator==(const Insets&) const = default; };
struct Viewport { Rect design, safe; float scale{}; Rect framebuffer; };
enum class ScaleMode { fit, balanced };
enum class Fit { contain, cover, stretch };
enum class Space { design, safe, viewport };
enum class Direction { left, right, up, down, next, previous };

struct Target {
    uint32_t id{};
    Rect bounds{};
    bool focusable{};
    Rect navigation_bounds{};
};

struct InteractionState {
    uint32_t hovered{}, pressed{}, focused{};
    std::string layout_id;
    std::map<uint32_t,Point> scroll;
    bool operator==(const InteractionState&) const = default;
};

inline constexpr float reference_width = 1280.0f;
inline constexpr float reference_height = 720.0f;

inline Viewport viewport(int width, int height, Insets insets = {}, ScaleMode mode = ScaleMode::fit) {
    if (width <= 0 || height <= 0) return {};
    const float w = float(width), h = float(height);
    const auto sx=w/reference_width,sy=h/reference_height;
    // Equal logarithmic weight preserves a uniform scale, without making
    // the shorter aspect determine all safe-anchored widget sizes.
    const float s=mode==ScaleMode::balanced?std::sqrt(sx*sy):std::min(sx,sy);
    const float left = float(std::clamp(insets.left, 0, width));
    const float top = float(std::clamp(insets.top, 0, height));
    const float right = float(std::clamp(insets.right, 0, width));
    const float bottom = float(std::clamp(insets.bottom, 0, height));
    return {{(w-reference_width*s)*0.5f, (h-reference_height*s)*0.5f,
             reference_width*s, reference_height*s},
            {left, top, std::max(0.0f,w-left-right), std::max(0.0f,h-top-bottom)}, s,{0,0,w,h}};
}

inline Rect intersection(Rect a, Rect b) {
    const float x = std::max(a.x,b.x), y = std::max(a.y,b.y);
    return {x,y,std::max(0.0f,std::min(a.x+a.w,b.x+b.w)-x),
                std::max(0.0f,std::min(a.y+a.h,b.y+b.h)-y)};
}
inline bool contains(Rect a, float x, float y) {
    return a.w > 0 && a.h > 0 && x >= a.x && x < a.x+a.w && y >= a.y && y < a.y+a.h;
}

inline Rect bounds(const Viewport& v, Rect r, Point anchor = {}, Point pivot = {},
                   Space space = Space::design) {
    if (space == Space::viewport) {
        // Root fills (e.g. modal backdrop) are deliberately independent of
        // proportional content scaling and safe-area insets.
        const auto& f=v.framebuffer;
        return {f.x+(r.x/reference_width)*f.w,f.y+(r.y/reference_height)*f.h,
                (r.w/reference_width)*f.w,(r.h/reference_height)*f.h};
    }
    const Rect ref = space == Space::design ? v.design : v.safe;
    return {ref.x + ref.w*anchor.x + (r.x-r.w*pivot.x)*v.scale,
            ref.y + ref.h*anchor.y + (r.y-r.h*pivot.y)*v.scale, r.w*v.scale,r.h*v.scale};
}
inline Rect clip_for(const Viewport& v, Space space) {
    if (space == Space::viewport) return v.framebuffer;
    return space == Space::design ? intersection(v.design,v.framebuffer) : v.safe;
}
inline Point to_reference(const Viewport& v, float x, float y) {
    if (v.scale <= 0) return {-1,-1};
    return {(x-v.design.x)/v.scale,(y-v.design.y)/v.scale};
}

/* A progress fill clips a fixed-size track. The visible fraction is not
   the gradient's coordinate system, so intermediate colors remain stable. */
inline Rect progress_clip(Rect track,float value,bool reverse=false) {
    if (!std::isfinite(value) || !(track.w>0 && track.h>0)) return {};
    const float span=track.w*std::clamp(value,0.f,1.f);
    return {reverse?track.x+track.w-span:track.x,track.y,span,track.h};
}
struct ImageGeometry { Rect destination, source; };

// Crop is a unit rectangle relative to the entire image. Contain retains
// this crop and centers the destination. Cover retains the full destination
// and takes a further centered crop. Source output is in image pixels.
inline ImageGeometry image_geometry(Rect box, float texture_width, float texture_height, Rect crop, Fit fit) {
    if (!(box.w > 0 && box.h > 0 && texture_width > 0 && texture_height > 0)) return {};
    crop=intersection(crop,{0,0,1,1});
    Rect src={crop.x*texture_width,crop.y*texture_height,crop.w*texture_width,crop.h*texture_height};
    if (!(src.w > 0 && src.h > 0)) return {};
    if (fit == Fit::contain) {
        const float k=std::min(box.w/src.w,box.h/src.h);
        const float sw=src.w*k, sh=src.h*k;
        box={box.x+(box.w-sw)*0.5f,box.y+(box.h-sh)*0.5f,sw,sh};
    } else if (fit == Fit::cover) {
        const float k=std::max(box.w/src.w,box.h/src.h);
        const float sw=box.w/k, sh=box.h/k;
        src={src.x+(src.w-sw)*0.5f,src.y+(src.h-sh)*0.5f,sw,sh};
    }
    return {box,src};
}

inline uint32_t hit(std::span<const Target> targets,float x,float y) {
    for (auto i=targets.rbegin(); i!=targets.rend(); ++i)
        if (i->id && contains(i->bounds,x,y)) return i->id;
    return 0;
}
inline bool visible(Rect r) { return r.w > 0 && r.h > 0; }
inline bool can_activate(const Target& t) {
    return t.id && t.focusable && visible(t.bounds);
}
inline Rect navigation_bounds(const Target& t) {
    return visible(t.navigation_bounds) ? t.navigation_bounds : t.bounds;
}
inline bool can_focus(const Target& t) {
    return t.id && t.focusable && visible(navigation_bounds(t));
}

// Stable authored order is a deterministic tiebreaker. Tab can wrap;
// directional moves never jump through the opposite edge unexpectedly.
inline uint32_t next_focus(std::span<const Target> targets,uint32_t current,Direction direction) {
    std::size_t first=targets.size(), last=targets.size(), at=targets.size();
    for (std::size_t i=0;i<targets.size();++i) if (can_focus(targets[i])) {
        if (first==targets.size()) first=i;
        last=i;
        if (targets[i].id==current && at==targets.size()) at=i;
    }
    if (first==targets.size()) return 0;
    if (at==targets.size()) return targets[direction==Direction::previous?last:first].id;
    if (direction==Direction::next || direction==Direction::previous) {
        for (std::size_t delta=1;delta<targets.size();++delta) {
            const auto i=(at+targets.size()+(direction==Direction::next?delta:targets.size()-delta))%targets.size();
            if (can_focus(targets[i]) && targets[i].id!=current) return targets[i].id;
        }
        return current;
    }
    const Rect a=navigation_bounds(targets[at]);
    const auto x=a.x+a.w*0.5f,y=a.y+a.h*0.5f;
    float best=std::numeric_limits<float>::infinity();
    uint32_t result=current;
    for (const auto& node:targets) {
        if (!can_focus(node) || node.id==current) continue;
        const auto b=navigation_bounds(node);
        const float dx=b.x+b.w*0.5f-x,dy=b.y+b.h*0.5f-y;
        const bool horizontal=direction==Direction::left || direction==Direction::right;
        const float parallel=horizontal?(direction==Direction::left?-dx:dx):(direction==Direction::up?-dy:dy);
        if (parallel <= 0.01f) continue;
        const float cross=std::abs(horizontal?dy:dx);
        const float score=parallel+cross*3.0f+cross*cross/parallel;
        if (score < best) { best=score;result=node.id; }
    }
    return result;
}

} // namespace waterengine::ui
