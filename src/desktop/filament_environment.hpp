#pragma once

#include "../script/runner_environment.hpp"
#include "../script/runner_radiance.hpp"

#include <filament/Engine.h>
#include <filament/Scene.h>
#include <filament/Skybox.h>
#include <filament/Texture.h>
#include <filament/View.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <memory>
#include <optional>
#include <utility>

namespace desktop {
namespace environment_detail {
inline float linear_channel(uint32_t encoded) {
    const auto s=float(encoded&255u)/255.f;
    return s<=.04045f?s/12.92f:std::pow((s+.055f)/1.055f,2.4f);
}
inline std::array<float,3> linear_rgb(uint32_t rgb) {
    return {linear_channel(rgb>>16),linear_channel(rgb>>8),linear_channel(rgb)};
}
inline uint8_t encoded_channel(float l) {
    l=std::clamp(l,0.f,1.f);
    const auto s=l<=.0031308f?l*12.92f:1.055f*std::pow(l,1.f/2.4f)-.055f;
    return static_cast<uint8_t>(std::lround(s*255.f));
}

inline constexpr unsigned sky_face_size=128;
inline constexpr size_t sky_bytes=6u*sky_face_size*sky_face_size*4u;

inline std::unique_ptr<uint8_t[]> make_sky(const waterengine::runner::SceneSkyGradient& sky) {
    auto pixels=std::make_unique<uint8_t[]>(sky_bytes);
    auto* dst=pixels.get();
    const auto zenith=linear_rgb(sky.zenith_rgb);
    const auto horizon=linear_rgb(sky.horizon_rgb);
    const auto nadir=linear_rgb(sky.nadir_rgb);
    // Filament cubemap layer order: +X, -X, +Y, -Y, +Z, -Z. Texture
    // coordinate t grows from the lower row of each face; cube lookups
    // use t=-worldY on the lateral faces. Azimuth is intentionally uniform.
    for (unsigned face=0;face<6;++face) {
        for (unsigned row=0;row<sky_face_size;++row) {
            const auto v=(float(row)+.5f)*(2.f/sky_face_size)-1.f;
            for (unsigned col=0;col<sky_face_size;++col) {
                const auto u=(float(col)+.5f)*(2.f/sky_face_size)-1.f;
                const auto height=(face==2?1.f:face==3?-1.f:-v)/std::sqrt(1.f+u*u+v*v);
                const auto& pole=height>=0?zenith:nadir;
                for (size_t c=0;c<3;++c) *dst++=encoded_channel(std::lerp(horizon[c],pole[c],std::abs(height)));
                *dst++=255;
            }
        }
    }
    return pixels;
}
inline filament::Texture* load_radiance(filament::Engine& engine,const std::filesystem::path& path,
                                        bool reflections) {
    using namespace waterengine::runner;
    using filament::Texture;
    std::ifstream input(path,std::ios::binary|std::ios::ate);
    if (!input) return nullptr;
    const auto length=input.tellg();
    if(length<64 || uint64_t(length)>radiance_asset_max)return nullptr;
    std::string data(static_cast<std::size_t>(length),'\0');
    input.seekg(0);
    if(!input.read(data.data(),static_cast<std::streamsize>(data.size())) || input.peek()!=std::char_traits<char>::eof())
        return nullptr;
    RadianceLayout layout;
    std::string why;
    if (!parse_radiance_ktx(data,reflections,layout,why)) return nullptr;
    const auto side=layout.mips[0].side;
    auto* texture=Texture::Builder().width(side).height(side).levels(static_cast<uint8_t>(layout.count))
        .sampler(Texture::Sampler::SAMPLER_CUBEMAP).format(Texture::InternalFormat::R11F_G11F_B10F).build(engine);
    if (!texture) return nullptr;
    for (unsigned i=0;i<layout.count;++i) {
        const auto& level=layout.mips[i];
        const auto bytes=level.bytes_per_face*6;
        auto pixels=std::make_unique<char[]>(bytes);
        std::memcpy(pixels.get(), data.data()+level.offset,bytes);
        Texture::PixelBufferDescriptor buffer(pixels.release(),bytes,Texture::Format::RGB,
            Texture::Type::UINT_10F_11F_11F_REV,[](void* p,size_t,void*) { delete[] static_cast<char*>(p); });
        texture->setImage(engine,i,0,0,0,level.side,level.side,6,std::move(buffer));
    }
    return texture;
}
} // namespace environment_detail

// Scoped to the lifetime of one live scene/view/engine; apply only on
// environment changes, not every render frame. Does not manage postprocessing,
// lighting, camera, phase, or the fallback clear color owned by the runner.
class FilamentEnvironment {
public:
    FilamentEnvironment(filament::Engine& engine,filament::Scene& scene,filament::View& view)
        : engine_(engine),scene_(scene),view_(view) {}
    FilamentEnvironment(const FilamentEnvironment&)=delete;
    FilamentEnvironment& operator=(const FilamentEnvironment&)=delete;
    ~FilamentEnvironment() { (void)apply(nullptr); }

    [[nodiscard]] bool apply(const waterengine::runner::SceneEnvironment* e);
    // Hide only the legacy sky renderable while the cycle's far quad is live.
    void cycle_sky(bool active) {
        scene_.setSkybox(active?nullptr:skybox_);
    }
    void restore_cycle_fog(const std::optional<waterengine::runner::SceneDistanceFog>& f) { set_fog(f); }
    void cycle_fog(float start_cm,float density,const std::array<float,3>& c) {
        filament::View::FogOptions opt{};
        if(density>0.f){
            opt.enabled=true;opt.color={c[0],c[1],c[2]};opt.distance=start_cm*.01f;
            opt.density=density;opt.heightFalloff=0.f;opt.cutOffDistance=1.e8f;
        }
        view_.setFogOptions(opt);
        cycle_fog_live_=true;
    }
    void weather(int start_cm,const waterengine::runner::SceneWeatherSample& sample) {
        set_fog(waterengine::runner::SceneDistanceFog{sample.fog_rgb,start_cm,sample.fog_end_cm});
    }
private:
    void set_fog(const std::optional<waterengine::runner::SceneDistanceFog>& fog);
    void discard_sky();

    filament::Engine& engine_;
    filament::Scene& scene_;
    filament::View& view_;
    filament::Texture* cube_{};
    filament::Skybox* skybox_{};
    std::optional<waterengine::runner::SceneSkyGradient> active_sky_;
    std::filesystem::path active_sky_asset_;
    std::optional<waterengine::runner::SceneDistanceFog> active_fog_;
    bool cycle_fog_live_{};
};

inline void FilamentEnvironment::discard_sky() {
    if (skybox_) {
        if (scene_.getSkybox()==skybox_) scene_.setSkybox(nullptr);
        engine_.destroy(skybox_);
        skybox_=nullptr;
    }
    if (cube_) {
        engine_.destroy(cube_);
        cube_=nullptr;
    }
}

inline bool FilamentEnvironment::apply(const waterengine::runner::SceneEnvironment* e) {
    using namespace waterengine::runner;
    std::optional<SceneSkyGradient> sky=e?e->sky_gradient:std::optional<SceneSkyGradient>{};
    const auto fog=e?e->distance_fog:std::optional<SceneDistanceFog>{};
    if ((sky && !valid_scene_sky(*sky)) || (fog && !valid_scene_fog(*fog))) return false;
    if (sky && e && e->minute_of_day>=0) {
        const auto tinted=scene_daylight_sky(*sky,e->minute_of_day);
        if (tinted.zenith_rgb!=sky->zenith_rgb || tinted.horizon_rgb!=sky->horizon_rgb ||
            tinted.nadir_rgb!=sky->nadir_rgb) {
            // Daylight curve changes the procedural skybox colors; skybox is only
            // rebuilt when the effective gradient changes, not every frame.
            sky = tinted;
        }
    }
    const auto sky_asset=e && e->radiance ? e->radiance->sky : std::filesystem::path{};
    if (sky!=active_sky_ || sky_asset!=active_sky_asset_) {
        filament::Texture* next_cube=nullptr;
        filament::Skybox* next_skybox=nullptr;
        if (!sky_asset.empty()) {
            next_cube=environment_detail::load_radiance(engine_,sky_asset,false);
            if (!next_cube && !sky) return false;
            if (next_cube) {
                next_skybox=filament::Skybox::Builder().environment(next_cube).build(engine_);
                if (!next_skybox) {
                    engine_.destroy(next_cube);
                    return false;
                }
            }
        }
        if (!next_skybox && sky) {
            using namespace environment_detail;
            using Texture=filament::Texture;
            auto pixels=make_sky(*sky);
            next_cube=Texture::Builder().width(sky_face_size).height(sky_face_size).levels(1)
                .sampler(Texture::Sampler::SAMPLER_CUBEMAP).format(Texture::InternalFormat::SRGB8_A8).build(engine_);
            if (!next_cube) return false;
            next_skybox=filament::Skybox::Builder().environment(next_cube).build(engine_);
            if (!next_skybox) {
                engine_.destroy(next_cube);
                return false;
            }
            Texture::PixelBufferDescriptor buffer(pixels.release(),sky_bytes,Texture::Format::RGBA,Texture::Type::UBYTE,
                [](void* data,size_t,void*) { delete[] static_cast<uint8_t*>(data); });
            next_cube->setImage(engine_,0,0,0,0,sky_face_size,sky_face_size,6,std::move(buffer));
        }
        discard_sky(); // old project-owned handles released only after successful creation
        cube_=next_cube;
        skybox_=next_skybox;
        if (skybox_) scene_.setSkybox(skybox_);
        active_sky_=sky;
        active_sky_asset_=sky_asset;
    }
    set_fog(fog);
    return true;
}
inline void FilamentEnvironment::set_fog(const std::optional<waterengine::runner::SceneDistanceFog>& fog) {
    if (fog!=active_fog_ || cycle_fog_live_) {
        cycle_fog_live_=false;
        filament::View::FogOptions options{};
        if (fog) {
            const auto rgb=environment_detail::linear_rgb(fog->color_rgb);
            options.color={rgb[0],rgb[1],rgb[2]};
            options.enabled=true;
            options.distance=float(fog->start_cm)*.01f;
            options.density=100.f/float(fog->end_cm-fog->start_cm);
            options.heightFalloff=0.f;
            // Built-in sky computes an essentially infinite view distance.
            // Cut only the sky, not normal geometry beyond the opaque end.
            options.cutOffDistance=1.e8f;
        }
        view_.setFogOptions(options);
        active_fog_=fog;
    }
}
} // namespace desktop

