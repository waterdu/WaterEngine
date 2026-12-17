#pragma once

#include "waterengine/ui/frame_layout.hpp"

#include <deque>
#include <optional>

namespace waterengine::ui {

// All dimensions and pointer coordinates are local View/framebuffer pixels,
// not dp, screen coordinates, or the separate 3D swap-chain's render scale.
struct SurfaceMetrics {
    uint64_t generation{};
    int width{}, height{};
    Insets insets;
    bool fit_design_to_safe{true};
    bool operator==(const SurfaceMetrics&) const = default;
};
struct SurfaceStamp {
    uint64_t generation{}, revision{}; // revision 0: no presented-mask check
    bool operator==(const SurfaceStamp&) const = default;
};
inline Viewport surface_viewport(const SurfaceMetrics& m) {
    if (!m.generation) return {};
    auto v=viewport(m.width,m.height,m.insets);
    if (!m.fit_design_to_safe) return v;
    const auto safe=v.safe;
    const auto s=std::min(safe.w/reference_width,safe.h/reference_height);
    v.scale=s;
    v.design={safe.x+(safe.w-reference_width*s)*.5f,safe.y+(safe.h-reference_height*s)*.5f,
              reference_width*s,reference_height*s};
    return v;
}

struct SurfaceDrawItem {
    uint32_t command_index{};
    Rect box, clip; // clip already intersects own box, all ancestors and space
    bool hovered{}, pressed{}, focused{};
};
struct SurfaceHitBox {
    uint32_t id{};
    Rect bounds;
    bool operator==(const SurfaceHitBox&) const = default;
};
struct SurfaceScrollRegion {
    uint32_t id{};
    Rect clip;
    Point visible_fraction, offset_ratio;
};
struct SurfaceSnapshot {
    SurfaceMetrics metrics;
    SurfaceStamp stamp;
    Viewport viewport;
    script::UiFrame frame;
    std::vector<SurfaceDrawItem> draw;
    std::vector<SurfaceHitBox> hits;
    std::vector<Rect> scroll_clips;
    std::vector<SurfaceScrollRegion> scroll_regions;

    uint32_t hit(Point at) const {
        for (auto i=hits.rbegin();i!=hits.rend();++i)
            if (contains(i->bounds,at.x,at.y)) return i->id;
        return 0;
    }
    bool captures(Point at) const {
        if (hit(at)) return true;
        return std::any_of(scroll_clips.begin(),scroll_clips.end(),
            [&](const Rect& r){return contains(r,at.x,at.y);});
    }
};
enum class PointerPhase { down=0, move=1, up=2, cancel=3 };
enum class PointerResult { ignored=0, consumed=1, stale=2 };
struct SurfacePointer {
    SurfaceStamp stamp;
    uint32_t id{};
    PointerPhase phase{};
    Point position;
};

// Surface-thread-neutral. The platform must serialize all access, never
// retain snapshot() by reference across a platform unlock/publication.
class SurfaceUi {
    using Event=script::UiInputEvent;
    struct Capture {
        uint32_t id{}, region{};
        Point origin, last;
        bool dragging{};
    };
    SurfaceSnapshot snap_;
    InteractionState state_;
    std::optional<Capture> capture_;
    std::deque<Event> pending_;
    std::vector<SurfaceHitBox> next_hits_;
    std::vector<Rect> next_scroll_;
    uint64_t dropped_{};

    bool active() const { return snap_.viewport.scale>0 && !snap_.frame.commands.empty(); }
    bool same_surface(uint64_t generation) const {
        return generation && generation==snap_.metrics.generation;
    }
    bool matching_revision(SurfaceStamp stamp) const {
        return !stamp.revision || stamp.revision==snap_.stamp.revision;
    }
    Layout current_layout() const { return authored_layout(snap_.viewport,snap_.frame,state_); }
    static bool finite(Point p) { return std::isfinite(p.x) && std::isfinite(p.y); }
    static bool dragged(Point origin,Point p,float scale) {
        const Point d{p.x-origin.x,p.y-origin.y};
        const auto threshold=8.f*scale;
        return d.x*d.x+d.y*d.y>=threshold*threshold;
    }
    void revision() {
        if (!++snap_.stamp.revision) ++snap_.stamp.revision;
    }
    void refresh(bool force_mask=false) {
        next_hits_.clear();
        next_scroll_.clear();
        snap_.draw.clear();
        snap_.scroll_regions.clear();
        if (active()) {
            const auto lay=current_layout();
            snap_.draw.reserve(snap_.frame.commands.size());
            next_hits_.reserve(snap_.frame.commands.size());
            for (std::size_t i=0;i<snap_.frame.commands.size();++i) {
                const auto& c=snap_.frame.commands[i];
                const auto p=lay.resolve(authored_placement(c));
                const auto clip=intersection(p.box,p.clip);
                if (!visible(clip)) continue;
                const bool enabled=c.id && !c.disabled;
                snap_.draw.push_back({uint32_t(i),p.box,clip,
                    enabled && state_.hovered==c.id,enabled && state_.pressed==c.id,
                    enabled && state_.focused==c.id});
                if (enabled) next_hits_.push_back({c.id,clip});
            }
            lay.each_scroll_region([&](uint32_t id,Rect clip,Point fraction,Point traveled) {
                next_scroll_.push_back(clip);
                snap_.scroll_regions.push_back({id,clip,fraction,traveled});
            });
        }
        if (force_mask || next_hits_!=snap_.hits || next_scroll_!=snap_.scroll_clips) {
            snap_.hits.swap(next_hits_);
            snap_.scroll_clips.swap(next_scroll_);
            revision();
        }
    }
    void record(uint32_t id,Event::Kind kind) {
        if (!id) return;
        if (pending_.size()==max_pending) {
            ++dropped_;
            pending_.clear();
            // An interrupted gesture must not activate later or survive as
            // a held button. Resynchronize with a cancel, not an activation.
            const auto canceled=state_.pressed;
            state_.pressed=0;
            if (canceled) pending_.push_back({canceled,Event::Kind::cancel});
            else if (kind==Event::Kind::cancel) pending_.push_back({id,kind});
            return;
        }
        pending_.push_back({id,kind});
    }
    void cancel_press() {
        const auto id=state_.pressed;
        state_.pressed=0;
        if (id) record(id,Event::Kind::cancel);
    }
    void reset_transient() {
        pending_.erase(std::remove_if(pending_.begin(),pending_.end(),[](const Event& e){
            return e.kind!=Event::Kind::cancel;
        }),pending_.end());
        cancel_press();
        state_.hovered=state_.focused=0;
        capture_.reset();
    }
    void focus(uint32_t id) {
        if (state_.focused==id) return;
        state_.focused=id;
        record(id,Event::Kind::focus);
    }
    bool reveal(uint32_t id) {
        const auto before=state_.scroll;
        authored_reveal(current_layout(),snap_.frame,id,state_);
        if (state_.scroll==before) return false;
        cancel_press();
        return true;
    }

public:
    static constexpr std::size_t max_pending=32;

    const SurfaceSnapshot& snapshot() const { return snap_; }
    uint64_t dropped_event_batches() const { return dropped_; }

    // Zero size suspends. Actual geometry changes invalidate transient
    // interactions even if the platform does not advance the generation.
    // Never roll back to an older Surface message; same page retains offsets.
    bool set_metrics(SurfaceMetrics metrics) {
        if (metrics.generation<snap_.metrics.generation || metrics==snap_.metrics) return false;
        reset_transient();
        snap_.metrics=metrics;
        snap_.stamp.generation=metrics.generation;
        snap_.viewport=surface_viewport(metrics);
        refresh(true);
        return true;
    }
    void set_frame(const script::UiFrame& frame) {
        if (frame==snap_.frame) return;
        const bool boundary=sync_layout(state_,frame.layout_id) ||
            frame.commands.empty()!=snap_.frame.commands.empty();
        if (boundary) {
            reset_transient();
            if (frame.commands.empty()) state_.scroll.clear();
        }
        snap_.frame=frame;
        refresh(boundary);
        if (capture_ && state_.pressed && snap_.hit(capture_->last)!=state_.pressed) {
            cancel_press();
            refresh();
        }
    }
    void cancel_all(uint64_t generation) {
        if (!same_surface(generation)) return;
        cancel_press();
        capture_.reset();
        state_.hovered=0;
        refresh();
    }

    PointerResult pointer(const SurfacePointer& sample) {
        if (!same_surface(sample.stamp.generation)) return PointerResult::stale;
        const auto at=sample.position;
        if (sample.phase==PointerPhase::down) {
            if (capture_ && capture_->id==sample.id) return PointerResult::consumed;
            if (!matching_revision(sample.stamp)) return PointerResult::stale;
            if (!active() || !finite(at)) return PointerResult::ignored;
            const auto hit=snap_.hit(at);
            const auto region=current_layout().scroll_region_at(at.x,at.y);
            if (!hit && !region) return PointerResult::ignored;
            // The host routes every pointer id separately. Additional UI
            // fingers are consumed but never replace the UI's first finger.
            if (capture_) return PointerResult::consumed;
            capture_=Capture{sample.id,region,at,at,false};
            state_.hovered=state_.pressed=hit;
            if (hit) {
                focus(hit);
                if (state_.pressed) record(hit,Event::Kind::press);
            }
        } else {
            if (!capture_ || capture_->id!=sample.id) return PointerResult::ignored;
            auto& c=*capture_;
            if (sample.phase==PointerPhase::cancel || !finite(at)) {
                cancel_all(sample.stamp.generation);
                return PointerResult::consumed;
            }
            const auto hit=snap_.hit(at);
            const auto scale=snap_.viewport.scale;
            if (sample.phase==PointerPhase::move) {
                if (c.region && (c.dragging || dragged(c.origin,at,scale))) {
                    const auto from=c.dragging?c.last:c.origin;
                    c.dragging=true;
                    cancel_press(); // even at a scroll limit this was not a tap
                    current_layout().scroll_region(c.region,{(from.x-at.x)/scale,(from.y-at.y)/scale},state_);
                    state_.hovered=0;
                } else {
                    if (state_.pressed && state_.pressed!=hit) cancel_press();
                    state_.hovered=hit;
                }
                c.last=at;
            } else if (sample.phase==PointerPhase::up) {
                if (state_.pressed && state_.pressed==hit && !c.dragging &&
                    (!c.region || !dragged(c.origin,at,scale))) {
                    record(state_.pressed,Event::Kind::activate);
                    state_.pressed=0;
                } else cancel_press();
                capture_.reset();
                state_.hovered=0;
            }
        }
        refresh();
        return PointerResult::consumed;
    }
    bool wheel(SurfaceStamp stamp,Point position,Point delta) {
        if (!active() || !same_surface(stamp.generation) || !matching_revision(stamp)) return false;
        if (!current_layout().scroll_at(position.x,position.y,delta,state_)) return false;
        cancel_press();
        state_.hovered=0;
        refresh();
        return true;
    }
    bool move_focus(Direction d) {
        if (!active()) return false;
        const auto items=authored_targets(current_layout(),snap_.frame);
        const auto next=next_focus(items,state_.focused,d);
        if (!next || next==state_.focused) return false;
        focus(next);
        reveal(next);
        refresh();
        return true;
    }
    bool confirm() {
        if (!active() || !state_.focused) return false;
        if (capture_) return true; // do not double-activate with touch release
        const auto items=authored_targets(current_layout(),snap_.frame);
        for (const auto& item:items) {
            if (item.id!=state_.focused || !can_focus(item)) continue;
            if (can_activate(item)) record(item.id,Event::Kind::activate);
            else reveal(item.id); // the first press scrolls; the next may activate
            refresh();
            return true;
        }
        // A dynamically removed focused item must not fall through to an
        // unrelated legacy confirm action on the same authored page.
        if (!snap_.frame.layout_id.empty()) {
            state_.focused=0;
            refresh();
            return true;
        }
        return false;
    }
    std::optional<Event> pop_event() {
        if (pending_.empty()) return {};
        const auto event=pending_.front();
        pending_.pop_front();
        return event;
    }
    bool apply_next(script::RunnerInput& input) {
        const auto event=pop_event();
        if (!event) return false;
        input.ui_event=event;
        if (event->kind==Event::Kind::activate) input.menu_item=event->id;
        else input.menu_item.reset();
        return true;
    }
};

inline uint32_t argb_from_rgba(uint32_t rgba) { return (rgba>>8) | (rgba<<24); }
inline ImageGeometry surface_image_geometry(const SurfaceDrawItem& item,
    const script::UiCommand& command, float image_w,float image_h) {
    const auto crop=command.crop?Rect{command.crop->x,command.crop->y,command.crop->w,command.crop->h}:Rect{0,0,1,1};
    const auto fit=command.fit==script::UiCommand::Fit::stretch?Fit::stretch:
        command.fit==script::UiCommand::Fit::cover?Fit::cover:Fit::contain;
    return image_geometry(item.box,image_w,image_h,crop,fit);
}

} // namespace waterengine::ui