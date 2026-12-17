#pragma once

#include "waterengine/ui/surface_ui.hpp"
#include <iostream>
#include <limits>

namespace ui_surface_cases {
using namespace waterengine::ui;
using waterengine::script::RunnerInput;
using waterengine::script::UiCommand;
using waterengine::script::UiFrame;
using Kind=waterengine::script::UiInputEvent::Kind;

inline UiFrame fixture() {
    using waterengine::script::UiRegion;
    UiFrame frame;
    frame.layout_id="layered";
    frame.locale="ja-JP";
    UiRegion root;
    root.id=1;
    root.x=40;root.y=30;root.w=270;root.h=160;root.content_w=270;root.content_h=380;
    root.space=UiCommand::Space::safe;
    frame.regions.push_back(root);
    UiRegion child;
    child.id=2;child.parent=1;
    child.x=12;child.y=15;child.w=220;child.h=310;child.content_w=220;child.content_h=310;
    frame.regions.push_back(child);
    UiCommand row;
    row.kind=UiCommand::Kind::rect;row.region=2;row.id=17;
    row.x=4;row.y=8;row.w=210;row.h=46;
    frame.commands.push_back(row);
    row.kind=UiCommand::Kind::button;row.id=32;row.focus=true;
    frame.commands.push_back(row);
    row.id=128;row.y=83;
    frame.commands.push_back(row);
    row.id=230;row.y=166;
    frame.commands.push_back(row);
    row.id=255;row.y=250;
    frame.commands.push_back(row);
    row.id=77;row.y=60;row.h=18;row.disabled=true;
    frame.commands.push_back(row);
    row.kind=UiCommand::Kind::image;row.id=0;row.y=2;row.h=4;row.asset="atlas/ui";
    row.fit=UiCommand::Fit::stretch;row.crop=waterengine::script::UiCrop{.5f,0,.5f,1};
    frame.commands.push_back(row);
    row.kind=UiCommand::Kind::text;row.w=170;row.y=8;row.h=46;row.text="\xE8\xA8\xAD\xE5\xAE\x9A \xE2\x80\xA2 \xE6\x98\xA0\xE5\x83\x8F";
    frame.commands.push_back(row);
    return frame;
}
inline Point center(Rect r) {return {r.x+r.w*.5f,r.y+r.h*.5f};}
inline Rect draw_for(const SurfaceSnapshot& s,uint32_t id) {
    for (const auto& item:s.draw) if (s.frame.commands[item.command_index].id==id) return item.clip;
    return {};
}
inline bool near(float a,float b){return std::abs(a-b)<.02f;}

inline int run() {
    const SurfaceMetrics portrait{31,720,1280,{20,44,20,68}};
    const auto frame=fixture();
    SurfaceUi surface;
    surface.set_frame(frame);
    if (!surface.snapshot().draw.empty() || !surface.set_metrics(portrait)) return 1;
    const auto& s=surface.snapshot();
    const auto one=center(draw_for(s,32)),two=center(draw_for(s,128));
    const Point combat{640,1140};
    if (!near(s.viewport.scale,.53125f) || s.viewport.safe!=Rect{20,44,680,1168} ||
        s.viewport.design.x<s.viewport.safe.x || s.viewport.design.y<s.viewport.safe.y ||
        s.hit(one)!=32 || s.hit(two)!=128 || s.captures(combat) || visible(draw_for(s,255)) ||
        s.hit(center(draw_for(s,77))) || !s.captures(center(draw_for(s,77))) ||
        s.frame.locale!="ja-JP" || !s.frame.hide_legacy || s.scroll_regions.size()!=1 ||
        s.scroll_regions.front().id!=1 ||
        !near(s.scroll_regions.front().visible_fraction.y,160.f/380.f) ||
        !near(s.scroll_regions.front().offset_ratio.y,0)) return 2;
    for (const auto& hit:s.hits) {
        if (hit.bounds!=draw_for(s,hit.id)) return 3;
        if (contains(hit.bounds,hit.bounds.x+hit.bounds.w,hit.bounds.y+.5f)) return 4;
    }
    bool image=false;
    for (const auto& item:s.draw) {
        const auto& c=s.frame.commands[item.command_index];
        if(c.kind!=UiCommand::Kind::image) continue;
        const auto geo=surface_image_geometry(item,c,128,64);
        if (geo.destination!=item.box || geo.source!=Rect{64,0,64,64}) return 5;
        image=true;
    }
    if (!image || argb_from_rgba(0x12345678u)!=0x78123456u) return 6;

    // Visual-only updates do not invalidate a frame the Activity just painted.
    const auto painted=s.stamp;
    auto recolored=frame;
    recolored.commands[1].color=0x00ff00ffu;
    surface.set_frame(recolored);
    if (s.stamp!=painted) return 7;
    auto send=[&](uint32_t id,PointerPhase phase,Point at) {
        return surface.pointer({s.stamp,id,phase,at});
    };
    auto take=[&](uint32_t id,Kind kind) {
        const auto e=surface.pop_event();
        return e && e->id==id && e->kind==kind;
    };
    if (send(0,PointerPhase::down,one)!=PointerResult::consumed ||
        send(0,PointerPhase::down,one)!=PointerResult::consumed ||
        send(9,PointerPhase::down,combat)!=PointerResult::ignored ||
        send(11,PointerPhase::down,two)!=PointerResult::consumed ||
        send(11,PointerPhase::up,two)!=PointerResult::ignored || !surface.confirm()) return 8;
    RunnerInput input;input.menu_item=8;
    if (!surface.apply_next(input) || !input.ui_event || input.ui_event->kind!=Kind::focus ||
        input.ui_event->id!=32 || input.menu_item || !take(32,Kind::press)) return 9;
    if (send(0,PointerPhase::up,one)!=PointerResult::consumed ||
        send(0,PointerPhase::up,one)!=PointerResult::ignored ||
        !surface.apply_next(input) || input.menu_item!=32u || input.ui_event->kind!=Kind::activate ||
        surface.pop_event()) return 10;

    // Crossing the clipping edge immediately cancels; re-entering is not a second tap.
    if (send(0,PointerPhase::down,one)!=PointerResult::consumed || !take(32,Kind::press) ||
        send(0,PointerPhase::move,{one.x-3.f,one.y})!=PointerResult::consumed ||
        send(0,PointerPhase::move,{s.viewport.safe.x-1.f,one.y})!=PointerResult::consumed ||
        !take(32,Kind::cancel) ||
        send(0,PointerPhase::up,one)!=PointerResult::consumed || surface.pop_event()) return 11;

    // Drag is locked to the start region (a non-scrollable child bubbles to its parent).
    const auto before_drag=s.stamp;
    if (send(2,PointerPhase::down,two)!=PointerResult::consumed || !take(128,Kind::focus) || !take(128,Kind::press))
        return 12;
    if (surface.pointer({before_drag,2,PointerPhase::move,{two.x,two.y-120}})!=PointerResult::consumed ||
        !take(128,Kind::cancel) || !visible(draw_for(s,255)) || s.stamp==before_drag || !near(s.scroll_regions.front().offset_ratio.y,1.f) ||
        surface.pointer({before_drag,2,PointerPhase::up,{two.x,two.y-145}})!=PointerResult::consumed ||
        surface.pop_event() ||
        surface.pointer({before_drag,4,PointerPhase::down,two})!=PointerResult::stale) return 13;

    // Focus already scrolled out: first confirm only reveals, second activates.
    if (!surface.confirm() || surface.pop_event() || !visible(draw_for(s,128)) ||
        !surface.confirm() || !take(128,Kind::activate)) return 14;
    const auto scroll_probe=center(draw_for(s,128));
    if (!surface.wheel(s.stamp,scroll_probe,{0,150}) || !visible(draw_for(s,255))) return 15;

    // Retain logical scroll across two resizes; keep the original cancel,
    // but never apply the pointer or down geometry of an older generation.
    const auto late=s.stamp;
    const auto last=center(draw_for(s,255));
    if (send(4,PointerPhase::down,last)!=PointerResult::consumed ||
        !take(255,Kind::focus) || !take(255,Kind::press)) return 16;
    const SurfaceMetrics landscape{32,1920,720,{90,25,38,24}};
    const SurfaceMetrics landscape_stable{33,1920,720,{88,25,38,24}};
    if (!surface.set_metrics(landscape) || !surface.set_metrics(landscape_stable) ||
        !take(255,Kind::cancel) || surface.pop_event() ||
        surface.pointer({late,4,PointerPhase::up,last})!=PointerResult::stale ||
        surface.set_metrics(landscape) || !visible(draw_for(s,255)) || !s.hit(center(draw_for(s,255)))) return 17;
    const auto current=center(draw_for(s,255));
    if (send(3,PointerPhase::down,current)!=PointerResult::consumed ||
        !take(255,Kind::focus) || !take(255,Kind::press)) return 18;
    surface.cancel_all(31);
    if (surface.pop_event()) return 19;
    surface.cancel_all(33);
    if (!take(255,Kind::cancel) || send(3,PointerPhase::up,current)!=PointerResult::ignored) return 20;

    // Whole-page replacement may reuse ids; it must not leak a queued activation.
    if (send(8,PointerPhase::down,current)!=PointerResult::consumed ||
        send(8,PointerPhase::up,current)!=PointerResult::consumed) return 21;
    auto other=frame;other.layout_id="other";
    surface.set_frame(other);
    if (surface.pop_event() || visible(draw_for(s,255)) || !s.hit(center(draw_for(s,32)))) return 22;
    if (send(5,PointerPhase::down,center(draw_for(s,32)))!=PointerResult::consumed ||
        !take(32,Kind::focus) || !take(32,Kind::press)) return 23;
    auto disabled=other;disabled.commands[1].disabled=true;
    surface.set_frame(disabled);
    if (!take(32,Kind::cancel) || send(5,PointerPhase::up,center(draw_for(s,32)))!=PointerResult::consumed ||
        surface.pop_event()) return 24;
    const auto under=center(draw_for(s,17));
    if (send(6,PointerPhase::down,under)!=PointerResult::consumed || !take(17,Kind::focus) ||
        !take(17,Kind::press) ||
        send(6,PointerPhase::up,{std::numeric_limits<float>::quiet_NaN(),200})!=PointerResult::consumed ||
        !take(17,Kind::cancel)) return 25;
    if (!surface.set_metrics({34,0,0,{}}) || !s.draw.empty() || !s.hits.empty() || s.captures(under)) return 26;

    // A queue overflow in the middle of a tap fails closed.
    SurfaceUi flood;
    flood.set_metrics(portrait);
    flood.set_frame(frame);
    for (int i=0;i<16;++i) {
        if (flood.pointer({flood.snapshot().stamp,42,PointerPhase::down,one})!=PointerResult::consumed ||
            flood.pointer({flood.snapshot().stamp,42,PointerPhase::up,one})!=PointerResult::consumed) return 27;
    }
    const auto last_event=flood.pop_event();
    if (flood.dropped_event_batches()!=1 || !last_event || last_event->kind!=Kind::cancel ||
        last_event->id!=32 || flood.pop_event()) return 28;
    SurfaceUi nav;
    nav.set_frame(frame);nav.set_metrics(portrait);
    if (!nav.move_focus(Direction::next) || !nav.move_focus(Direction::down) ||
        !nav.move_focus(Direction::down) || !visible(draw_for(nav.snapshot(),230)) ||
        !nav.confirm()) return 29;
    const auto a=nav.pop_event(),b=nav.pop_event(),c=nav.pop_event(),d=nav.pop_event();
    if (!a || !b || !c || !d || a->id!=32 || b->id!=128 || c->id!=230 ||
        d->kind!=Kind::activate || d->id!=230) return 30;
    std::cout << "SURFACE_UI_OK portrait landscape safe_insets nested_clip atlas pass_through ownership "
                 "sticky_cancel scroll_drag stale_stamp focus_guard page_resize queue_bound\n";
    return 0;
}
} // namespace ui_surface_cases