#pragma once
#include <algorithm>
#include <cstddef>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace waterengine::ui::editorial {
constexpr uint32_t max_tick=216000, ref_w=1280, ref_h=720;
constexpr std::array<uint8_t,3> title_em{63,123,72};
constexpr uint8_t max_title_cards=24, max_verses=96, max_chapters=16;
// Scene ticks are always authoritative. A hold/pause or an explicit seek has
// no hidden cursor or elapsed-time dependency in the title/card condition.
struct Interval {uint32_t begin{}, end{};};
constexpr bool valid(Interval w) noexcept {return w.begin<w.end&&w.end<=max_tick;}
constexpr bool contains(Interval w,uint32_t t) noexcept {return t>=w.begin&&t<w.end;}
enum class Locale : uint8_t {both, chinese, english, off};
struct Sprite {uint16_t x{},y{},w{},h{};};
struct Card {
    Interval ticks;
    std::array<std::string_view,3> lines{};
    uint16_t step=8,fade_in=17,fade_out=22;
    uint8_t safe_percent=5;
};
struct Verse {Interval ticks;std::string_view zh,en;};
struct Chapter {uint16_t id{};uint32_t time{};std::optional<uint32_t> details;};
struct Scalar {uint32_t value{};uint8_t bytes{};};
inline std::optional<Scalar> scalar(std::string_view s) noexcept {
    if(s.empty())return {};
    const auto a=uint8_t(s[0]);
    uint8_t count=0;
    uint32_t cp=0,min=0;
    if(a<=0x7f)return (a>=0x20&&a!=0x7f)?std::optional(Scalar{a,1}):std::nullopt;
    if(a>=0xc2&&a<=0xdf){count=2;cp=a&31u;min=0x80;}
    else if(a>=0xe0&&a<=0xef){count=3;cp=a&15u;min=0x800;}
    else if(a>=0xf0&&a<=0xf4){count=4;cp=a&7u;min=0x10000;}
    else return {};
    if(s.size()<count)return {};
    for(unsigned i=1;i<count;++i){
        const auto b=uint8_t(s[i]);if((b&0xc0)!=0x80)return {};
        cp=(cp<<6)|(b&63);
    }
    if(cp<min||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff)||cp<=0x9fu) return {};
    return Scalar{cp,count};
}
constexpr bool follow(uint32_t cp) noexcept {
    return (cp>=0x300&&cp<=0x36f)||(cp>=0xfe00&&cp<=0xfe0f)||(cp>=0xe0100&&cp<=0xe01ef);
}
struct TextShape {uint16_t chars{},width_em_quarters{};uint16_t bytes{};};
inline std::optional<TextShape> measure(std::string_view text,size_t max_bytes=384)noexcept{
    if(text.empty()||text.size()>max_bytes||text.size()>65535)return {};
    TextShape r;
    r.bytes=uint16_t(text.size());
    while(!text.empty()){
        const auto q=scalar(text);if(!q)return {};
        const auto cp=q->value;
        if(follow(cp)&&!r.chars)return {};
        if(!follow(cp)){
            // Conservative planning width; actual PNG and native text have their own fit checks.
            ++r.chars;
            r.width_em_quarters+=uint16_t(cp>=0x2e80?4:(cp==32?2:3));
        }
        text.remove_prefix(q->bytes);
    }
    return r;
}
inline std::string_view prefix(std::string_view text,unsigned chars)noexcept{
    size_t n=0,at=0;
    for(;at<text.size();){
        const auto q=scalar(text.substr(at));if(!q)return {};
        if(!follow(q->value)&&++n>chars)break;
        at+=q->bytes;
    }
    return text.substr(0,at);
}
constexpr float amp(uint32_t n,uint32_t span)noexcept{
    if(!span)return 1.f;
    const auto t=std::clamp(float(n)/float(span),0.f,1.f);
    return t*t*(3.f-2.f*t);
}
inline bool valid(const Card& c)noexcept{
    if(!valid(c.ticks)||c.safe_percent<4||c.safe_percent>10||!c.step||c.step>40||
       c.fade_in>80||c.fade_out>120||c.fade_out>=c.ticks.end-c.ticks.begin)return false;
    unsigned total=0;
    for(unsigned i=0;i<3;++i){
        const auto txt=measure(c.lines[i],92);
        if(!txt||txt->width_em_quarters*unsigned(title_em[i])>4*630u)return false;
        total+=txt->chars;
    }
    return (total-1u)*c.step+c.fade_out<c.ticks.end-c.ticks.begin;
}
struct Sample {
    std::array<std::string_view,3> prefix{};
    uint16_t visible{};
    float opacity{},reveal_shift{};
};
inline std::optional<Sample> title(const Card& c,uint32_t tick)noexcept {
    if(!valid(c)||!contains(c.ticks,tick))return {};
    Sample out;
    const auto t=tick-c.ticks.begin;
    const auto rest=c.ticks.end-tick;
    unsigned n=1+t/c.step;
    out.opacity=amp(t,c.fade_in)*amp(rest,c.fade_out);
    out.reveal_shift=(1-amp(t,c.fade_in))*16.f;
    for(size_t i=0;i<3;++i){
        const auto len=measure(c.lines[i])->chars;
        const auto shown=std::min(n,unsigned(len));
        out.prefix[i]=prefix(c.lines[i],shown);
        n-=shown;out.visible+=uint16_t(shown);
    }
    return out;
}
constexpr bool fits(Sprite r,unsigned width,unsigned height,unsigned percentage)noexcept{
    if(!width||!height||percentage>15||!r.w||!r.h)return false;
    const auto side=(width*percentage+99u)/100u,top=(height*percentage+99u)/100u;
    return r.x>=side&&r.y>=top&&unsigned(r.x)+r.w<=width-side&&unsigned(r.y)+r.h<=height-top;
}
constexpr bool valid_chapters(std::span<const Chapter> chapters,uint32_t film_end) noexcept {
    if(film_end>max_tick||film_end<1||chapters.empty()||chapters.size()>max_chapters)return false;
    for(size_t i=0;i<chapters.size();++i){
        const auto x=chapters[i];
        if(!x.id||x.time>=film_end||(i&&x.time<=chapters[i-1].time)||(x.details&&(*x.details<x.time||*x.details>=film_end)))return false;
        for(size_t k=0;k<i;++k)if(chapters[k].id==x.id)return false;
    }
    return true;
}
constexpr std::optional<uint32_t> chapter_seek(std::span<const Chapter> list,uint16_t id,bool detail)noexcept {
    for(auto x:list)if(x.id==id)return detail&&x.details?*x.details:x.time;
    return {};
}
inline bool valid_verses(std::span<const Verse> verses,uint32_t film_end)noexcept {
    if(verses.size()>max_verses||film_end>max_tick)return false;
    uint32_t previous=0;
    for(auto row:verses){
        if(!valid(row.ticks)||row.ticks.end>film_end||row.ticks.begin<previous||
           !measure(row.zh,180)||!measure(row.en,250))return false;
        previous=row.ticks.end;
    }
    return true;
}
inline std::array<std::string_view,2> subtitle(std::span<const Verse> list,uint32_t tick,Locale mode)noexcept{
    if(mode==Locale::off)return {};
    for(auto a:list){
        if(tick<a.ticks.begin)return {};
        if(contains(a.ticks,tick))return {mode==Locale::english?std::string_view{}:a.zh,
                                         mode==Locale::chinese?std::string_view{}:a.en};
    }
    return {};
}
} // namespace waterengine::ui::editorial
