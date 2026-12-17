#pragma once

#include "waterengine/ui/canvas.hpp"
#include <array>
#include <string_view>
#include <utility>

namespace waterengine::ui {

struct Placement {
    Rect rect;
    Point anchor, pivot;
    Space space{Space::design};
    uint32_t region{};
};
struct Region {
    uint32_t id{};
    Placement placement;
    Point content;
};
struct ResolvedPlacement { Rect box, clip; };

inline bool sync_layout(InteractionState& state, std::string_view layout_id) {
    if (state.layout_id == layout_id) return false;
    state.layout_id = layout_id;
    state.scroll.clear();
    return true;
}

// Immutable snapshot used by renderers, pointer/scroll hit-tests and focus.
class Layout {
    struct ResolvedRegion {
        uint32_t id{}, parent{};
        Rect box, clip;
        Point offset, limit;
        std::size_t depth{};
        Space root_space{};
    };
    std::array<ResolvedRegion,16> regions_{};
    Viewport viewport_;
    std::size_t count_{};

    const ResolvedRegion* find(uint32_t id) const {
        for (std::size_t i=0;i<count_;++i) if (regions_[i].id == id) return &regions_[i];
        return nullptr;
    }
    static Point offset_for(const InteractionState& state, uint32_t id, Point limit) {
        if (const auto it=state.scroll.find(id); it!=state.scroll.end())
            return {std::clamp(it->second.x,0.0f,limit.x),std::clamp(it->second.y,0.0f,limit.y)};
        return {};
    }
    static Rect relative_box(Rect box, Point offset, float scale, const Placement& p) {
        return {box.x+box.w*p.anchor.x+(p.rect.x-p.rect.w*p.pivot.x-offset.x)*scale,
                box.y+box.h*p.anchor.y+(p.rect.y-p.rect.h*p.pivot.y-offset.y)*scale,
                p.rect.w*scale,p.rect.h*scale};
    }
    static float reveal_delta(float at,float span,float win_at,float win_span) {
        // Oversized item: preserve its visible portion; otherwise reveal fully.
        if (span>win_span) {
            if (at>win_at) return at-win_at;
            if (at+span<win_at+win_span) return at+span-(win_at+win_span);
            return 0;
        }
        if (at<win_at) return at-win_at;
        return std::max(0.0f,at+span-win_at-win_span);
    }

public:
    Layout(Viewport viewport, std::span<const Region> regions, const InteractionState& state)
        : viewport_(viewport) {
        for (const auto& r:regions) {
            if (count_==regions_.size() || !r.id || find(r.id)) continue;
            const auto* parent=find(r.placement.region);
            if (r.placement.region && !parent) continue;
            const auto resolved=resolve(r.placement);
            const Point limit{std::max(0.0f,r.content.x-r.placement.rect.w),
                              std::max(0.0f,r.content.y-r.placement.rect.h)};
            regions_[count_++]={r.id,r.placement.region,resolved.box,intersection(resolved.box,resolved.clip),
                                 offset_for(state,r.id,limit),limit,parent?parent->depth+1:1,
                                 parent?parent->root_space:r.placement.space};
        }
    }

    ResolvedPlacement resolve(const Placement& p) const {
        if (p.region) {
            const auto* region=find(p.region);
            if (!region) return {};
            return {relative_box(region->box,region->offset,viewport_.scale,p),region->clip};
        }
        return {bounds(viewport_,p.rect,p.anchor,p.pivot,p.space),clip_for(viewport_,p.space)};
    }

    // Returns a stable region id for a pointer drag. A non-scrollable child
    // is eligible when one of its ancestors can scroll.
    uint32_t scroll_region_at(float x,float y) const {
        const ResolvedRegion* picked=nullptr;
        for (std::size_t i=0;i<count_;++i) {
            const auto& r=regions_[i];
            if (!contains(r.clip,x,y) || (picked && r.depth<picked->depth)) continue;
            for (auto* at=&r;at;at=find(at->parent)) {
                if (at->limit.x>0 || at->limit.y>0) { picked=&r; break; }
            }
        }
        return picked?picked->id:0;
    }

    // Optional paint-only scroll affordances; never create pointer targets.
    // Offset ratio is 0 at the start, 1 at the end of a scrollable axis.
    template<class Visit>
    void each_scroll_region(Visit&& visit) const {
        for (std::size_t i=0;i<count_;++i) {
            const auto& r=regions_[i];
            if ((r.limit.x<=0 && r.limit.y<=0) || !visible(r.clip)) continue;
            const Point fraction{
                r.clip.w/(r.box.w+r.limit.x*viewport_.scale),
                r.clip.h/(r.box.h+r.limit.y*viewport_.scale)};
            const Point traveled{
                r.limit.x>0?r.offset.x/r.limit.x:0.f,
                r.limit.y>0?r.offset.y/r.limit.y:0.f};
            visit(r.id,r.clip,fraction,traveled);
        }
    }
    // Positive deltas reveal later content. Unconsumed travel in a nested
    // region bubbles to its next ancestor independently on each axis.
    bool scroll_region(uint32_t id,Point delta,InteractionState& state) const {
        if (!std::isfinite(delta.x) || !std::isfinite(delta.y)) return false;
        bool moved=false;
        for (auto* r=find(id);r;r=find(r->parent)) {
            const Point to{std::clamp(r->offset.x+delta.x,0.0f,r->limit.x),
                           std::clamp(r->offset.y+delta.y,0.0f,r->limit.y)};
            if (to != r->offset) {
                delta.x-=to.x-r->offset.x;
                delta.y-=to.y-r->offset.y;
                state.scroll[r->id]=to;
                moved=true;
            }
        }
        return moved;
    }
    bool scroll_at(float x,float y,Point delta,InteractionState& state) const {
        return scroll_region(scroll_region_at(x,y),delta,state);
    }
    // Nearest reveal through all ancestors. If the target can never become
    // visible (e.g. outside a non-scroll clip), do not alter any offset.
    bool reveal(const Placement& p,InteractionState* publish=nullptr) const {
        const auto placement=resolve(p);
        if (!p.region) return visible(intersection(placement.box,placement.clip));
        auto wanted=placement.box;
        if (!(viewport_.scale>0) || !visible(wanted)) return false;
        std::array<std::pair<uint32_t,Point>,16> updates{};
        std::size_t n=0;
        Space root=p.space;
        for (auto* r=find(p.region);r;r=find(r->parent)) {
            root=r->root_space;
            const auto window=r->parent?r->box:r->clip;
            const float dx=reveal_delta(wanted.x,wanted.w,window.x,window.w)/viewport_.scale;
            const float dy=reveal_delta(wanted.y,wanted.h,window.y,window.h)/viewport_.scale;
            const Point to{std::clamp(r->offset.x+dx,0.0f,r->limit.x),
                           std::clamp(r->offset.y+dy,0.0f,r->limit.y)};
            wanted.x-=(to.x-r->offset.x)*viewport_.scale;
            wanted.y-=(to.y-r->offset.y)*viewport_.scale;
            wanted=intersection(wanted,window);
            if (!visible(wanted)) return false;
            if (to != r->offset) updates[n++]={r->id,to};
        }
        if (!visible(intersection(wanted,clip_for(viewport_,root)))) return false;
        if (publish) for (std::size_t i=0;i<n;++i)
            publish->scroll[updates[i].first]=updates[i].second;
        return true;
    }
};

} // namespace waterengine::ui