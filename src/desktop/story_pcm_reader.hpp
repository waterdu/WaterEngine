#pragma once
#include "waterengine/audio/story_pcm.hpp"
#include <bit>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace desktop {

// File I/O lives on a bounded worker, not in a render/audio callback. A reader
// owns one cached second for PCM16 stride, slides by half-second, and retains
// the previous page in the swap. Presentation tracks are finite, never wrap in
// the reader, and are indexed before opening the Windows audio device.
class StoryPcmReader {
public:
    using Index=waterengine::audio::story::WaveLayout;
    static constexpr uint32_t page_frames=24000;
    enum class Availability { ready, waiting, unavailable, ended };
    struct Result { Availability status=Availability::unavailable; uint32_t count{}; };

    explicit StoryPcmReader(const std::filesystem::path& p,const bool deterministic_capture)
        : path_(p), deterministic_(deterministic_capture) {
        std::error_code ec;
        const uint64_t size=std::filesystem::file_size(p,ec);
        std::ifstream f(path_,std::ios::binary);
        if(!ec && f){
            if(const auto data=waterengine::audio::story::probe(f,size)){
                index_=*data;available_=true;
            }
        }
        if(available_ && !deterministic_) {
            worker_=std::jthread([this](std::stop_token stop){ run(stop); });
        }
    }
    StoryPcmReader(const StoryPcmReader&)=delete;
    StoryPcmReader& operator=(const StoryPcmReader&)=delete;
    ~StoryPcmReader() {
        if(worker_.joinable()) {
            worker_.request_stop();
            cv_.notify_all();
            worker_.join();
        }
    }
    [[nodiscard]] bool available() const noexcept { return available_; }
    [[nodiscard]] uint32_t frames() const noexcept { return index_.frames; }
    Result read(uint32_t sample,std::span<float> out) {
        if(!available_)return {};
        if(sample>=index_.frames || out.empty())return {Availability::ended,0};
        const auto n=std::min<uint32_t>(static_cast<uint32_t>(out.size()),index_.frames-sample);
        const auto first=key(sample);
        if(deterministic_ && !current_.contains(sample)){
            if(!capture_.is_open())capture_.open(path_,std::ios::binary);
            if(!fill(capture_,first,current_))return {};
        }
        uint32_t count=0;
        {
            std::unique_lock lock(mutex_,std::defer_lock);
            if(!deterministic_)lock.lock();
            const Page* page=current_.contains(sample)?&current_:previous_.contains(sample)?&previous_:nullptr;
            if(page){
                const auto offset=sample-page->start;
                count=std::min<uint32_t>(n,page->size-offset);
                std::copy_n(page->pcm.data()+offset,count,out.data());
            }
            if(!deterministic_ && !failed_){
                const auto target=key(count==n?std::min(sample+n+frames_per_tick(),index_.frames-1):sample+count);
                if(!current_.contains(target)&&!previous_.contains(target)&&(!pending_||*pending_!=target)){
                    pending_=target;
                    cv_.notify_one();
                }
            }
            if(!deterministic_ && failed_ && !count)return {};
        }
        if(deterministic_ && count<n){
            // Only the explicit offline verification path may synchronously
            // cross into the next resident page. Its samples must be exact.
            if(!fill(capture_,key(sample+count),current_))return {Availability::unavailable,count};
            const auto k=sample+count-current_.start;
            const auto take=std::min(n-count,current_.size-k);
            std::copy_n(current_.pcm.data()+k,take,out.data()+count);count+=take;
        }
        return {count==n?Availability::ready:Availability::waiting,count};
    }
private:
    static constexpr uint32_t frames_per_tick(){return waterengine::audio::story::frames_per_tick;}
    static constexpr uint32_t key(uint32_t target){return target/page_frames*page_frames;}
    struct Page {
        uint32_t start{},size{};
        std::array<float,page_frames> pcm{};
        bool contains(uint32_t at)const{return size && at>=start && at-start<size;}
    };
    bool fill(std::ifstream& file,uint32_t start,Page& page) {
        if(start>=index_.frames)return false;
        try {
            page.start=start;page.size=0;
            const uint32_t frames=std::min(page_frames,index_.frames-start);
            const uint64_t stride=index_.channels*2u;
            file.clear();
            file.seekg(static_cast<std::streamoff>(index_.byte_offset+uint64_t(start)*stride));
            std::array<unsigned char,page_frames*4u> bytes{};
            if(!waterengine::audio::story::read_exact(file,bytes.data(),size_t(frames)*stride))return false;
            for(uint32_t i=0;i<frames;++i)
                page.pcm[i]=waterengine::audio::story::decode_mono(bytes.data()+i*stride,index_.channels);
            page.size=frames;
            return true;
        }catch(...){return false;}
    }
    void run(std::stop_token stop) {
        std::ifstream file(path_,std::ios::binary);
        if(!file){std::lock_guard lock(mutex_);failed_=true;return;}
        auto work=std::make_unique<Page>();
        for(;;){
            uint32_t pos{};
            {
                std::unique_lock lock(mutex_);
                if(!cv_.wait(lock,stop,[this]{return bool(pending_);}))return;
                pos=*pending_;pending_.reset();
                if(current_.contains(pos)||previous_.contains(pos))continue;
            }
            if(!fill(file,pos,*work)){
                std::lock_guard lock(mutex_);failed_=true;return;
            }
            {
                std::lock_guard lock(mutex_);
                previous_=std::move(current_);
                current_=std::move(*work);
            }
        }
    }
    std::filesystem::path path_;
    Index index_{};
    bool deterministic_=false,available_=false,failed_=false;
    std::mutex mutex_;
    std::condition_variable_any cv_;
    std::optional<uint32_t> pending_;
    Page current_{},previous_{};
    std::ifstream capture_;
    std::jthread worker_;
};
} // namespace desktop
