#include "waterengine/ui/frame_layout.hpp"
#include "ui_surface_cases.hpp"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>

using namespace waterengine::ui;
bool eq(float a,float b) {return std::abs(a-b)<.02f;}

int main() {
    const auto hd=viewport(1280,720), wide=viewport(2560,1080,{70,26,40,30});
    const auto portrait=viewport(720,1280,{18,44,20,70});
    const auto left=bounds(hd,{36,44,128,86});
    const auto widepin=bounds(wide,{-12,-20,82,86},{1,1},{1,1},Space::safe);
    const auto tallpin=bounds(portrait,{12,8,82,86},{0,0},{0,0},Space::safe);
    if(!eq(left.x,36)||!eq(left.y,44)||!eq(widepin.x,2379)||!eq(widepin.y,891) ||
       !eq(tallpin.x,24.75f)||!eq(tallpin.y,48.5f)||!eq(wide.design.x,320))return 1;
    if(!contains(wide.safe,80,28)||contains(wide.safe,40,28))return 2;
    const auto letterbox=image_geometry({10,20,80,100},200,100,{0,0,1,1},Fit::contain);
    const auto cropped=image_geometry({10,20,80,100},200,100,{.25f,.25f,.5f,.5f},Fit::cover);
    const auto atlas=image_geometry({10,20,80,100},200,100,{.25f,0,.5f,1},Fit::stretch);
    if(!eq(letterbox.destination.y,50)||!eq(letterbox.destination.h,40)||
       !eq(cropped.source.x,80)||!eq(cropped.source.w,40)||!eq(cropped.source.y,25)||
       !eq(atlas.source.x,50)||!eq(atlas.destination.w,80))return 3;
    const std::array<Target,6> targets {{
        {1,{10,10,70,30},true},{2,{95,10,75,30},true},{3,{10,65,70,30},true},
        {4,{0,0,200,100},false},{5,{200,100,0,40},true},{6,{30,20,20,20},false},
    }};
    if(hit(targets,30,20)!=6||hit(targets,199,99)!=4||hit(targets,200,100)!=0||
       next_focus(targets,1,Direction::right)!=2||next_focus(targets,1,Direction::down)!=3||
       next_focus(targets,3,Direction::next)!=1||next_focus(targets,1,Direction::previous)!=3||
       next_focus(targets,2,Direction::right)!=2||next_focus(targets,0,Direction::next)!=1) return 4;
    const auto clipped=intersection({12,12,50,50},{20,30,110,12});
    if(!eq(clipped.x,20)||!eq(clipped.y,30)||!eq(clipped.w,42)||!eq(clipped.h,12))return 5;
    const std::array<Region,2> nested{{
        {1,{{100,100,200,150},{},{},Space::design,0},{200,470}},
        {2,{{20,60,140,100},{},{},Space::design,1},{140,260}},
    }};
    const Placement later{{5,205,120,30},{},{},Space::design,2};
    const Placement permanently_hidden{{-250,5,120,30},{},{},Space::design,2};
    InteractionState state;
    if (!sync_layout(state,"settings") || sync_layout(state,"settings")) return 6;
    Layout initial(hd,nested,state);
    const auto initial_item=initial.resolve(later);
    const auto initial_visible=intersection(initial_item.box,initial_item.clip);
    if (visible(initial_visible)||!eq(initial_item.clip.y,160)||!eq(initial_item.clip.h,90)||
        !initial.reveal(later)||initial.reveal(permanently_hidden,&state)||!state.scroll.empty()) return 7;
    if (!initial.reveal(later,&state)||!eq(state.scroll.at(2).y,135)||!eq(state.scroll.at(1).y,10)) return 8;
    const auto after_reveal=Layout(hd,nested,state).resolve(later);
    if (!contains(intersection(after_reveal.box,after_reveal.clip),130,249)||
         contains(intersection(after_reveal.box,after_reveal.clip),130,250)) return 9;
    state.scroll.clear();
    if (initial.scroll_at(130,250,{0,180},state)||!initial.scroll_at(130,180,{0,180},state)||
        !eq(state.scroll.at(2).y,160)||!eq(state.scroll.at(1).y,20)) return 10;
    const auto after_scroll=Layout(hd,nested,state).resolve(later);
    if(!eq(after_scroll.box.y,185)||!Layout(hd,nested,state).scroll_at(130,180,{0,-5},state)) return 11;

    const std::array<Region,1> safe_regions{{ {7,{{0,-25,190,120},{},{},Space::safe,0},{190,300}} }};
    const Placement safe_label{{0,136,120,48},{},{},Space::design,7};
    const auto safe_root=Layout(portrait,safe_regions,{});
    if(safe_root.resolve(safe_label).clip.y!=portrait.safe.y ||
       !safe_root.reveal(safe_label,&state)||!eq(state.scroll.at(7).y,64)||
       !sync_layout(state,"dialogue")||!state.scroll.empty()) return 12;

    // Same adapter will be available to Android: hidden buttons appear in
    // focus order, but do not hit or activate until focused and revealed.
    waterengine::script::UiFrame frame;
    frame.layout_id="fixture";
    waterengine::script::UiRegion root;
    root.id=7;root.x=20;root.y=20;root.w=150;root.h=90;root.content_w=150;root.content_h=350;
    frame.regions.push_back(root);
    waterengine::script::UiCommand command;
    command.kind=waterengine::script::UiCommand::Kind::button;command.id=1;command.region=7;
    command.x=4;command.y=5;command.w=130;command.h=60;command.focus=true;
    frame.commands.push_back(command);
    command.id=2;command.y=180;frame.commands.push_back(command);
    command.id=3;command.y=290;command.disabled=true;frame.commands.push_back(command);
    if(!sync_layout(state,frame.layout_id)) return 13;
    const auto hidden=authored_layout(hd,frame,state);
    const auto rows=authored_targets(hidden,frame);
    if(rows.size()!=2||!can_activate(rows[0])||!can_focus(rows[1])||can_activate(rows[1])||
       next_focus(rows,1,Direction::down)!=2||authored_hit(hidden,frame,30,205)!=0||
       !authored_reveal(hidden,frame,2,state)) return 14;
    const auto revealed=authored_layout(hd,frame,state);
    if(authored_hit(revealed,frame,30,100)!=2||authored_hit(revealed,frame,30,110)!=0||
       !can_activate(authored_targets(revealed,frame)[1])) return 15;
    const auto ultra=authored_layout(wide,frame,state);
    const auto picked=ultra.resolve(authored_placement(frame.commands[1]));
    if(authored_hit(ultra,frame,picked.box.x+10,picked.box.y+10)!=2||
       authored_hit(ultra,frame,picked.box.x+10,picked.clip.y+picked.clip.h)!=0) return 16;

    std::cout << "CANVAS_SCROLL_OK nested_clip scroll_bubble reveal_clipped_focus hidden_activation layout_reset safe_portrait ultrawide\n";
    std::cout << "CANVAS_GEOMETRY_OK 16:9 ultrawide portrait anchors canvas_clip contain cover stretch focus\n";
    const Rect track{40,60,400,26};
    const auto left_fill=progress_clip(track,.25f);
    const auto right_fill=progress_clip(track,.25f,true);
    if (left_fill!=Rect{40,60,100,26} || right_fill!=Rect{340,60,100,26} ||
        progress_clip(track,2.f,true)!=track || progress_clip(track,0).w!=0 ||
        progress_clip(track,std::numeric_limits<float>::quiet_NaN()).w!=0 ||
        intersection(right_fill,{380,60,70,26})!=Rect{380,60,60,26}) return 17;
    std::cout << "CANVAS_PROGRESS_OK forward reverse clamped fixed_track nested_clip\n";
    const auto native_wide=viewport(1920,720,{10,26,30,22},ScaleMode::balanced);
    const auto standard=viewport(1280,720,{},ScaleMode::balanced);
    const auto native_aspect=viewport(1456,894,{},ScaleMode::balanced);
    const auto fit_wide=viewport(1920,720);
    const auto safe_bar=bounds(native_wide,{-280,-64,560,32.f*2.f/3.f},{.5f,1},{0,.5f},Space::safe);
    if (!eq(native_wide.scale,std::sqrt(1.5f)) || standard.scale!=1.f ||
        !eq(native_aspect.scale,1.1884f) || fit_wide.scale!=1.f ||
        !eq(safe_bar.x+safe_bar.w*.5f,950) || !eq(safe_bar.w,560.f*std::sqrt(1.5f)) ||
        !eq(safe_bar.y+safe_bar.h*.5f,698.f-64.f*std::sqrt(1.5f))) return 18;
    const auto wide_band=clip_for(native_wide,Space::design);
    const auto map_back=to_reference(native_wide,960,360);
    if (native_wide.design.y>=0 || wide_band.y!=0 || wide_band.h!=720 ||
        contains(wide_band,960,720) || !eq(map_back.x,640) || !eq(map_back.y,360)) return 19;
    std::cout << "CANVAS_BALANCED_OK standard=1 widescreen=1.224745 historical_aspect=1.1884 safe_anchor viewport_clip inverse_projection\n";
    // Verify the authored frame DTO actually feeds the shared transform.
    // In the wide frame y=0 is midway through the backed design region's
    // leading controls; visual clipping, hit and focus must agree on it.
    waterengine::script::UiFrame adaptive;
    adaptive.scale_mode=waterengine::script::UiFrame::ScaleMode::balanced;
    waterengine::script::UiCommand high;
    high.kind=waterengine::script::UiCommand::Kind::button;
    high.id=4;high.x=60;high.y=64;high.w=120;high.h=50;high.focus=true;
    adaptive.commands.push_back(high);
    high.id=5;high.y=5;
    adaptive.commands.push_back(high); // entirely outside the framebuffer
    const auto actual=authored_viewport(1920,720,adaptive.scale_mode,{10,26,30,22});
    const auto balanced=authored_layout(actual,adaptive,{});
    const auto usable=authored_targets(balanced,adaptive);
    const auto top=balanced.resolve(authored_placement(adaptive.commands[0]));
    if (usable.size()!=1 || !eq(usable[0].bounds.y,0) || !can_activate(usable[0]) ||
        authored_hit(balanced,adaptive,top.box.x+5,2)!=4 ||
        authored_hit(balanced,adaptive,top.box.x+5,-1)!=0 ||
        !eq(to_reference(actual,top.box.x,top.box.y).y,64)) return 20;
    adaptive.scale_mode=waterengine::script::UiFrame::ScaleMode::fit;
    const auto old=authored_layout(authored_viewport(1920,720,adaptive.scale_mode),adaptive,{});
    if (authored_targets(old,adaptive).size()!=2 ||
        authored_hit(old,adaptive,top.box.x+5,2)!=0) return 21;
    const auto taller=authored_viewport(720,1280,waterengine::script::UiFrame::ScaleMode::balanced,{24,42,28,64});
    const auto portrait_band=clip_for(taller,Space::design);
    if (taller.design.x>=0 || !eq(portrait_band.w,720) ||
        !eq(bounds(taller,{0,-12,50,20},{.5f,1},{.5f,1},Space::safe).x+25*taller.scale,358)) return 22;
    std::cout << "CANVAS_BALANCED_AUTHORED_OK shared_dto target_clip no_phantom_focus portrait_safe\n";
    waterengine::script::UiFrame fullscreen;
    auto scrim=high;
    scrim.kind=waterengine::script::UiCommand::Kind::rect;
    scrim.space=waterengine::script::UiCommand::Space::viewport;
    scrim.id=250;scrim.x=0;scrim.y=0;scrim.w=1280;scrim.h=720;scrim.focus=false;
    fullscreen.commands={scrim};
    for (const auto& viewport:{actual,taller,authored_viewport(1679,731,fullscreen.scale_mode,{17,31,23,52})}) {
        const auto layout=authored_layout(viewport,fullscreen,{});
        const auto resolved=layout.resolve(authored_placement(scrim));
        const auto targets=authored_targets(layout,fullscreen);
        const auto& pixels=viewport.framebuffer;
        if (resolved.box!=pixels || resolved.clip!=pixels || targets.size()!=1 ||
            targets[0].bounds!=pixels || authored_hit(layout,fullscreen,0,0)!=250 ||
            authored_hit(layout,fullscreen,pixels.w-.25f,pixels.h-.25f)!=250 ||
            authored_hit(layout,fullscreen,pixels.w,pixels.h-1)!=0 ||
            authored_hit(layout,fullscreen,-.25f,0)!=0 || can_focus(targets[0])) return 23;
        const Rect quarter=bounds(viewport,{320,180,640,360},{1,1},{1,1},Space::viewport);
        if (!eq(quarter.x,pixels.w*.25f) || !eq(quarter.y,pixels.h*.25f) ||
            !eq(quarter.w,pixels.w*.5f) || !eq(quarter.h,pixels.h*.5f)) return 24;
    }
    std::cout << "CANVAS_VIEWPORT_RECT_OK root_fill ignores_safe_insets both_axes half_open no_focus\n";
    const auto surface=ui_surface_cases::run();
    if (surface) { std::cerr << "SURFACE_UI_CASE_FAILED " << surface << '\n'; return 32+surface; }
}
