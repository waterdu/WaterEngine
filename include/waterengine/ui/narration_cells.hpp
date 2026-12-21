#pragma once
#include <algorithm>
#include <cstdint>
#include <string_view>
#include <span>
#include <vector>

namespace waterengine::ui::narration {

struct TextCell { int begin{},length{}; bool hard_break{}; };
struct Decoder { uint32_t cp{}; std::size_t length=1; };
inline Decoder next(std::wstring_view s,std::size_t index){
    const uint32_t lead=uint32_t(s[index]);
    if constexpr(sizeof(wchar_t)==2){
        if(lead>=0xd800u && lead<=0xdbffu && index+1<s.size()){
            const auto tail=uint32_t(s[index+1]);
            if(tail>=0xdc00u&&tail<=0xdfffu)
                return {0x10000u+((lead-0xd800u)<<10)+(tail-0xdc00u),2};
        }
    }
    return {lead,1};
}
inline bool extensions(uint32_t cp){
    return (cp>=0x0300&&cp<=0x036f)||(cp>=0x1ab0&&cp<=0x1aff)||
           (cp>=0x1dc0&&cp<=0x1dff)||(cp>=0x20d0&&cp<=0x20ff)||
           (cp>=0xfe00&&cp<=0xfe0f)||(cp>=0xfe20&&cp<=0xfe2f)||
           (cp>=0x1f3fb&&cp<=0x1f3ff)||(cp>=0xe0100&&cp<=0xe01ef);
}
inline bool regional(uint32_t cp){return cp>=0x1f1e6&&cp<=0x1f1ff;}
inline std::vector<TextCell> cells(std::wstring_view text,std::size_t limit){
    std::vector<TextCell> out;
    out.reserve(std::min(text.size(),limit));
    for(std::size_t pos=0;pos<text.size()&&out.size()<limit;){
        const auto start=pos;
        const auto d=next(text,pos);pos+=d.length;
        const bool line_break=d.cp==0x0d||d.cp==0x0a;
        if(line_break){
            if(d.cp==0x0d&&pos<text.size()&&text[pos]==L'\n')++pos;
            out.push_back({int(start),int(pos-start),true});continue;
        }
        bool join=false,flag=regional(d.cp);
        while(pos<text.size()){
            const auto tail=next(text,pos);
            if(tail.cp==0x0d||tail.cp==0x0a)break;
            if(tail.cp==0x200d){join=true;pos+=tail.length;continue;}
            if(join){join=false;flag=false;pos+=tail.length;continue;}
            if(extensions(tail.cp)){pos+=tail.length;continue;}
            if(flag&&regional(tail.cp)){flag=false;pos+=tail.length;continue;}
            break;
        }
        out.push_back({int(start),int(pos-start),false});
    }
    return out;
}
inline int first_code_units(std::span<const TextCell> text,int count){
    if(count<=0)return 0;
    int units=0,visible=0;
    for(const auto& c:text){
        if(!c.hard_break && visible++>=count)break;
        units=c.begin+c.length;
    }
    return units;
}

struct VerticalCell {TextCell text; int column{},row{};bool highlighted=false;};
inline std::vector<VerticalCell> columns(std::span<const TextCell> input,int rows,int cols,int accent){
    std::vector<VerticalCell> out;
    if(rows<=0||cols<=0)return out;
    int row=0,col=0,visible=0;
    for(const auto& cell:input){
        if(cell.hard_break){++col;row=0;continue;}
        if(row==rows){++col;row=0;}
        if(col>=cols)break;
        out.push_back({cell,col,row++,visible++<accent});
    }
    return out;
}
} // namespace waterengine::ui::narration
