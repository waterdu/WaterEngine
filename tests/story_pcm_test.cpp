#include "waterengine/audio/story_pcm.hpp"
#include "../src/desktop/story_pcm_reader.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include <cmath>
#include <chrono>
#include <thread>
#include <filesystem>
#include <fstream>
#include <vector>
#include <sstream>
#include <string>
using namespace waterengine::audio::story;
static void append16(std::string& out,unsigned v){for(int k=0;k<2;++k)out.push_back(char(v>>(8*k)));}
static void append32(std::string& out,unsigned v){for(int k=0;k<4;++k)out.push_back(char(v>>(8*k)));}
static std::string wav(int channels=2,int rate=48000){
    std::string s="WAVEJUNK";append32(s,1);s.push_back('x');s.push_back(0);
    s+="fmt ";append32(s,16);append16(s,1);append16(s,channels);append32(s,rate);
    append32(s,rate*channels*2u);append16(s,channels*2u);append16(s,16);
    s+="data";append32(s,8);append16(s,13107);append16(s,13107);append16(s,0);append16(s,32768);
    std::string head="RIFF";append32(head,unsigned(s.size()));return head+s;
}
static int16_t analytic(uint32_t frame,float hz){
    constexpr double tau=6.28318530717958647692;
    const double t=double(frame)/sample_rate, sec=frame/sample_rate;
    return int16_t(std::lround(32767.*(.22*std::sin(hz*tau*t)+.031*std::cos((hz+43.+sec*.25)*tau*t))));
}
static void make(const std::filesystem::path& fn,int ch,uint32_t duration,uint32_t begin,float hz){
    const uint32_t n=duration*sample_rate,bytes=n*ch*2u,tail=begin*sample_rate;
    std::string header="RIFF";append32(header,36u+bytes);header+="WAVEfmt ";append32(header,16);
    append16(header,1);append16(header,ch);append32(header,sample_rate);append32(header,sample_rate*ch*2u);
    append16(header,ch*2u);append16(header,16);header+="data";append32(header,bytes);
    std::ofstream file(fn,std::ios::binary|std::ios::trunc);
    assert(file.write(header.data(),header.size()));assert(file.seekp(44u+uint64_t(tail)*2u*ch));
    std::string buffer;buffer.reserve(sample_rate*ch*2u);
    for(uint32_t j=tail;j<n;++j){
        const auto v=uint16_t(analytic(j,hz));for(int k=0;k<ch;++k)append16(buffer,v);
        if((j+1u)%sample_rate==0){assert(file.write(buffer.data(),buffer.size()));buffer.clear();}
    }
}
static void make_proof(const std::filesystem::path& dir){
    std::filesystem::create_directories(dir);
    make(dir/"a-132-second-pcm.wav",1,132,128,437.f);
    make(dir/"b-132-second-pcm.wav",2,132,128,619.f);
    make(dir/"legacy-layer.wav",1,1,0,997.f);
}
static double match_block(const std::vector<float>& wave,uint32_t step,uint32_t tick){
    // Compare the decoded real replay with the two known source stems. The
    // normalized dot product ignores global mix gain but not note phase/seek.
    double xx=0.,yy=0.,xy=0.;
    for(uint32_t i=250;i<800;++i){
        const auto pos=tick*800u+i;
        const auto at=pos+7730u*800u;
        const float a=.65f*float(analytic(at,437.f))/32768.f;
        const float b=tick>=12 ? .55f*float(analytic(pos+(7740u-12u)*800u,619.f))/32768.f:0.f;
        const double e=a+b,v=wave[step*800u+i];
        xx+=e*e;yy+=v*v;xy+=e*v;
    }
    return xy/std::sqrt(xx*yy);
}
static void verify_proof(const std::filesystem::path& wav){
    std::ifstream file(wav,std::ios::binary);const auto meta=probe(file,std::filesystem::file_size(wav));
    assert(meta&&meta->channels==1&&meta->frames==80000u);
    file.seekg(meta->byte_offset);
    std::vector<float> pcm;pcm.reserve(meta->frames);std::array<unsigned char,2> s{};
    for(uint32_t i=0;i<meta->frames;++i){assert(read_exact(file,s.data(),2));pcm.push_back(decode_mono(s.data(),1));}
    double worst=1.;float largest_peak=0.f;
    for(const auto& v:pcm)largest_peak=std::max(largest_peak,std::abs(v));
    for(const auto [step,tick]:std::array<std::pair<uint32_t,uint32_t>,6>{
          {{3,3},{25,25},{30,123},{40,133},{57,17},{65,155}}}){
        const auto state=match_block(pcm,step,tick);
        std::printf("story_clock_capture step=%u tick=%u correlation=%0.6f\n",step,tick,state);
        assert(state>.97);worst=std::min(worst,state);
    }
    // The last raw sample before jumping may be nonzero, but the first new
    // sample must use a zero ramp. Repeated paused ticks then stay silent.
    assert(std::abs(pcm[30*800])<.00005f&&std::abs(pcm[57*800])<.00005f);
    for(std::size_t i=58u*800u;i<65u*800u;++i)assert(pcm[i]==0.f);
    assert(largest_peak>.07f&&largest_peak<.75f);
    std::printf("W9_LIVE_RUNNER_REPLAY aligned_6=1 worst=%0.6f peak=%0.6f holds_silent=1\n",worst,double(largest_peak));
}
static void check_async(const std::filesystem::path& path){
    using namespace std::chrono;
    using Reader=desktop::StoryPcmReader;
    Reader reader(path,false);
    assert(reader.available() && reader.frames()==132u*48000u);
    std::array<float,800> pcm{};
    for(const auto t:std::array<uint32_t,4>{131u*48000u,128u*48000u,130u*48000u+26u,129u*48000u+77u}){
        auto now=steady_clock::now();
        auto got=reader.read(t,pcm);
        assert(got.status==Reader::Availability::waiting && got.count==0);
        do {
            std::this_thread::sleep_for(milliseconds(1));
            got=reader.read(t,pcm);
        }while(got.status==Reader::Availability::waiting && steady_clock::now()-now<milliseconds(450));
        assert(got.status==Reader::Availability::ready && got.count==pcm.size());
        for(uint32_t j=0;j<pcm.size();++j)
            assert(pcm[j]==float(analytic(t+j,437.f))/32768.f);
        std::printf("story_background_seek sample=%u io_us=%lld exact=1\\n",
            t,static_cast<long long>(duration_cast<microseconds>(steady_clock::now()-now).count()));
    }
    Reader invalid(path.parent_path()/"missing-optional-track.wav",false);
    assert(!invalid.available() && invalid.read(0,pcm).count==0);
    std::printf("W9_STORY_BACKGROUND_CACHE_OK source_ms=132000 seeks=4\\n");
}
int main(int argc,char** argv){
    if(argc==3&&std::string(argv[1])=="--make"){make_proof(argv[2]);return 0;}
    if(argc==3&&std::string(argv[1])=="--proof"){verify_proof(argv[2]);return 0;}
    if(argc==3&&std::string(argv[1])=="--async"){check_async(argv[2]);return 0;}

    auto v=wav();std::istringstream in(v);
    auto d=probe(in,v.size());assert(d&&d->channels==2&&d->frames==2&&d->byte_offset==54);
    in.seekg(std::streamoff(d->byte_offset));
    std::array<unsigned char,8> data{};assert(read_exact(in,data.data(),data.size()));
    assert(decode_mono(data.data(),2)>.3999f&&decode_mono(data.data(),2)<.4001f);
    assert(decode_mono(data.data()+4,2)==-.5f);
    auto bad=wav(1,44100);std::istringstream wrong(bad);assert(!probe(wrong,bad.size()));
    std::istringstream truncated(v);assert(!probe(truncated,v.size()-2));
    Clip a{88,2350,19,.7f}; const auto first=source_frame(a,88u*frames_per_tick,90000000u);
    assert(first&&*first==2350u*frames_per_tick);
    assert(!source_frame(a,87u*frames_per_tick,90000000u));
    assert(!source_frame(a,107u*frames_per_tick,90000000u));
    assert(source_frame(a,106u*frames_per_tick+799,90000000u).value()==2369u*frames_per_tick-1);
    assert(pre_roll(0)==0&&pre_roll(120)==.5f&&pre_roll(240)==1.f);
}
