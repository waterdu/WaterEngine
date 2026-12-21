#pragma once

#include "filament_kit.hpp"

#include <filament/Camera.h>
#include <filament/ColorGrading.h>
#include <filament/Engine.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/RenderTarget.h>
#include <filament/RenderableManager.h>
#include <filament/Renderer.h>
#include <filament/Scene.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <filament/VertexBuffer.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <math/vec2.h>
#include <math/vec3.h>
#include <math/vec4.h>
#include <utils/EntityManager.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <memory>
#include <cstddef>
#include <vector>

namespace desktop {

// One active bounded local volume, already converted to engine units (metres).
struct ScreenVolume {
    std::array<float,3> min_m{}, max_m{};
    std::array<float,3> color_linear{};
    float emission{};
    float absorption{};
    float steps{};
    float noise_scale{}, seed{}, time{}, softness{};
    float hole{};
    float smoke_absorption{}, self_shadow{};
    float detail_erosion{}, detail_scale{1.8f}, detail_speed{1.f}, warp{};
    float swirl{}, core_power{1.f};
    bool textured{};
};
// Optional film detail parameters (film-post-v2); all zero/disabled keeps the
// legacy image untouched.
struct ScreenFilm {
    bool enabled=false;
    float grain{}, grain_size=1.f, dither{};
    float halation{}, halation_threshold=.7f, highlight_rolloff{};
};
// Optional localized lens warp (lens-ray-v1) centered on `cx/cy` in normalized
// screen coordinates with radius as a fraction of viewport height.
struct ScreenLens {
    bool enabled=false;
    float cx=.5f, cy=.5f, radius=.35f, strength=1.f, edge_fade=.12f;
    bool bend_volume=true, thin_ring=false;
    float ring_width_px_percent=100.f, ring_gain=1.f;
};
// W16-b: ground-hugging depth-aware atmospheric fog slab (metres / linear RGB).
struct ScreenGroundFog {
    bool enabled=false;
    float ground_y=0.f, height=1.8f, density=.55f;
    std::array<float,3> color_linear{};
    float noise_scale=1.f, time=0.f, max_distance=60.f, steps=14.f, top_fade=.6f;
};
// W16-c: linear-HDR stage grade (temperature/tint in -1..1, contrast/saturation 1 = neutral).
struct ScreenGrade {
    bool enabled=false;
    float temperature=0.f, tint=0.f, contrast=1.f, saturation=1.f;
    int style=0;
    float lut_strength=1.f;
    bool lut_active=false;
};
// W16-d: previous-frame view-projection reprojection motion blur.
struct ScreenMotionBlur {
    bool enabled=false;
    float shutter_fraction=0.5f, max_blur_px=48.f;
    int samples=6;
};
// Optional alternate animation-only sample at the same camera, fully restored
// after the earlier radiance draw. No simulation or Lua step is performed.
struct ScreenObjectExposure {
    void* context{};
    bool (*sampleEarlier)(void*,float){};
    void (*restore)(void*){};
    float shutter_fraction{};
    bool enabled() const noexcept { return context && sampleEarlier && restore && shutter_fraction>0; }
};
// W16-e: dual-channel threshold bloom (core + wide halo) on raw HDR scene taps.
struct ScreenThresholdBloom {
    bool enabled=false;
    float threshold=1.f, knee=.4f, intensity=1.f;
    float core_radius_px=8.f, halo_radius_px=28.f, halo=.45f;
};

// Renders the main scene into an offscreen HDR colour + sampleable depth target
// (post-processing disabled), then draws one full-screen pass that raymarches
// bounded participating media with Beer-Lambert absorption and scene-depth
// occlusion. The composite goes through Filament's normal post-processing stack
// (bloom/lens flare/color grading) on a second View, so the look of the scene
// matches the legacy path when the pass is disabled. Only allocated on demand.
class VolumeScreenPass {
public:
    explicit VolumeScreenPass(filament::Engine& engine) : engine_(engine) {}
    VolumeScreenPass(const VolumeScreenPass&) = delete;
    VolumeScreenPass& operator=(const VolumeScreenPass&) = delete;
    ~VolumeScreenPass() { shutdown(); }

    bool init(const std::string& material_path) {
        using namespace filament;
        material_ = loadMaterialFile(engine_, material_path);
        if (!material_) return false;
        instance_ = material_->createInstance();
        if (instance_ && material_->hasParameter("waterMediumBox")) {
            instance_->setParameter("waterMediumBox",filament::math::float4{0.f});
            instance_->setParameter("waterMediumColor",filament::math::float4{0.f});
        }
        if (!instance_) return false;

        struct QuadVertex { filament::math::float3 pos; filament::math::float2 uv; };
        auto* verts = new QuadVertex[4]{
            {{-1.0f, -1.0f, 0.0f}, {0.0f, 1.0f}},
            {{ 1.0f, -1.0f, 0.0f}, {1.0f, 1.0f}},
            {{ 1.0f,  1.0f, 0.0f}, {1.0f, 0.0f}},
            {{-1.0f,  1.0f, 0.0f}, {0.0f, 0.0f}},
        };
        auto* idx = new uint16_t[6]{0, 1, 2, 0, 2, 3};
        vb_ = VertexBuffer::Builder()
            .vertexCount(4).bufferCount(1)
            .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3,
                       offsetof(QuadVertex, pos), sizeof(QuadVertex))
            .attribute(VertexAttribute::UV0, 0, VertexBuffer::AttributeType::FLOAT2,
                       offsetof(QuadVertex, uv), sizeof(QuadVertex))
            .build(engine_);
        ib_ = IndexBuffer::Builder().indexCount(6).bufferType(IndexBuffer::IndexType::USHORT).build(engine_);
        vb_->setBufferAt(engine_, 0, {verts, sizeof(QuadVertex) * 4,
            [](void* p, size_t, void*) { delete[] static_cast<QuadVertex*>(p); }});
        ib_->setBuffer(engine_, {idx, sizeof(uint16_t) * 6,
            [](void* p, size_t, void*) { delete[] static_cast<uint16_t*>(p); }});

        scene_ = engine_.createScene();
        camera_entity_ = utils::EntityManager::get().create();
        camera_ = engine_.createCamera(camera_entity_);
        camera_->setProjection(Camera::Projection::ORTHO, -1.0, 1.0, -1.0, 1.0, -1.0, 1.0);

        view_ = engine_.createView();
        view_->setScene(scene_);
        view_->setCamera(camera_);
        view_->setPostProcessingEnabled(true);
        view_->setShadowingEnabled(false);
        view_->setFrustumCullingEnabled(false);
        view_->setDithering(View::Dithering::NONE);
        view_->setAntiAliasing(View::AntiAliasing::NONE);

        quad_entity_ = utils::EntityManager::get().create();
        RenderableManager::Builder(1)
            .boundingBox({{0, 0, 0}, {1, 1, 1}})
            .material(0, instance_)
            .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, vb_, ib_)
            .culling(false)
            .castShadows(false)
            .receiveShadows(false)
            .build(engine_, quad_entity_);
        scene_->addEntity(quad_entity_);
        fallback_atlas_ = make_solid_texture(0, 0, 0, 0);
        fallback_lut_ = make_solid_texture(0, 0, 0, 255);
        fallback_grade_lut_ = make_solid_texture(0, 0, 0, 255);
        object_exposure_supported_=material_->hasParameter("earlierExposure") &&
            material_->hasParameter("objectExposureWeight");
        if (object_exposure_supported_ && fallback_atlas_) {
            instance_->setParameter("earlierExposure",fallback_atlas_,TextureSampler{});
            instance_->setParameter("objectExposureWeight",0.f);
        }
        initialized_ = true;
        return true;
    }

    // Loads a raw WEVOL001 atlas: 16-byte header ("WEVOL001", uint16 tile_w,
    // tile_h, slices, tiles_x, tiles_y) followed by RGBA8 tiles laid out at
    // (slice % tiles_x, slice / tiles_x). Missing/invalid files leave the
    // procedural volume path untouched.
    bool load_volume_atlas(const std::string& path) {
        using namespace filament;
        std::ifstream in(path, std::ios::binary);
        if (!in) return false;
        char header[16]{};
        in.read(header, 16);
        if (in.gcount() != 16 || std::memcmp(header, "WEVOL001", 8) != 0) return false;
        auto u16=[&](int off){ uint16_t v{}; std::memcpy(&v, header+off, 2); return v; };
        const uint32_t tw=u16(8), th=u16(10), slices=u16(12);
        const uint32_t tx=uint8_t(header[14]), ty=uint8_t(header[15]);
        if (tw!=256 || th!=256 || tx!=8 || ty!=8 || slices!=64) return false;
        const size_t bytes=size_t(tw)*tx*th*ty*4;
        auto* data = new uint8_t[bytes];
        in.read(reinterpret_cast<char*>(data), std::streamsize(bytes));
        if (std::streamsize(in.gcount()) != std::streamsize(bytes)) { delete[] data; return false; }
        auto* tex = Texture::Builder().width(tw*tx).height(th*ty).levels(1)
            .format(Texture::InternalFormat::RGBA8).build(engine_);
        if (!tex) { delete[] data; return false; }
        tex->setImage(engine_, 0, Texture::PixelBufferDescriptor(
            data, bytes, Texture::Format::RGBA, Texture::Type::UBYTE,
            [](void* p, size_t, void*) { delete[] static_cast<uint8_t*>(p); }));
        if (atlas_) engine_.destroy(atlas_);
        atlas_=tex;
        atlas_tiles_x_=float(tx); atlas_tiles_y_=float(ty); atlas_slices_=float(slices);
        return true;
    }

    // Loads a raw WELUT001 radial deflection table: 8-byte magic + 256 RGBA8
    // texels (R=outward sample displacement 0..1, G=shadow mask, B=photon ring).
    bool load_lens_lut(const std::string& path) {
        using namespace filament;
        std::ifstream in(path, std::ios::binary);
        if (!in) return false;
        char header[8]{};
        in.read(header, 8);
        if (in.gcount()!=8 || std::memcmp(header, "WELUT001", 8)!=0) return false;
        auto* data = new uint8_t[256*4];
        in.read(reinterpret_cast<char*>(data), 256*4);
        if (in.gcount()!=256*4) { delete[] data; return false; }
        auto* tex = Texture::Builder().width(256).height(1).levels(1)
            .format(Texture::InternalFormat::RGBA8).build(engine_);
        if (!tex) { delete[] data; return false; }
        tex->setImage(engine_, 0, Texture::PixelBufferDescriptor(
            data, 256*4, Texture::Format::RGBA, Texture::Type::UBYTE,
            [](void* p, size_t, void*) { delete[] static_cast<uint8_t*>(p); }));
        if (lens_lut_) engine_.destroy(lens_lut_);
        lens_lut_=tex;
        return true;
    }
    // Loads a WEGLUT01 3D colour grading LUT strip: 16-byte header
    // ("WEGLUT01", uint8 size 2..64, 7 reserved bytes) followed by
    // size^3 RGBA8 sRGB-encoded texels ordered blue-major (red fastest),
    // laid out as size^2 x size tiles (tile = blue slice).
    bool load_grade_lut(const std::string& path) {
        using namespace filament;
        std::ifstream in(path, std::ios::binary);
        if (!in) return false;
        char header[16]{};
        in.read(header, 16);
        if (in.gcount() != 16 || std::memcmp(header, "WEGLUT01", 8) != 0) return false;
        const uint32_t n = uint8_t(header[8]);
        if (n < 2 || n > 64) return false;
        const size_t bytes = size_t(n) * n * n * 4;
        auto* data = new uint8_t[bytes];
        in.read(reinterpret_cast<char*>(data), std::streamsize(bytes));
        if (std::streamsize(in.gcount()) != std::streamsize(bytes)) { delete[] data; return false; }
        auto* tex = Texture::Builder().width(n * n).height(n).levels(1)
            .format(Texture::InternalFormat::RGBA8).build(engine_);
        if (!tex) { delete[] data; return false; }
        tex->setImage(engine_, 0, Texture::PixelBufferDescriptor(
            data, bytes, Texture::Format::RGBA, Texture::Type::UBYTE,
            [](void* p, size_t, void*) { delete[] static_cast<uint8_t*>(p); }));
        if (grade_lut_) engine_.destroy(grade_lut_);
        grade_lut_ = tex;
        grade_lut_size_ = float(n);
        return true;
    }
    bool has_volume_atlas() const { return atlas_ != nullptr; }
    bool has_lens_lut() const { return lens_lut_ != nullptr; }
    bool has_grade_lut() const { return grade_lut_ != nullptr; }
    float grade_lut_size() const { return grade_lut_size_; }
    bool ready() const { return initialized_; }
    void set_underwater(filament::math::float4 box,filament::math::float4 color) {
        if (!instance_ || !material_->hasParameter("waterMediumBox")) return;
        if (underwater_active_ || color.w>0.f) {
            instance_->setParameter("waterMediumBox",box);
            instance_->setParameter("waterMediumColor",color);
        }
        underwater_active_=color.w>0.f;
    }
    bool underwater_active() const { return underwater_active_; }

    bool render(filament::Renderer& renderer, filament::View& main_view, filament::Camera& camera,
                uint32_t w, uint32_t h, const std::array<ScreenVolume,4>& vols, size_t count,
                const filament::ColorGrading* grade, const ScreenFilm& film = {}, const ScreenLens& lens = {},
                const ScreenGroundFog& fog = {}, const ScreenGrade& stage_grade = {},
                const ScreenMotionBlur& motion = {}, const ScreenThresholdBloom& bloom = {},
                uint64_t history_token = 0, bool object_composition=false) {
        using namespace filament;
        if (!initialized_ || !w || !h) return false;
        const bool ordinary=count || film.enabled || lens.enabled || fog.enabled || stage_grade.enabled ||
            motion.enabled || bloom.enabled || underwater_active_ || object_composition;
        if (!ordinary && !object_exposure_live_) return false;
        if (!ensure_target(w,h)) return false;
        if (!ordinary && !object_exposure_live_) return false;

        const bool prev_pp = main_view.isPostProcessingEnabled();
        auto prev_rt = main_view.getRenderTarget();
        main_view.setPostProcessingEnabled(false);
        main_view.setViewport({0, 0, w, h});
        main_view.setRenderTarget(target_);
        renderer.render(&main_view);
        main_view.setRenderTarget(prev_rt);
        main_view.setPostProcessingEnabled(prev_pp);

        using float2 = filament::math::float2;
        using float3 = filament::math::float3;
        using float4 = filament::math::float4;
        const TextureSampler linear(TextureSampler::MinFilter::LINEAR, TextureSampler::MagFilter::LINEAR,
                                    TextureSampler::WrapMode::CLAMP_TO_EDGE);
        const TextureSampler nearest(TextureSampler::MinFilter::NEAREST, TextureSampler::MagFilter::NEAREST,
                                     TextureSampler::WrapMode::CLAMP_TO_EDGE);
        instance_->setParameter("sceneColor", color_, linear);
        instance_->setParameter("sceneDepth", depth_, nearest);
        instance_->setParameter("volumeAtlas", atlas_ ? atlas_ : fallback_atlas_, linear);
        instance_->setParameter("lensLut", lens_lut_ ? lens_lut_ : fallback_lut_, linear);
        instance_->setParameter("gradeLut", grade_lut_ ? grade_lut_ : fallback_grade_lut_, linear);
        const auto pos = camera.getPosition();
        const auto left = camera.getLeftVector();
        const auto up = camera.getUpVector();
        const auto fwd = camera.getForwardVector();
        instance_->setParameter("cameraOrigin", float4{float(pos.x), float(pos.y), float(pos.z), 1.f});
        // In this fullscreen pass the camera's left vector maps to +X screen-NDC; negating it mirrors volumes.
        instance_->setParameter("cameraRightAxis", float4{left.x, left.y, left.z, 0.f});
        instance_->setParameter("cameraUpAxis", float4{up.x, up.y, up.z, 0.f});
        instance_->setParameter("cameraFwdAxis", float4{fwd.x, fwd.y, fwd.z, 0.f});
        const auto proj = camera.getProjectionMatrix();
        const float p00 = std::abs(proj[0][0]) > 1e-6f ? proj[0][0] : 1.f;
        const float p11 = std::abs(proj[1][1]) > 1e-6f ? proj[1][1] : 1.f;
        const float4 lensParam{1.f / p00, 1.f / p11, float(camera.getNear()), float(camera.getCullingFar())};
        instance_->setParameter("cameraLens", lensParam);
        constexpr const char* suffixes[4]{"A", "B", "C", "D"};
        for (size_t i = 0; i < 4; ++i) {
            const std::string s = suffixes[i];
            if (i < count) {
                const auto& v = vols[i];
                instance_->setParameter(("volMin" + s).c_str(),
                    float4{v.min_m[0], v.min_m[1], v.min_m[2], v.steps});
                instance_->setParameter(("volMax" + s).c_str(),
                    float4{v.max_m[0], v.max_m[1], v.max_m[2], v.absorption});
                instance_->setParameter(("volColor" + s).c_str(),
                    float4{v.color_linear[0], v.color_linear[1], v.color_linear[2], v.emission});
                // volume-fx-v2 packs softness/hole/textured/smoke into volShape.
                // volume-fx-v3 keeps that contract and encodes swirl (0..3) as
                // the 0.1 fractional step above the textured flag (1.0..1.3),
                // while reusing volNoise.x for core_power on textured volumes.
                const float shapeZ = v.textured ? (1.f + v.swirl * 0.1f) : 0.f;
                instance_->setParameter(("volShape" + s).c_str(),
                    float4{v.softness, v.hole, shapeZ, v.smoke_absorption});
                instance_->setParameter(("volNoise" + s).c_str(),
                    float4{v.textured ? v.core_power : v.noise_scale, v.seed, v.time, v.self_shadow});
                instance_->setParameter(("volDetail" + s).c_str(),
                    float4{v.detail_erosion, v.detail_scale, v.detail_speed, v.warp});
            } else {
                instance_->setParameter(("volMin" + s).c_str(), float4{0, 0, 0, 0});
                instance_->setParameter(("volMax" + s).c_str(), float4{0, 0, 0, 0});
                instance_->setParameter(("volColor" + s).c_str(), float4{0, 0, 0, 0});
                instance_->setParameter(("volNoise" + s).c_str(), float4{1, 0, 0, 0});
                instance_->setParameter(("volShape" + s).c_str(), float4{0.5f, 0, 0, 0});
                instance_->setParameter(("volDetail" + s).c_str(), float4{0, 1.8f, 1, 0});
            }
        }
        instance_->setParameter("filmA", float4{film.enabled ? 1.f : 0.f, film.grain, film.grain_size, film.dither});
        instance_->setParameter("filmB", float4{film.halation, film.halation_threshold, film.highlight_rolloff,
                                                float(frame_counter_)});
        instance_->setParameter("lensA", float4{lens.enabled ? 1.f : 0.f, lens.cx, lens.cy, lens.radius});
        const float lensFlags = (lens.bend_volume ? 1.f : 0.f) + (lens.thin_ring ? 10.f : 0.f);
        const float lensPack = lensFlags + float(lens.ring_width_px_percent) * 100.f;
        instance_->setParameter("lensB", float4{lens.strength, lens.edge_fade, lensPack, lens.ring_gain});
        instance_->setParameter("groundFogA", float4{fog.enabled ? 1.f : 0.f, fog.ground_y, fog.height, fog.density});
        instance_->setParameter("groundFogB", float4{fog.color_linear[0], fog.color_linear[1], fog.color_linear[2], fog.max_distance});
        instance_->setParameter("groundFogC", float4{fog.noise_scale, fog.time, fog.steps, fog.top_fade});
        instance_->setParameter("gradeA", float4{stage_grade.enabled ? 1.f : 0.f, stage_grade.temperature,
                                                 stage_grade.tint, stage_grade.contrast});
        instance_->setParameter("gradeB", float4{stage_grade.saturation, float(stage_grade.style), 0.f, 0.f});
        instance_->setParameter("gradeC", float4{(stage_grade.lut_active && grade_lut_) ? 1.f : 0.f, stage_grade.lut_strength,
                                                 grade_lut_ ? grade_lut_size_ : 2.f, 0.f});
        const filament::math::mat4f current_vp(camera.getProjectionMatrix() * camera.getViewMatrix());
        bool history_ok = motion.enabled && has_prev_vp_;
        if (history_ok && history_token != 0 && last_history_token_ != 0 &&
            history_token != last_history_token_ + 1) history_ok = false;
        instance_->setParameter("prevViewProjection", prev_vp_);
        instance_->setParameter("motionA", float4{motion.enabled ? 1.f : 0.f, motion.shutter_fraction,
                                                 float(motion.samples), motion.max_blur_px});
        instance_->setParameter("motionB", float4{history_ok ? 1.f : 0.f, float(w), float(h), 0.f});
        instance_->setParameter("bloomA", float4{bloom.enabled ? 1.f : 0.f, bloom.threshold, bloom.knee, bloom.intensity});
        instance_->setParameter("bloomB", float4{bloom.core_radius_px, bloom.halo_radius_px, bloom.halo, 0.f});
        instance_->setParameter("bloomC", float4{float(w), float(h), 0.f, 0.f});
        ++frame_counter_;

        view_->setViewport({0, 0, w, h});
        view_->setPostProcessingEnabled(true);
        view_->setColorGrading(const_cast<ColorGrading*>(grade));
        view_->setBloomOptions(main_view.getBloomOptions());
        view_->setVignetteOptions(main_view.getVignetteOptions());
        renderer.render(view_);
        if (motion.enabled) {
            prev_vp_ = current_vp;
            has_prev_vp_ = true;
            last_history_token_ = history_token;
        } else {
            has_prev_vp_ = false;
            last_history_token_ = 0;
        }
        return true;
    }

    bool object_exposure_live() const noexcept { return object_exposure_live_; }
    bool object_exposure_supported() const noexcept { return object_exposure_supported_; }

    // Filament 1.81 commits per-view material state in Engine::prepare at
    // beginFrame (or inside renderStandaloneView). Calling render twice within
    // begin/end can read the same committed geometry/uniforms in both samples.
    // A standalone earlier sample therefore precedes the real frame.
    void capture_object_exposure(filament::Renderer& renderer, filament::View& source,
                                 uint32_t w,uint32_t h,const ScreenObjectExposure& exposure) {
        using namespace filament;
        if (!initialized_ || !object_exposure_supported_ || !exposure.enabled() || !ensure_target(w,h) ||
            !ensure_earlier_target() || !exposure.sampleEarlier(exposure.context,exposure.shutter_fraction)) {
            reset_object_exposure_frame();
            return;
        }
        const auto previous_target=source.getRenderTarget();
        const auto viewport=source.getViewport();
        const bool post=source.isPostProcessingEnabled();
        source.setRenderTarget(earlier_target_);
        source.setPostProcessingEnabled(false);
        source.setViewport({0,0,w,h});
        renderer.renderStandaloneView(&source);
        exposure.restore(exposure.context);
        source.setRenderTarget(previous_target);
        source.setPostProcessingEnabled(post);
        source.setViewport(viewport);
        if (!object_exposure_live_) {
            instance_->setParameter("earlierExposure",earlier_color_,TextureSampler(
                TextureSampler::MinFilter::LINEAR,TextureSampler::MagFilter::LINEAR,
                TextureSampler::WrapMode::CLAMP_TO_EDGE));
            instance_->setParameter("objectExposureWeight",.5f);
            object_exposure_live_=true;
        }
    }
    void reset_object_exposure_frame() {
        if (!object_exposure_live_) return;
        instance_->setParameter("objectExposureWeight",0.f);
        instance_->setParameter("earlierExposure",fallback_atlas_,filament::TextureSampler{});
        object_exposure_live_=false;
    }
    void clear_object_exposure() {
        reset_object_exposure_frame();
        if (earlier_target_) { engine_.destroy(earlier_target_); earlier_target_=nullptr; }
        if (earlier_color_) { engine_.destroy(earlier_color_); earlier_color_=nullptr; }
    }

    void shutdown() {
        using namespace filament;
        if (!initialized_ && !material_) return;
        if (quad_entity_) {
            if (scene_) scene_->remove(quad_entity_);
            engine_.destroy(quad_entity_);
            utils::EntityManager::get().destroy(quad_entity_);
            quad_entity_ = {};
        }
        if (vb_) { engine_.destroy(vb_); vb_ = nullptr; }
        if (ib_) { engine_.destroy(ib_); ib_ = nullptr; }
        drop_target();
        if (atlas_) { engine_.destroy(atlas_); atlas_ = nullptr; }
        if (lens_lut_) { engine_.destroy(lens_lut_); lens_lut_ = nullptr; }
        if (grade_lut_) { engine_.destroy(grade_lut_); grade_lut_ = nullptr; }
        if (fallback_grade_lut_) { engine_.destroy(fallback_grade_lut_); fallback_grade_lut_ = nullptr; }
        if (fallback_atlas_) { engine_.destroy(fallback_atlas_); fallback_atlas_ = nullptr; }
        if (fallback_lut_) { engine_.destroy(fallback_lut_); fallback_lut_ = nullptr; }
        if (instance_) { engine_.destroy(instance_); instance_ = nullptr; }
        if (material_) { engine_.destroy(material_); material_ = nullptr; }
        if (view_) { engine_.destroy(view_); view_ = nullptr; }
        if (scene_) { engine_.destroy(scene_); scene_ = nullptr; }
        if (camera_entity_) {
            engine_.destroyCameraComponent(camera_entity_);
            utils::EntityManager::get().destroy(camera_entity_);
            camera_entity_ = {};
            camera_ = nullptr;
        }
        initialized_ = false;
    }

private:
    filament::Texture* make_solid_texture(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        using namespace filament;
        auto* tex = Texture::Builder().width(1).height(1).levels(1)
            .format(Texture::InternalFormat::RGBA8).build(engine_);
        if (!tex) return nullptr;
        auto* px = new uint8_t[4]{r, g, b, a};
        tex->setImage(engine_, 0, Texture::PixelBufferDescriptor(
            px, 4, Texture::Format::RGBA, Texture::Type::UBYTE,
            [](void* p, size_t, void*) { delete[] static_cast<uint8_t*>(p); }));
        return tex;
    }
    bool ensure_target(uint32_t w, uint32_t h) {
        using namespace filament;
        if (w == w_ && h == h_ && target_) return true;
        drop_target();
        using F = Texture::InternalFormat;
        using U = Texture::Usage;
        if (w > max_dimension || h > max_dimension) return false;
        const F cf = Texture::isTextureFormatSupported(engine_, F::RGBA16F) ? F::RGBA16F : F::RGBA8;
        const F df = Texture::isTextureFormatSupported(engine_, F::DEPTH32F) ? F::DEPTH32F : F::DEPTH24;
        color_ = Texture::Builder().width(w).height(h).levels(1).format(cf)
            .usage(U::COLOR_ATTACHMENT | U::SAMPLEABLE).build(engine_);
        depth_ = Texture::Builder().width(w).height(h).levels(1).format(df)
            .usage(U::DEPTH_ATTACHMENT | U::SAMPLEABLE).build(engine_);
        if (!color_ || !depth_) return false;
        target_ = RenderTarget::Builder()
            .texture(RenderTarget::AttachmentPoint::COLOR0, color_)
            .texture(RenderTarget::AttachmentPoint::DEPTH, depth_)
            .build(engine_);
        if (!target_) return false;
        w_ = w; h_ = h;
        return true;
    }
    bool ensure_earlier_target() {
        using namespace filament;
        if (earlier_target_) return true;
        if (!object_exposure_supported_ || !color_ || !depth_ || !w_ || !h_) return false;
        using U=Texture::Usage;
        earlier_color_=Texture::Builder().width(w_).height(h_).levels(1)
            .format(color_->getFormat()).usage(U::COLOR_ATTACHMENT | U::SAMPLEABLE).build(engine_);
        if (!earlier_color_) return false;
        earlier_target_=RenderTarget::Builder()
            .texture(RenderTarget::AttachmentPoint::COLOR0,earlier_color_)
            .texture(RenderTarget::AttachmentPoint::DEPTH,depth_).build(engine_);
        if (!earlier_target_) { clear_object_exposure(); return false; }
        return true;
    }
    void drop_target() {
        clear_object_exposure();
        if (target_) { engine_.destroy(target_); target_ = nullptr; }
        if (color_) { engine_.destroy(color_); color_ = nullptr; }
        if (depth_) { engine_.destroy(depth_); depth_ = nullptr; }
        w_ = h_ = 0;
    }

    filament::Engine& engine_;
    filament::Material* material_ = nullptr;
    filament::MaterialInstance* instance_ = nullptr;
    filament::VertexBuffer* vb_ = nullptr;
    filament::IndexBuffer* ib_ = nullptr;
    filament::Scene* scene_ = nullptr;
    filament::View* view_ = nullptr;
    filament::Camera* camera_ = nullptr;
    utils::Entity camera_entity_{};
    utils::Entity quad_entity_{};
    filament::RenderTarget* target_ = nullptr;
    filament::RenderTarget* earlier_target_ = nullptr;
    filament::Texture* earlier_color_ = nullptr;
    filament::Texture* color_ = nullptr;
    filament::Texture* depth_ = nullptr;
    filament::Texture* atlas_ = nullptr;
    filament::Texture* lens_lut_ = nullptr;
    filament::Texture* grade_lut_ = nullptr;
    filament::Texture* fallback_grade_lut_ = nullptr;
    float grade_lut_size_ = 2.f;
    filament::Texture* fallback_atlas_ = nullptr;
    filament::Texture* fallback_lut_ = nullptr;
    float atlas_tiles_x_ = 1.f, atlas_tiles_y_ = 1.f, atlas_slices_ = 1.f;
    uint32_t frame_counter_ = 0;
    filament::math::mat4f prev_vp_{};
    uint64_t last_history_token_ = 0;
    bool has_prev_vp_ = false;
    uint32_t w_ = 0, h_ = 0;
    bool initialized_ = false;
    bool underwater_active_ = false;
    bool object_exposure_supported_=false, object_exposure_live_=false;
    static constexpr uint32_t max_dimension = 4096;
};

} // namespace desktop