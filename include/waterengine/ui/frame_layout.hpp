#pragma once

#include "waterengine/lua_host.hpp"
#include "waterengine/ui/layout.hpp"

namespace waterengine::ui {

// The authored frame selects one transform for drawing, pointer/scroll,
// focus and world-to-UI projection; use actual framebuffer pixels.
inline Viewport authored_viewport(int width,int height,script::UiFrame::ScaleMode mode,Insets insets={}) {
    const auto scale=mode==script::UiFrame::ScaleMode::balanced?ScaleMode::balanced:ScaleMode::fit;
    return viewport(width,height,insets,scale);
}

inline Space authored_space(script::UiCommand::Space space) {
    switch (space) {
    case script::UiCommand::Space::safe: return Space::safe;
    case script::UiCommand::Space::viewport: return Space::viewport;
    default: return Space::design;
    }
}
inline Placement authored_placement(const script::UiCommand& c) {
    return {{c.x,c.y,c.w,c.h},{c.anchor.x,c.anchor.y},{c.pivot.x,c.pivot.y},authored_space(c.space),c.region};
}
inline Layout authored_layout(Viewport v,const script::UiFrame& frame,const InteractionState& state) {
    std::array<Region,16> regions{};
    const auto count=std::min(regions.size(),frame.regions.size());
    for (std::size_t i=0;i<count;++i) {
        const auto& r=frame.regions[i];
        regions[i]={r.id,{{r.x,r.y,r.w,r.h},{r.anchor.x,r.anchor.y},{r.pivot.x,r.pivot.y},
                          authored_space(r.space),r.parent},{r.content_w,r.content_h}};
    }
    const InteractionState empty;
    return {v,std::span(regions.data(),count),state.layout_id==frame.layout_id?state:empty};
}
inline std::vector<Target> authored_targets(const Layout& layout,const script::UiFrame& frame) {
    std::vector<Target> targets;
    targets.reserve(frame.commands.size());
    for (const auto& c:frame.commands) {
        if (!c.id || c.disabled) continue;
        const auto p=authored_placement(c);
        const auto item=layout.resolve(p);
        const auto visible_box=intersection(item.box,item.clip);
        const bool shown=visible(visible_box);
        const bool navigable=c.focus && (shown || layout.reveal(p));
        if (shown || navigable)
            targets.push_back({c.id,visible_box,c.focus,navigable&&c.region?item.box:Rect{}});
    }
    return targets;
}
inline uint32_t authored_hit(const Layout& layout,const script::UiFrame& frame,float x,float y) {
    for (auto i=frame.commands.rbegin();i!=frame.commands.rend();++i) {
        if (!i->id || i->disabled) continue;
        const auto hit=layout.resolve(authored_placement(*i));
        if (contains(intersection(hit.box,hit.clip),x,y)) return i->id;
    }
    return 0;
}
inline bool authored_reveal(const Layout& layout,const script::UiFrame& frame,uint32_t id,InteractionState& state) {
    for (auto i=frame.commands.rbegin();i!=frame.commands.rend();++i)
        if (i->id==id && !i->disabled && i->focus && layout.reveal(authored_placement(*i),&state)) return true;
    return false;
}

} // namespace waterengine::ui