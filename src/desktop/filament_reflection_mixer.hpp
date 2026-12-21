#pragma once

#include "../script/runner_radiance.hpp"
#include "../script/runner_reflection_mix.hpp"

#include <filament/Engine.h>
#include <filament/Texture.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <vector>

namespace desktop {
// Filament Scene has one IndirectLight. Preserve the prefiltered native mips
// and blend linear sampled radiance into one stable cubemap without adding a
// competing lighting pass. Only a changed spatial weight performs uploads.
class FilamentReflectionMixer final {
    using Texture=filament::Texture;
    using Layout=waterengine::runner::RadianceLayout;
    static constexpr auto n=waterengine::runner::probe_mix_sources;
    static constexpr unsigned max_face=128;
    struct Cubemap {
        Layout layout;
        std::array<std::vector<std::uint32_t>,10> levels;
    };

    filament::Engine& engine_;
    Texture* texture_=nullptr;
    std::array<std::optional<Cubemap>,n> cubes_{};
    std::array<float,n> normalization_{};
    Layout layout_{};
    float base_lux_=0.f;
    std::optional<waterengine::runner::ProbeMixWeights> uploaded_;
    size_t uploads_=0, transferred_=0;

    static std::optional<Cubemap> load(const std::filesystem::path& path) {
        using namespace waterengine::runner;
        std::ifstream f(path,std::ios::binary|std::ios::ate);
        if (!f) return std::nullopt;
        const auto len=f.tellg();
        if (len<64 || std::uint64_t(len)>radiance_asset_max) return std::nullopt;
        std::string bytes(std::size_t(len),'\0');
        f.seekg(0);
        if (!f.read(bytes.data(),std::streamsize(bytes.size())) || f.peek()!=std::char_traits<char>::eof()) return std::nullopt;
        std::string why;
        Cubemap c;
        if (!parse_radiance_ktx(bytes,true,c.layout,why) || c.layout.mips[0].side>max_face)
            return std::nullopt;
        static_assert(std::endian::native==std::endian::little);
        for (unsigned i=0;i<c.layout.count;++i) {
            const auto& l=c.layout.mips[i];
            c.levels[i].resize(l.bytes_per_face*6/sizeof(std::uint32_t));
            std::memcpy(c.levels[i].data(),bytes.data()+l.offset,l.bytes_per_face*6);
        }
        return c;
    }

public:
    explicit FilamentReflectionMixer(filament::Engine& engine):engine_(engine) {}
    ~FilamentReflectionMixer(){ clear(); }
    FilamentReflectionMixer(const FilamentReflectionMixer&)=delete;
    FilamentReflectionMixer& operator=(const FilamentReflectionMixer&)=delete;
    void clear() noexcept {
        if (texture_) engine_.destroy(texture_);
        texture_=nullptr;
        cubes_={};
        layout_={};
        normalization_={};
        base_lux_=0.f;
        uploaded_.reset();
        uploads_=transferred_=0;
    }
    [[nodiscard]] bool configure(const std::array<std::filesystem::path,n>& paths,
            const std::array<float,n>& intensities) {
        clear();
        for (size_t i=0;i<n;++i) {
            base_lux_=std::max(base_lux_,intensities[i]);
            if (paths[i].empty()) continue; // no global cubemap: mix against zero specular
            auto c=load(paths[i]);
            if (!c || (layout_.count && (c->layout.mips[0].side!=layout_.mips[0].side || c->layout.count!=layout_.count))) {
                clear();
                return false;
            }
            if (!layout_.count) layout_=c->layout;
            cubes_[i]=std::move(c);
        }
        if (!layout_.count || !(base_lux_>0.f)) { clear();return false; }
        for (size_t i=0;i<n;++i) normalization_[i]=intensities[i]/base_lux_;
        const auto face=layout_.mips[0].side;
        texture_=Texture::Builder().width(face).height(face).levels(static_cast<std::uint8_t>(layout_.count))
                .sampler(Texture::Sampler::SAMPLER_CUBEMAP).format(Texture::InternalFormat::R11F_G11F_B10F).build(engine_);
        if (!texture_) { clear();return false; }
        return true;
    }
    [[nodiscard]] float base_lux() const noexcept { return base_lux_; }
    [[nodiscard]] Texture* texture() const noexcept { return texture_; }
    [[nodiscard]] size_t uploaded_bytes() const noexcept { return transferred_; }
    [[nodiscard]] size_t updates() const noexcept { return uploads_; }
    [[nodiscard]] size_t nominal_cube_bytes() const noexcept {
        size_t bytes=0;
        for (unsigned i=0;i<layout_.count;++i) bytes+=layout_.mips[i].bytes_per_face*6;
        return bytes;
    }
    bool upload(const waterengine::runner::ProbeMixWeights& weights) {
        using namespace waterengine::runner;
        if (!texture_ || uploaded_==weights) return false;
        std::array<float,n> factor{};
        std::array<size_t,n> indices{};
        size_t count=0;
        for (size_t i=0;i<n;++i) {
            if (!weights.value[i] || !cubes_[i]) continue;
            const auto q=float(weights.value[i])*normalization_[i]/float(probe_mix_quanta);
            if (!(q>0.f)) continue;
            factor[i]=q;
            indices[count++]=i;
        }
        for (unsigned l=0;l<layout_.count;++l) {
            const auto level=layout_.mips[l];
            const size_t bytes=level.bytes_per_face*6;
            const size_t pixels=bytes/sizeof(std::uint32_t);
            auto out=std::make_unique<std::uint32_t[]>(pixels);
            std::array<const std::uint32_t*,n> source{};
            for (size_t j=0;j<count;++j) source[j]=cubes_[indices[j]]->levels[l].data();
            for (size_t p=0;p<pixels;++p) {
                std::array<float,3> rgb{};
                for (size_t j=0;j<count;++j) {
                    const auto unpacked=probe_unpack(source[j][p]);
                    const float w=factor[indices[j]];
                    rgb[0]+=w*unpacked[0]; rgb[1]+=w*unpacked[1]; rgb[2]+=w*unpacked[2];
                }
                out[p]=probe_pack(rgb);
            }
            Texture::PixelBufferDescriptor buffer(out.release(),bytes,Texture::Format::RGB,
                Texture::Type::UINT_10F_11F_11F_REV,
                [](void* p,size_t,void*) { delete[] static_cast<std::uint32_t*>(p); });
            texture_->setImage(engine_,l,0,0,0,level.side,level.side,6,std::move(buffer));
            transferred_+=bytes;
        }
        uploaded_=weights;
        ++uploads_;
        return true;
    }
};
} // namespace desktop

