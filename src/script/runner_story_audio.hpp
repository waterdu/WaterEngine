#pragma once
#include "waterengine/audio/story_pcm.hpp"
#include "waterengine/audio/story_program.hpp"
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace waterengine::runner {
struct StoryAudioTrack {
    std::string id;
    std::filesystem::path file;
    waterengine::audio::story::Clip clip;
    std::optional<uint8_t> voice;
    std::vector<waterengine::audio::story_program::GainKey> gain_keys;
};
struct StoryVoiceProgram {
    std::vector<std::string> names;
    std::vector<uint32_t> ends;
    std::vector<waterengine::audio::story_program::VoiceSwitch> switches;
    uint32_t duration{};
    uint8_t default_voice{};
};
struct StoryAudio {
    static constexpr std::size_t track_limit=4, v2_track_limit=8;
    std::vector<StoryAudioTrack> tracks;
    std::optional<StoryVoiceProgram> voice_program;
};
inline bool story_audio_identifier(const std::string& id,std::size_t max) {
    return !id.empty() && id.size()<=max && id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")==std::string::npos;
}
template<class Object,class Integer,class Text,class OptionalFile,class Fail>
StoryAudioTrack parse_story_audio_track(const Object& obj,const std::string& p,uint32_t length,
        const StoryAudio& previous,const Integer& integer,const Text& text,const OptionalFile& optional_file,
        const Fail& fail){
    const auto id=obj.find("id"), f=obj.find("file");
    if(id==obj.end() || f==obj.end())fail(p,"id and file are required");
    StoryAudioTrack t;
    t.id=text(id->second,p+".id");
    if(!story_audio_identifier(t.id,40) ||
       std::any_of(previous.tracks.begin(),previous.tracks.end(),[&](const auto& q){return q.id==t.id;}))
        fail(p+".id","expected unique ASCII stem ID");
    t.file=optional_file(f->second,p+".file");
    t.clip.start_tick=uint32_t(integer(obj,"start_tick",p,0,0,int(length)-1));
    t.clip.trim_tick=uint32_t(integer(obj,"trim_tick",p,0,0,216000));
    const auto max_ticks=length-t.clip.start_tick;
    t.clip.length_tick=uint32_t(integer(obj,"length_ticks",p,int(max_ticks),1,int(max_ticks)));
    t.clip.gain=.01f*integer(obj,"gain_percent",p,75,0,100);
    return t;
}
template<class Value,class Obj,class Fields,class Integer,class Text,class OptionalFile,class Fail>
StoryAudio parse_story_audio(const Value& input,const std::string& path,uint32_t show_length,
                          const Obj& object,const Fields& fields,const Integer& integer,
                          const Text& text,const OptionalFile& optional_file,const Fail& fail){
    StoryAudio out;
    if(!input.is_array()||input.as_array().empty()||input.as_array().size()>StoryAudio::track_limit)
        fail(path,"expected 1..4 authored story audio stems");
    for(const auto& val:input.as_array()){
        const auto p=path+"["+std::to_string(out.tracks.size())+"]";const auto& obj=object(val,p);
        fields(obj,p,{"id","file","start_tick","trim_tick","length_ticks","gain_percent"});
        out.tracks.push_back(parse_story_audio_track(obj,p,show_length,out,integer,text,optional_file,fail));
    }
    return out;
}

template<class Value,class Obj,class Fields,class Integer,class Text,class OptionalFile,class Fail>
StoryAudio parse_story_audio_v2(const Value& input,const std::string& path,uint32_t length,
                             const Obj& object,const Fields& fields,const Integer& integer,
                             const Text& text,const OptionalFile& optional_file,const Fail& fail){
    using namespace waterengine::audio::story_program;
    const auto& src=object(input,path);
    fields(src,path,{"voices","default_voice","sentence_ends","switches","tracks"});
    StoryAudio out;
    StoryVoiceProgram voice;
    voice.duration=length;
    const auto items=[&](const char* name,std::size_t max,bool empty=false) -> const auto& {
        const auto p=path+"."+name;
        const auto q=src.find(name);
        if(q==src.end() || !q->second.is_array() || (!empty&&q->second.as_array().empty()) ||
           q->second.as_array().size()>max)
            fail(p,"expected a bounded authored array");
        return q->second.as_array();
    };
    for(const auto& item:items("voices",max_voices)){
        const auto p=path+".voices["+std::to_string(voice.names.size())+"]";
        const auto s=text(item,p);
        if(!story_audio_identifier(s,32) || std::find(voice.names.begin(),voice.names.end(),s)!=voice.names.end())
            fail(p,"expected a unique voice ID");
        voice.names.push_back(s);
    }
    const auto voice_index=[&](const auto& v,const std::string& p){
        const auto name=text(v,p);
        const auto i=std::find(voice.names.begin(),voice.names.end(),name);
        if(i==voice.names.end())fail(p,"unknown voice ID");
        return uint8_t(i-voice.names.begin());
    };
    if(const auto d=src.find("default_voice");d!=src.end())
        voice.default_voice=voice_index(d->second,path+".default_voice");
    for(const auto& value:items("sentence_ends",max_sentence_edges)){
        const auto p=path+".sentence_ends["+std::to_string(voice.ends.size())+"]";
        if(!value.is_int() || value.as_int()<1 || value.as_int()>length)
            fail(p,"expected an integer tick within the show");
        voice.ends.push_back(uint32_t(value.as_int()));
    }
    if(voice.ends.back()!=length || voice.ends.front()==0 ||
       std::adjacent_find(voice.ends.begin(),voice.ends.end(),std::greater_equal<uint32_t>{})!=voice.ends.end())
        fail(path+".sentence_ends","strictly order boundaries and end at the show duration");
    if(src.contains("switches"))for(const auto& item:items("switches",max_scheduled_switches,true)){
        const auto p=path+".switches["+std::to_string(voice.switches.size())+"]";
        const auto& row=object(item,p);
        fields(row,p,{"tick","voice"});
        const auto v=row.find("voice");
        if(v==row.end() || !row.contains("tick"))fail(p,"tick and voice are required");
        voice.switches.push_back({uint32_t(integer(row,"tick",p,0,1,int(length))),
                                  voice_index(v->second,p+".voice")});
    }
    if(!valid_voice_program(voice.ends,voice.switches,length,unsigned(voice.names.size()),voice.default_voice))
        fail(path+".switches","switch only to a different declared voice at sorted sentence ends; final sentence must end at show duration");
    unsigned voiced_mask=0;
    for(const auto& item:items("tracks",StoryAudio::v2_track_limit)){
        const auto p=path+".tracks["+std::to_string(out.tracks.size())+"]";
        const auto& row=object(item,p);
        fields(row,p,{"id","file","start_tick","trim_tick","length_ticks","gain_percent","voice","gain_keys"});
        auto track=parse_story_audio_track(row,p,length,out,integer,text,optional_file,fail);
        if(const auto v=row.find("voice");v!=row.end()){
            track.voice=voice_index(v->second,p+".voice");
            voiced_mask|=1u<<*track.voice;
        }
        if(const auto g=row.find("gain_keys");g!=row.end()){
            const auto q=p+".gain_keys";
            if(!g->second.is_array() || g->second.as_array().empty() || g->second.as_array().size()>max_gain_keys)
                fail(q,"expected 1..24 gain keys");
            for(const auto& item:g->second.as_array()){
                const auto k=q+"["+std::to_string(track.gain_keys.size())+"]";
                const auto& entry=object(item,k);
                fields(entry,k,{"tick","gain_percent"});
                if(!entry.contains("tick") || !entry.contains("gain_percent"))fail(k,"tick and gain_percent are required");
                track.gain_keys.push_back({uint32_t(integer(entry,"tick",k,0,0,int(length))),
                                          uint16_t(integer(entry,"gain_percent",k,0,0,200))});
            }
            if(!valid_gain_curve(track.gain_keys,length))
                fail(q,"start at zero, end at duration and strictly order gain keys");
        }
        out.tracks.push_back(std::move(track));
    }
    if(voice.names.size()>1 && voiced_mask!=(1u<<voice.names.size())-1u)
        fail(path+".tracks","supply at least one stem per declared voice");
    out.voice_program=std::move(voice);
    return out;
}
} // namespace waterengine::runner
