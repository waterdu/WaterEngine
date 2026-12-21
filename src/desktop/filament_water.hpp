#pragma once

#include <filament/Camera.h>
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
#include <filament/TransformManager.h>
#include <filament/VertexBuffer.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <math/mat4.h>
#include <math/vec2.h>
#include <math/vec3.h>
#include <math/vec4.h>
#include <utils/Entity.h>
#include <utils/EntityManager.h>

#include "../script/runner_environment.hpp"
#include "filament_kit.hpp"
#include "style_front_binding.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace desktop {

// W3 water surface: deterministic wave mesh with planar reflection camera,
// half-resolution / every-N-frames reflection target, and scene-depth aware
// absorption/shore blending. Runs in both preview and battle cameras.
class FilamentWater {
public:
    FilamentWater(filament::Engine& engine, filament::Scene& scene)
        : engine_(engine), scene_(scene) {}
    FilamentWater(const FilamentWater&) = delete;
    FilamentWater& operator=(const FilamentWater&) = delete;
    ~FilamentWater() { shutdown(); }

    bool init(const std::string& material_path) {
        using namespace filament;
        material_ = loadMaterialFile(engine_, material_path);
        if (!material_) return false;
        mi_ = material_->createInstance();
        if (!mi_) { engine_.destroy(material_); material_ = nullptr; return false; }
        if (!build_mesh()) { shutdown(); return false; }
        fallback_ = make_pixel_texture(70, 100, 125, 255);
        if (!fallback_) { shutdown(); return false; }
        // A dedicated empty scene owns the water entity so toggling visibility
        // never touches gltfio renderables in the shared level scene.
        camera_entity_ = utils::EntityManager::get().create();
        cam_ = engine_.createCamera(camera_entity_);
        if (!cam_) { shutdown(); return false; }
        reflection_view_ = engine_.createView();
        if (!reflection_view_) { shutdown(); return false; }
        reflection_view_->setScene(&scene_);
        reflection_view_->setCamera(cam_);
        reflection_view_->setPostProcessingEnabled(false);
        reflection_view_->setShadowingEnabled(false);
        reflection_view_->setDithering(View::Dithering::NONE);
        reflection_view_->setAntiAliasing(View::AntiAliasing::NONE);
        reflection_view_->setFrustumCullingEnabled(true);
        const TextureSampler sampler(TextureSampler::MinFilter::LINEAR, TextureSampler::MagFilter::LINEAR,
                                     TextureSampler::WrapMode::CLAMP_TO_EDGE);
        mi_->setParameter("reflectionMap", fallback_, sampler);
        mi_->setParameter("sceneDepth", fallback_, sampler);
        bind_world_style(mi_,nullptr,fallback_);
        world_style_=nullptr;
        if (material_->hasParameter("refractionParams")) {
            mi_->setParameter("refractionColor",fallback_,sampler);
            mi_->setParameter("refractionDepth",fallback_,sampler);
            mi_->setParameter("refractionParams",filament::math::float4{0.f});
        }
        ready_ = true;
        return true;
    }

    void style_field(filament::Texture* link){
        if(link!=world_style_ && mi_){bind_world_style(mi_,link,fallback_);world_style_=link;}
    }
    bool ready() const noexcept { return ready_; }
    bool active() const noexcept { return visible_ && ready_; }
    bool supports_refraction() const noexcept {
        return material_ && material_->hasParameter("refractionParams");
    }
    void exclude_auxiliary(bool exclude) {
        if (!active() || !entity_) return;
        if (exclude && in_scene_) { scene_.remove(entity_); in_scene_=false; }
        if (!exclude && !in_scene_) { scene_.addEntity(entity_); in_scene_=true; }
    }
    uint32_t reflection_width() const noexcept { return rw_; }
    uint32_t reflection_height() const noexcept { return rh_; }
    bool reflection_rendered_this_frame() const noexcept { return reflection_rendered_this_frame_; }

    void shutdown() {
        if (!ready_ && !material_) return;
        ready_ = false;
        set_enabled(false);
        drop_target();
        if (reflection_view_) { engine_.destroy(reflection_view_); reflection_view_ = nullptr; }
        if (camera_entity_) {
            engine_.destroyCameraComponent(camera_entity_);
            utils::EntityManager::get().destroy(camera_entity_);
            camera_entity_ = {};
            cam_ = nullptr;
        }
        if (entity_) {
            engine_.destroy(entity_);
            utils::EntityManager::get().destroy(entity_);
            entity_ = {};
        }
        if (fallback_) { engine_.destroy(fallback_); fallback_ = nullptr; }
        if (ib_) { engine_.destroy(ib_); ib_ = nullptr; }
        if (vb_) { engine_.destroy(vb_); vb_ = nullptr; }
        if (mi_) { engine_.destroy(mi_); mi_ = nullptr; }
        if (material_) { engine_.destroy(material_); material_ = nullptr; }
    }

    // Adds/removes the water entity from the shared scene. Reflection pass
    // temporarily removes it so water never reflects itself.
    void set_enabled(bool on) {
        if (!ready_ || !entity_) { visible_ = false; return; }
        if (on && !in_scene_) { scene_.addEntity(entity_); in_scene_ = true; }
        if (!on && in_scene_) { scene_.remove(entity_); in_scene_ = false; }
        visible_ = on;
        if (!on) { visible_ = false; reflection_valid_ = false; }
    }

    // Updates transform + material parameters. Must run before ANY renderer.render()
    // in the frame: modifying material descriptors after a render pass starts is
    // rejected by Filament's Vulkan backend.
    bool prepare(const waterengine::runner::SceneWater& cfg, float time_seconds,
                 uint32_t w, uint32_t h, uint64_t frame_index,
                 const filament::math::float3& camera_eye,
                 filament::Texture* scene_depth, bool has_scene_depth,
                 filament::math::float3 sun_dir, filament::math::float4 sun_color,
                 uint64_t simulation_tick=0,filament::Texture* refr_color=nullptr,
                 filament::Texture* refr_depth=nullptr,bool refresh_reflection=true) {
        using namespace filament;
        using namespace filament::math;
        pending_reflection_ = false;
        depth_bound_ = has_scene_depth && scene_depth != nullptr;
        if (!ready_) return false;
        if (!visible_) set_enabled(true);
        if (!visible_) return false;

        // Model transform: local grid spans [-0.5, 0.5] on X/Z; scale to size.
        TransformManager& tm = engine_.getTransformManager();
        auto inst = tm.getInstance(entity_);
        if (inst) {
            const float size_m = float(cfg.size_cm) * .01f;
            mat4f m{};
            m[0][0] = size_m;
            m[1][1] = 1.0f;
            m[2][2] = size_m;
            m[3] = float4{float(cfg.center_x_cm) * .01f, float(cfg.level_cm) * .01f,
                          float(cfg.center_z_cm) * .01f, 1.0f};
            tm.setTransform(inst, m);
        }

        const float water_y = float(cfg.level_cm) * .01f;
        const float opacity = std::clamp(float(cfg.opacity_percent) * .01f, 0.05f, 1.0f);
        const float time = std::fmod(std::max(time_seconds, 0.f), 3600.f);
        const auto lin = [](uint32_t rgb) {
            const auto ch = [](unsigned v) {
                const float c = float(v & 255u) / 255.f;
                return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
            };
            return filament::math::float3{ch(rgb >> 16), ch(rgb >> 8), ch(rgb)};
        };
        const auto body = lin(cfg.color_rgb);
        mi_->setParameter("waterColor", float4{body.x, body.y, body.z, opacity});
        mi_->setParameter("waveParams",
            float4{float(cfg.flow_yaw_deg) * 0.01745329252f,
                   float(cfg.flow_speed_percent) * .01f,
                   std::max(float(cfg.wave_scale_cm) * .01f, 0.1f),
                   float(cfg.wave_amplitude_cm) * .01f});
        mi_->setParameter("waterParams",
            float4{time, float(cfg.reflection_percent) * .01f,
                   float(cfg.ripple_percent) * .01f, float(cfg.foam_percent) * .01f});
        mi_->setParameter("depthParams",
            float4{has_scene_depth ? 1.f : 0.f,
                   std::max(float(cfg.absorption_percent) * .035f, 0.01f), 0.f, 0.f});
        const float len = std::sqrt(sun_dir.x * sun_dir.x + sun_dir.y * sun_dir.y + sun_dir.z * sun_dir.z);
        if (len > 1e-5f) sun_dir /= len;
        mi_->setParameter("sunDir", sun_dir);
        mi_->setParameter("sunColor", sun_color);

        const TextureSampler linear(TextureSampler::MinFilter::LINEAR, TextureSampler::MagFilter::LINEAR,
                                    TextureSampler::WrapMode::CLAMP_TO_EDGE);
        if (has_scene_depth && scene_depth) mi_->setParameter("sceneDepth", scene_depth, linear);
        else mi_->setParameter("sceneDepth", fallback_, linear);

        if (supports_refraction()) {
            const bool refract=refr_color && refr_depth && cfg.refraction_percent>0;
            const TextureSampler nearest(TextureSampler::MinFilter::NEAREST,TextureSampler::MagFilter::NEAREST,
                                         TextureSampler::WrapMode::CLAMP_TO_EDGE);
            mi_->setParameter("refractionColor",refract?refr_color:fallback_,linear);
            mi_->setParameter("refractionDepth",refract?refr_depth:fallback_,nearest);
            std::array<float4,waterengine::runner::scene_water_max_ripples> geometry{};
            std::array<float4,2> strengths{};
            size_t n=0;
            for(const auto& cue:cfg.ripple_sources){
                const auto s=waterengine::runner::sample_water_ripple(cue,simulation_tick);
                if(s.alpha<=0.f || n>=geometry.size())continue;
                geometry[n]={s.x_m,s.z_m,s.radius_m,s.width_m};
                strengths[n/4][n%4]=s.alpha;
                ++n;
            }
            mi_->setParameter("refractionParams",float4{refract?cfg.refraction_percent*.01f:0.f,float(n),0.f,0.f});
            if(n){
                mi_->setParameter("rippleGeometry",geometry.data(),geometry.size());
                mi_->setParameter("rippleStrengths",strengths.data(),strengths.size());
            }
        }
        const bool want_reflection = cfg.reflection_percent > 0 && camera_eye.y > water_y + 0.01f;
        const float rscale = std::clamp(float(cfg.reflection_scale_percent) * .01f, 0.25f, 1.0f);
        const uint32_t want_w = std::max(1u, uint32_t(std::lround(float(w) * rscale)));
        const uint32_t want_h = std::max(1u, uint32_t(std::lround(float(h) * rscale)));
        if (want_reflection && ensure_target(want_w, want_h)) {
            const int interval = std::max(1, cfg.reflection_interval_frames);
            pending_reflection_ = refresh_reflection && (!reflection_valid_ || interval <= 1 ||
                                  (frame_index % uint64_t(interval)) == 0);
            // A newly allocated texture is never read until its first scheduled draw.
            mi_->setParameter("reflectionMap", (reflection_valid_ || pending_reflection_) ? color_ : fallback_, linear);
            pending_water_y_ = water_y;
            pending_clip_plane_ = cfg.reflection_clip_below_water;
        } else {
            mi_->setParameter("reflectionMap", fallback_, linear);
        }
        return true;
    }

    // Renders the mirrored camera pass when prepare() scheduled one. Called
    // from render_scene before the main view draw.
    bool render_reflection_pass(filament::Renderer& renderer, filament::Camera& main_camera) {
        reflection_rendered_this_frame_ = false;
        if (!ready_ || !visible_ || !pending_reflection_ || !target_ || !color_ || !reflection_view_) {
            pending_reflection_ = false;
            return false;
        }
        pending_reflection_ = false;
        render_reflection(renderer, main_camera, pending_water_y_, pending_clip_plane_);
        reflection_valid_ = true;
        reflection_rendered_this_frame_ = true;
        return true;
    }
    bool has_depth_bound() const noexcept { return depth_bound_; }

private:
    filament::Texture* make_pixel_texture(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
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

    bool build_mesh() {
        using namespace filament;
        constexpr uint32_t cells = 72;
        const uint32_t verts = (cells + 1) * (cells + 1);
        const uint32_t indices = cells * cells * 6;
        struct Pos { float x, y, z; };
        auto* v = new Pos[verts];
        for (uint32_t z = 0; z <= cells; ++z) {
            for (uint32_t x = 0; x <= cells; ++x) {
                v[z * (cells + 1) + x] = {
                    float(x) / float(cells) - 0.5f, 0.0f, float(z) / float(cells) - 0.5f};
            }
        }
        auto* idx = new uint16_t[indices];
        uint32_t k = 0;
        for (uint32_t z = 0; z < cells; ++z) {
            for (uint32_t x = 0; x < cells; ++x) {
                const uint16_t a = uint16_t(z * (cells + 1) + x);
                const uint16_t b = uint16_t(a + 1);
                const uint16_t c = uint16_t(a + cells + 1);
                const uint16_t d = uint16_t(c + 1);
                idx[k++] = a; idx[k++] = c; idx[k++] = b;
                idx[k++] = b; idx[k++] = c; idx[k++] = d;
            }
        }
        vb_ = VertexBuffer::Builder().vertexCount(verts).bufferCount(1)
            .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3,
                       offsetof(Pos, x), sizeof(Pos))
            .build(engine_);
        ib_ = IndexBuffer::Builder().indexCount(indices)
            .bufferType(IndexBuffer::IndexType::USHORT).build(engine_);
        if (!vb_ || !ib_) { delete[] v; delete[] idx; return false; }
        vb_->setBufferAt(engine_, 0, {v, sizeof(Pos) * verts,
            [](void* p, size_t, void*) { delete[] static_cast<Pos*>(p); }});
        ib_->setBuffer(engine_, {idx, sizeof(uint16_t) * indices,
            [](void* p, size_t, void*) { delete[] static_cast<uint16_t*>(p); }});

        entity_ = utils::EntityManager::get().create();
        RenderableManager::Builder(1)
            .boundingBox({{-0.5f, -0.05f, -0.5f}, {0.5f, 0.05f, 0.5f}})
            .material(0, mi_)
            .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, vb_, ib_)
            .culling(false)
            .castShadows(false)
            .receiveShadows(false)
            .build(engine_, entity_);
        return true;
    }

    bool ensure_target(uint32_t w, uint32_t h) {
        using namespace filament;
        if (w > 4096 || h > 4096) return false;
        if (target_ && w == rw_ && h == rh_) return true;
        drop_target();
        using F = Texture::InternalFormat;
        using U = Texture::Usage;
        const F cf = Texture::isTextureFormatSupported(engine_, F::RGBA16F) ? F::RGBA16F : F::RGBA8;
        const F df = Texture::isTextureFormatSupported(engine_, F::DEPTH32F) ? F::DEPTH32F : F::DEPTH24;
        color_ = Texture::Builder().width(w).height(h).levels(1).format(cf)
            .usage(U::COLOR_ATTACHMENT | U::SAMPLEABLE).build(engine_);
        depth_ = Texture::Builder().width(w).height(h).levels(1).format(df)
            .usage(U::DEPTH_ATTACHMENT | U::SAMPLEABLE).build(engine_);
        if (!color_ || !depth_) { drop_target(); return false; }
        target_ = RenderTarget::Builder()
            .texture(RenderTarget::AttachmentPoint::COLOR0, color_)
            .texture(RenderTarget::AttachmentPoint::DEPTH, depth_)
            .build(engine_);
        if (!target_) { drop_target(); return false; }
        reflection_view_->setRenderTarget(target_);
        reflection_view_->setViewport({0, 0, w, h});
        rw_ = w; rh_ = h;
        return true;
    }

    void drop_target() {
        if (reflection_view_) reflection_view_->setRenderTarget(nullptr);
        if (target_) { engine_.destroy(target_); target_ = nullptr; }
        if (color_) { engine_.destroy(color_); color_ = nullptr; }
        if (depth_) { engine_.destroy(depth_); depth_ = nullptr; }
        rw_ = rh_ = 0;
        reflection_valid_ = false;
    }

    // Replace the mirrored camera's near plane with the world clip plane
    // y >= water_y (OpenGL clip convention: keep z_clip + w_clip >= 0).
    // Eye-space plane row C_e is derived from the lookAt basis without a full
    // matrix inverse; projection row 2 simply becomes C_e - original row 3.
    static void apply_oblique_water_clip(filament::math::mat4& p,
                                         const filament::math::float3& eye,
                                         filament::math::float3 fwd,
                                         filament::math::float3 up,
                                         double water_y) {
        const auto norm = [](const filament::math::float3& v) {
            const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
            return len > 1e-6f ? v / len : v;
        };
        fwd = norm(fwd);
        up = norm(up);
        const auto cross = [](const filament::math::float3& a, const filament::math::float3& b) {
            return filament::math::float3{a.y * b.z - a.z * b.y,
                                          a.z * b.x - a.x * b.z,
                                          a.x * b.y - a.y * b.x};
        };
        const filament::math::float3 right = norm(cross(fwd, up));
        const filament::math::float3 cam_up = cross(right, fwd);
        // World plane n=(0,1,0), d=-water_y -> eye space (n_e, d + n·eye).
        const double nx = right.y;
        const double ny = cam_up.y;
        const double nz = -fwd.y;
        const double nw = double(eye.y) - water_y;
        p[0][2] = nx;
        p[1][2] = ny;
        p[2][2] = nz + 1.0;
        p[3][2] = nw;
    }

    void render_reflection(filament::Renderer& renderer, filament::Camera& main_camera,
                           float water_y, bool clip_below_water) {
        using namespace filament::math;
        const float3 eye = main_camera.getPosition();
        const float3 fwd = main_camera.getForwardVector();
        const float3 up = main_camera.getUpVector();
        // Horizontal water plane: mirror eye/target across y = water_y, keep
        // the up vector unreflected so the image is not left-right swapped.
        const float3 mirrored_eye{eye.x, 2.0f * water_y - eye.y, eye.z};
        const float3 target = eye + fwd;
        const float3 mirrored_target{target.x, 2.0f * water_y - target.y, target.z};
        mat4 projection = main_camera.getProjectionMatrix();
        if (clip_below_water) {
            apply_oblique_water_clip(projection, mirrored_eye,
                                     mirrored_target - mirrored_eye, up, double(water_y));
        }
        cam_->setCustomProjection(projection, main_camera.getNear(), 400.0);
        cam_->lookAt(mirrored_eye, mirrored_target, up);
        const bool restore_self=in_scene_ && bool(entity_);
        if (restore_self) { scene_.remove(entity_); in_scene_ = false; }
        reflection_view_->setCamera(cam_);
        reflection_view_->setViewport({0, 0, std::max(1u, rw_), std::max(1u, rh_)});
        renderer.render(reflection_view_);
        if (restore_self) { scene_.addEntity(entity_); in_scene_ = true; }
    }

    filament::Engine& engine_;
    filament::Scene& scene_;
    filament::Material* material_ = nullptr;
    filament::MaterialInstance* mi_ = nullptr;
    filament::VertexBuffer* vb_ = nullptr;
    filament::IndexBuffer* ib_ = nullptr;
    filament::View* reflection_view_ = nullptr;
    filament::Camera* cam_ = nullptr;
    utils::Entity camera_entity_{};
    utils::Entity entity_{};
    filament::RenderTarget* target_ = nullptr;
    filament::Texture* color_ = nullptr;
    filament::Texture* depth_ = nullptr;
    filament::Texture* fallback_ = nullptr;
    filament::Texture* world_style_{};
    uint32_t rw_ = 0, rh_ = 0;
    bool ready_ = false, visible_ = false, in_scene_ = false;
    bool reflection_valid_ = false, reflection_rendered_this_frame_ = false;
    bool pending_reflection_ = false, depth_bound_ = false;
    bool pending_clip_plane_ = true;
    float pending_water_y_ = 0.f;
};

} // namespace desktop