#include "desktop_render_budget.hpp"
#include <cstdlib>
#include <iostream>
using desktop::DesktopRenderBudget;
static void check(bool x,const char* why) {
    if (!x) { std::cerr << why << '\n'; std::exit(1); }
}
int main() {
    DesktopRenderBudget b;
    b.reset(73,98,10000,999);
    uint32_t f=999;
    for(int i=0;i<99;++i) check(!b.observe(++f,-2),"pending timing");
    check(!b.observe(f,-1) && !b.observe(999,80'000'000),"ignore invalid or stale");
    check(b.scale()==98,"unsupported timing stays at high");
    auto feed=[&](int n,int us) {
        for(int i=0;i<n;++i)
            if(auto d=b.observe(++f,1000LL*us)) { b.restart_window(f+3);return d->scale; }
        return 0;
    };
    check(feed(22,20000)==0 && feed(12,20000)==88,"sustained overload lowers after warmup");
    check(!b.observe(f+2,80000000),"queued old epoch");
    check(feed(45,16000)==78 && feed(45,16000)==73,"respects custom floor");
    check(feed(220,11000)==0,"no bounce under constant overload");
    b.restart_window(f);
    check(feed(58,6000)==0 && feed(30,6000)==78,"raise after long headroom");
    check(feed(80,6000)==83 && feed(80,6000)==88 && feed(80,6000)==93 && feed(80,6000)==98,"returns to max");
    b.reset(60,100,14000,++f);
    check(feed(120,12000)==0 && b.scale()==100,"normal steady load stays native");
    check(feed(40,16500)==95,"moderate sustained pressure lowers one gear");
    check(feed(96,10500)==100,"stable headroom raises");
    check(feed(45,16500)==95,"raised gear can fail at resumed load");
    check(feed(240,10500)==0 && b.scale()==95,"no blind retrial at previously failing estimate");
    check(feed(96,6900)==100,"a failed gear is retried after substantial headroom");
    for(int i=0;i<220;++i) check(!b.observe(++f,i%13==0?46'000'000:11'800'000),"isolated spikes ignored");
    b.reset(64,95,10500,++f);
    check(feed(150,6000)==0 && b.scale()==95,"resize/new scene starts at new cap");

    // The native resolution remains intact until two sustained SSR steps.
    using desktop::budget_ssr_rays;
    static_assert(budget_ssr_rays(500,0).distance_cm==500 && budget_ssr_rays(500,0).stride_px==2.f);
    static_assert(budget_ssr_rays(500,1).distance_cm==300 && budget_ssr_rays(500,1).stride_px==3.f);
    static_assert(budget_ssr_rays(500,2).distance_cm==150 && budget_ssr_rays(500,2).stride_px==4.f);
    static_assert(budget_ssr_rays(20,1).distance_cm==20 && budget_ssr_rays(20,2).distance_cm==20);
    b.reset(85,100,10000,++f,true);
    auto next=[&](int n,int us) {
        for(int i=0;i<n;++i)
            if(auto d=b.observe(++f,1000LL*us)) { b.restart_window(f+3); return *d; }
        return DesktopRenderBudget::Decision{};
    };
    check(next(24,14200).scale==0,"SSR does not jump at first short burst");
    auto d=next(15,14200);
    check(d.reflection_changed && d.down && d.reflection_tier==1 && d.scale==100,"balanced rays first");
    d=next(45,14200);
    check(d.reflection_changed && d.down && d.reflection_tier==2 && d.scale==100,"short rays before scaling");
    d=next(45,14200);
    check(!d.reflection_changed && d.scale==90 && d.reflection_tier==2,"only then lower 3D scale");
    d=next(88,6000);
    check(!d.reflection_changed && d.scale==95,"restore spatial detail before ray effort");
    d=next(88,6000);
    check(!d.reflection_changed && d.scale==100,"complete scale recovery before SSR");
    d=next(88,6500);
    check(d.reflection_changed && !d.down && d.reflection_tier==1,"restore intermediate SSR");
    d=next(45,14200);
    check(d.reflection_changed && d.reflection_tier==2,"failed restored SSR is rolled back");
    check(next(240,6500).scale==0 && b.reflection_tier()==2,"avoid oscillating across failed SSR gear");
    d=next(96,5200);
    check(d.reflection_changed && d.reflection_tier==1,"renew after real extra headroom");
    d=next(96,5200);
    check(d.reflection_changed && d.reflection_tier==0,"full quality on recovered budget");
    b.reset(90,100,10000,++f,false);
    check(next(45,15500).scale==90 && b.reflection_tier()==0,"SSR off: exact original GPU scaling order");
    b.reset(90,100,10000,++f,true);
    for(int i=0;i<70;++i) check(!b.observe(++f,0),"no GPU data: don't adjust");
    check(b.scale()==100 && b.reflection_tier()==0,"reset and no data retain original optics");
}
