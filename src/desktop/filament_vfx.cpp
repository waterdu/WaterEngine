#include "filament_vfx.hpp"
#include "style_front_binding.hpp"

#include "filament_kit.hpp"

#include <filament/RenderableManager.h>
#include <filament/TransformManager.h>
#include <math/mat3.h>
#include <math/mat4.h>
#include <math/vec2.h>
#include <math/vec4.h>
#include <utils/EntityManager.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace desktop {
namespace {

using namespace filament;
using namespace filament::math;
namespace vfx = waterengine::vfx;

constexpr float kPi = 3.14159265358979323846f;

struct VfxVertex {
    float3 pos;
    float2 uv;
};

void setEntityTransform(TransformManager& tm, utils::Entity e, const mat4f& m) noexcept {
    auto inst = tm.getInstance(e);
    if (!inst) {
        tm.create(e);
        inst = tm.getInstance(e);
    }
    if (inst) {
        tm.setTransform(inst, m);
    }
}

mat4f offstageMatrix() noexcept {
    return mat4f::translation(float3{0.0f, -100.0f, 0.0f}) * mat4f::scaling(float3{0.001f});
}

mat4f basisFromDirection(float3 dir) noexcept {
    const float lenSq = dot(dir, dir);
    float3 xAxis = (lenSq > 1e-8f) ? (dir / std::sqrt(lenSq)) : float3{1.0f, 0.0f, 0.0f};
    float3 refUp = (std::abs(xAxis.y) < 0.96f) ? float3{0.0f, 1.0f, 0.0f} : float3{0.0f, 0.0f, 1.0f};
    float3 zAxis = normalize(cross(xAxis, refUp));
    float3 yAxis = cross(zAxis, xAxis);
    return mat4f(
        float4{xAxis.x, xAxis.y, xAxis.z, 0.0f},
        float4{yAxis.x, yAxis.y, yAxis.z, 0.0f},
        float4{zAxis.x, zAxis.y, zAxis.z, 0.0f},
        float4{0.0f, 0.0f, 0.0f, 1.0f});
}

mat4f billboardBasis(float3 pos, float3 cameraEye, float rollRad) noexcept {
    float3 toCam = cameraEye - pos;
    const float lenSq = dot(toCam, toCam);
    float3 zAxis = (lenSq > 1e-8f) ? (toCam / std::sqrt(lenSq)) : float3{0.0f, 0.0f, 1.0f};
    float3 refUp = (std::abs(zAxis.y) < 0.96f) ? float3{0.0f, 1.0f, 0.0f} : float3{1.0f, 0.0f, 0.0f};
    float3 xAxis = normalize(cross(refUp, zAxis));
    float3 yAxis = cross(zAxis, xAxis);
    mat4f basis(
        float4{xAxis.x, xAxis.y, xAxis.z, 0.0f},
        float4{yAxis.x, yAxis.y, yAxis.z, 0.0f},
        float4{zAxis.x, zAxis.y, zAxis.z, 0.0f},
        float4{0.0f, 0.0f, 0.0f, 1.0f});
    if (std::abs(rollRad) > 1e-6f) {
        basis = basis * mat4f::rotation(rollRad, float3{0.0f, 0.0f, 1.0f});
    }
    return basis;
}

template <size_t VCount, size_t ICount>
bool uploadGeometry(Engine& engine,
                    const VfxVertex (&vertsSrc)[VCount],
                    const uint16_t (&idxSrc)[ICount],
                    VertexBuffer*& outVb,
                    IndexBuffer*& outIb,
                    uint32_t& outCount) {
    auto* verts = new VfxVertex[VCount];
    auto* idx = new uint16_t[ICount];
    std::copy_n(vertsSrc, VCount, verts);
    std::copy_n(idxSrc, ICount, idx);

    outVb = VertexBuffer::Builder()
        .vertexCount(uint32_t(VCount))
        .bufferCount(1)
        .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3,
                   offsetof(VfxVertex, pos), sizeof(VfxVertex))
        .attribute(VertexAttribute::UV0, 0, VertexBuffer::AttributeType::FLOAT2,
                   offsetof(VfxVertex, uv), sizeof(VfxVertex))
        .build(engine);
    outIb = IndexBuffer::Builder()
        .indexCount(uint32_t(ICount))
        .bufferType(IndexBuffer::IndexType::USHORT)
        .build(engine);
    if (!outVb || !outIb) {
        delete[] verts;
        delete[] idx;
        return false;
    }
    outVb->setBufferAt(engine, 0, {verts, sizeof(VfxVertex) * VCount,
        [](void* p, size_t, void*) { delete[] static_cast<VfxVertex*>(p); }});
    outIb->setBuffer(engine, {idx, sizeof(uint16_t) * ICount,
        [](void* p, size_t, void*) { delete[] static_cast<uint16_t*>(p); }});
    outCount = uint32_t(ICount);
    return true;
}

bool uploadDynamicGeometry(Engine& engine,
                           const std::vector<VfxVertex>& vertsSrc,
                           const std::vector<uint16_t>& idxSrc,
                           VertexBuffer*& outVb,
                           IndexBuffer*& outIb,
                           uint32_t& outCount) {
    auto* verts = new VfxVertex[vertsSrc.size()];
    auto* idx = new uint16_t[idxSrc.size()];
    std::copy(vertsSrc.begin(), vertsSrc.end(), verts);
    std::copy(idxSrc.begin(), idxSrc.end(), idx);

    outVb = VertexBuffer::Builder()
        .vertexCount(uint32_t(vertsSrc.size()))
        .bufferCount(1)
        .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3,
                   offsetof(VfxVertex, pos), sizeof(VfxVertex))
        .attribute(VertexAttribute::UV0, 0, VertexBuffer::AttributeType::FLOAT2,
                   offsetof(VfxVertex, uv), sizeof(VfxVertex))
        .build(engine);
    outIb = IndexBuffer::Builder()
        .indexCount(uint32_t(idxSrc.size()))
        .bufferType(IndexBuffer::IndexType::USHORT)
        .build(engine);
    if (!outVb || !outIb) {
        delete[] verts;
        delete[] idx;
        return false;
    }
    outVb->setBufferAt(engine, 0, {verts, sizeof(VfxVertex) * vertsSrc.size(),
        [](void* p, size_t, void*) { delete[] static_cast<VfxVertex*>(p); }});
    outIb->setBuffer(engine, {idx, sizeof(uint16_t) * idxSrc.size(),
        [](void* p, size_t, void*) { delete[] static_cast<uint16_t*>(p); }});
    outCount = uint32_t(idxSrc.size());
    return true;
}

} // namespace

bool FilamentVfxRenderer::build_shared_geometries(bool prisms, bool slash_triple) {
    // 1. Unit XY Quad centered at origin [-0.5, +0.5].
    {
        const VfxVertex v[4] = {
            {{-0.5f, -0.5f, 0.0f}, {0.0f, 1.0f}},
            {{ 0.5f, -0.5f, 0.0f}, {1.0f, 1.0f}},
            {{ 0.5f,  0.5f, 0.0f}, {1.0f, 0.0f}},
            {{-0.5f,  0.5f, 0.0f}, {0.0f, 0.0f}},
        };
        const uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
        if (!uploadGeometry(*engine_, v, idx, geom_quad_.vb, geom_quad_.ib, geom_quad_.index_count)) return false;
    }

    // 2. Crossed volumetric ribbon along +X in [0, 1], half-width 0.5 in Y and Z.
    {
        const VfxVertex v[8] = {
            // Vertical plane (XY)
            {{0.0f, -0.5f, 0.0f}, {0.0f, 0.0f}},
            {{1.0f, -0.5f, 0.0f}, {1.0f, 0.0f}},
            {{1.0f,  0.5f, 0.0f}, {1.0f, 1.0f}},
            {{0.0f,  0.5f, 0.0f}, {0.0f, 1.0f}},
            // Horizontal plane (XZ)
            {{0.0f, 0.0f, -0.5f}, {0.0f, 0.0f}},
            {{1.0f, 0.0f, -0.5f}, {1.0f, 0.0f}},
            {{1.0f, 0.0f,  0.5f}, {1.0f, 1.0f}},
            {{0.0f, 0.0f,  0.5f}, {0.0f, 1.0f}},
        };
        const uint16_t idx[12] = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
        if (!uploadGeometry(*engine_, v, idx, geom_ribbon_.vb, geom_ribbon_.ib, geom_ribbon_.index_count)) return false;
    }

    // 3. Ring (32-seg annulus in XZ plane, innerR=0.84, outerR=1.0).
    {
        constexpr int kSegs = 32;
        std::vector<VfxVertex> v(kSegs * 2);
        std::vector<uint16_t> idx(kSegs * 6);
        for (int i = 0; i < kSegs; ++i) {
            const float a = 2.0f * kPi * float(i) / float(kSegs);
            const float ca = std::cos(a), sa = std::sin(a);
            v[i * 2 + 0] = {{0.84f * ca, 0.015f, 0.84f * sa}, {0.0f, float(i) / float(kSegs)}};
            v[i * 2 + 1] = {{1.00f * ca, 0.015f, 1.00f * sa}, {1.0f, float(i) / float(kSegs)}};
            const uint16_t c0 = uint16_t(i * 2);
            const uint16_t n0 = uint16_t(((i + 1) % kSegs) * 2);
            idx[i * 6 + 0] = c0;
            idx[i * 6 + 1] = n0;
            idx[i * 6 + 2] = uint16_t(c0 + 1);
            idx[i * 6 + 3] = uint16_t(c0 + 1);
            idx[i * 6 + 4] = n0;
            idx[i * 6 + 5] = uint16_t(n0 + 1);
        }
        if (!uploadDynamicGeometry(*engine_, v, idx, geom_ring_.vb, geom_ring_.ib, geom_ring_.index_count)) return false;
    }

    // 4. Crescent slash arc (32-seg tapered arc in XZ plane).
    {
        constexpr int kSegs = 32;
        std::vector<VfxVertex> v(kSegs * 2);
        std::vector<uint16_t> idx((kSegs - 1) * 6);
        for (int i = 0; i < kSegs; ++i) {
            const float u = float(i) / float(kSegs - 1);
            const float a = (u - 0.5f) * 4.2f;
            const float r = 1.0f - 0.14f * std::sin(kPi * u);
            const float ca = std::cos(a), sa = std::sin(a);
            v[i * 2 + 0] = {{r * ca, 0.015f, r * sa}, {0.0f, u}};
            v[i * 2 + 1] = {{1.0f * ca, 0.015f, 1.0f * sa}, {1.0f, u}};
            if (i + 1 < kSegs) {
                const uint16_t c0 = uint16_t(i * 2);
                const uint16_t n0 = uint16_t((i + 1) * 2);
                idx[i * 6 + 0] = c0;
                idx[i * 6 + 1] = n0;
                idx[i * 6 + 2] = uint16_t(c0 + 1);
                idx[i * 6 + 3] = uint16_t(c0 + 1);
                idx[i * 6 + 4] = n0;
                idx[i * 6 + 5] = uint16_t(n0 + 1);
            }
        }
        if (!uploadDynamicGeometry(*engine_, v, idx, geom_crescent_.vb, geom_crescent_.ib, geom_crescent_.index_count)) return false;
    }

    // Three visual-only tapered streaks in one shared XZ mesh.
    if (slash_triple) {
        constexpr int segments = 24;
        std::vector<VfxVertex> v;
        std::vector<uint16_t> idx;
        v.reserve(3*segments*2); idx.reserve(3*(segments-1)*6);
        for (int lane=0; lane<3; ++lane) {
            const float side=float(lane-1);
            for (int i=0; i<segments; ++i) {
                const float u=float(i)/float(segments-1);
                const float a=(u-.5f)*(2.75f-.18f*side)+side*.11f;
                const float taper=std::sin(kPi*u);
                const float radius=.79f+.205f*side+.043f*side*(u-.5f);
                const float inner=radius-(.102f-.016f*std::abs(side))*taper;
                const float y=.018f+side*.035f;
                const float ca=std::cos(a),sa=std::sin(a);
                const auto n=uint16_t(v.size());
                v.push_back({{inner*ca,y,inner*sa},{0.f,u}});
                v.push_back({{radius*ca,y,radius*sa},{1.f,u}});
                if (i+1<segments) idx.insert(idx.end(),{n,uint16_t(n+2),uint16_t(n+1),
                                                       uint16_t(n+1),uint16_t(n+2),uint16_t(n+3)});
            }
        }
        if (!uploadDynamicGeometry(*engine_,v,idx,geom_slash_triple_.vb,geom_slash_triple_.ib,
                                   geom_slash_triple_.index_count)) return false;
    }

    // 5. Unit Octahedron (for cores, shards, shields, impact bursts).
    {
        const float3 pTop{0, 1.0f, 0}, pBot{0, -1.0f, 0};
        const float3 p0{1, 0, 0}, p1{0, 0, 1}, p2{-1, 0, 0}, p3{0, 0, -1};
        const float3 tris[8][3] = {
            {pTop, p1, p0}, {pTop, p2, p1}, {pTop, p3, p2}, {pTop, p0, p3},
            {pBot, p0, p1}, {pBot, p1, p2}, {pBot, p2, p3}, {pBot, p3, p0},
        };
        VfxVertex v[24];
        uint16_t idx[24];
        for (int f = 0; f < 8; ++f) {
            for (int k = 0; k < 3; ++k) {
                const int vi = f * 3 + k;
                v[vi] = {tris[f][k], {k == 1 ? 1.0f : 0.0f, k == 2 ? 1.0f : 0.0f}};
                idx[vi] = uint16_t(vi);
            }
        }
        if (!uploadGeometry(*engine_, v, idx, geom_octa_.vb, geom_octa_.ib, geom_octa_.index_count)) return false;
    }

    // 6. Disc (16-seg filled disc in XZ plane).
    {
        constexpr int kSegs = 16;
        std::vector<VfxVertex> v(kSegs + 1);
        std::vector<uint16_t> idx(kSegs * 3);
        v[0] = {{0.0f, 0.01f, 0.0f}, {0.5f, 0.5f}};
        for (int i = 0; i < kSegs; ++i) {
            const float a = 2.0f * kPi * float(i) / float(kSegs);
            const float ca = std::cos(a), sa = std::sin(a);
            v[i + 1] = {{ca, 0.01f, sa}, {0.5f + 0.5f * ca, 0.5f + 0.5f * sa}};
            idx[i * 3 + 0] = 0;
            idx[i * 3 + 1] = uint16_t(i + 1);
            idx[i * 3 + 2] = uint16_t(((i + 1) % kSegs) + 1);
        }
        if (!uploadDynamicGeometry(*engine_, v, idx, geom_disc_.vb, geom_disc_.ib, geom_disc_.index_count)) return false;
    }


    // Thin tapered bands on the two authoritative polygon rims, not a solid
    // glowing volume that can wash out the camera. No point extends past
    // the same Q14 footprint used by the simulation.
    if (prisms) {
        constexpr std::array<int,4> sides{4,6,8,12};
        for (size_t topo=0;topo<sides.size();++topo) {
            const int n=sides[topo], width=n*2;
            std::vector<VfxVertex> v;
            std::vector<uint16_t> idx;
            v.reserve(size_t(width*2));
            idx.reserve(size_t(n*12));
            for (int cap=0;cap<2;++cap) {
                const float y=cap ? 1.f : -1.f;
                const float edge_uv=cap ? .5f : .085f;
                for (int i=0;i<n;++i) {
                    const auto angle=2.0*3.14159265358979323846*i/n;
                    const auto x=float(std::round(std::cos(angle)*16384.)/16384.);
                    const auto z=float(std::round(std::sin(angle)*16384.)/16384.);
                    v.push_back({{x*.93f,y,z*.93f},{0,float(i)/n}});
                    v.push_back({{x,y,z},{edge_uv,float(i)/n}});
                }
            }
            const auto tri=[&](int a,int b,int c) {
                idx.push_back(uint16_t(a)); idx.push_back(uint16_t(b)); idx.push_back(uint16_t(c));
            };
            for (int cap=0;cap<2;++cap) for (int i=0;i<n;++i) {
                const int a=cap*width+2*i,b=cap*width+2*((i+1)%n);
                tri(a,b,a+1); tri(a+1,b,b+1);
            }
            auto& mesh=geom_prisms_[topo];
            if (!uploadDynamicGeometry(*engine_,v,idx,mesh.vb,mesh.ib,mesh.index_count)) return false;
        }
    }
    return true;
}

bool FilamentVfxRenderer::allocate_subpool(SubPool& pool, const SharedGeometry& geom, size_t capacity) {
    pool.slots.reserve(capacity);
    auto& tm = engine_->getTransformManager();
    const mat4f hidden = offstageMatrix();

    for (size_t i = 0; i < capacity; ++i) {
        MaterialInstance* mi = material_->createInstance();
        if (!mi) return false;
        mi->setParameter("baseColorMap", fallback_white_, sampler_);
        mi->setParameter("colorFactor", float4{1.0f, 1.0f, 1.0f, 1.0f});
        mi->setParameter("emissiveColor", float3{0.0f, 0.0f, 0.0f});
        mi->setParameter("uvTransform", float4{1.0f, 1.0f, 0.0f, 0.0f});
        mi->setParameter("vfxParams", float4{0.0f, 0.0f, 0.0f, 0.0f});

        utils::Entity ent = utils::EntityManager::get().create();
        RenderableManager::Builder(1)
            .boundingBox({{0.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 2.0f}})
            .material(0, mi)
            .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, geom.vb, geom.ib, 0, geom.index_count)
            .culling(false)
            .priority(5)
            .build(*engine_, ent);
        setEntityTransform(tm, ent, hidden);
        scene_->addEntity(ent);
        mi->setParameter("fxSceneDepth",fallback_white_,sampler_);
        bind_world_style(mi,nullptr,fallback_white_);
        pool.slots.push_back(PoolSlot{ent, mi});
    }
    pool.used = 0;
    return true;
}

bool FilamentVfxRenderer::init(Engine& engine,
                               Scene& scene,
                               const std::string& material_path,
                               Texture* fallback_white,
                               FilamentVfxPoolConfig cfg) {
    shutdown();
    if (!fallback_white) return false;

    engine_ = &engine;
    scene_ = &scene;
    fallback_white_ = fallback_white;
    textures_.fill(nullptr);
    textures_[0] = fallback_white_;
    sampler_ = TextureSampler(TextureSampler::MinFilter::LINEAR,
                              TextureSampler::MagFilter::LINEAR,
                              TextureSampler::WrapMode::CLAMP_TO_EDGE);

    material_ = loadMaterialFile(*engine_, material_path);
    if (!material_) {
        shutdown();
        return false;
    }

    if (!build_shared_geometries(cfg.prism_capacity>0,cfg.slash_triple_capacity>0) ||
        !allocate_subpool(pool_billboard_, geom_quad_, cfg.billboard_capacity) ||
        !allocate_subpool(pool_trail_, geom_ribbon_, cfg.trail_capacity) ||
        !allocate_subpool(pool_beam_, geom_ribbon_, cfg.beam_capacity) ||
        !allocate_subpool(pool_quad_, geom_quad_, cfg.quad_capacity) ||
        !allocate_subpool(pool_ring_, geom_ring_, cfg.ring_capacity) ||
        !allocate_subpool(pool_crescent_, geom_crescent_, cfg.crescent_capacity) ||
        (cfg.slash_triple_capacity && !allocate_subpool(pool_slash_triple_, geom_slash_triple_, cfg.slash_triple_capacity)) ||
        !allocate_subpool(pool_octa_, geom_octa_, cfg.octahedron_capacity) ||
        !allocate_subpool(pool_disc_, geom_disc_, cfg.disc_capacity)) {
        shutdown();
        return false;
    }

    if (cfg.prism_capacity) for (size_t i=0;i<pool_prisms_.size();++i) {
        if (!allocate_subpool(pool_prisms_[i],geom_prisms_[i],cfg.prism_capacity)) {
            shutdown();
            return false;
        }
    }
    initialized_ = true;
    return true;
}

bool FilamentVfxRenderer::set_texture_slot(uint16_t slot, Texture* texture) noexcept {
    if (slot == 0 || slot >= kMaxTextureSlots) return false;
    textures_[slot] = texture;
    return true;
}

void FilamentVfxRenderer::apply_material_params(PoolSlot& slot, const vfx::VfxDrawItem& item) noexcept {
    const uint16_t wanted = (item.texture_slot < kMaxTextureSlots && textures_[item.texture_slot] != nullptr)
        ? item.texture_slot
        : uint16_t{0};
    if (slot.bound_texture_slot != wanted) {
        slot.mi->setParameter("baseColorMap", textures_[wanted], sampler_);
        slot.bound_texture_slot = wanted;
    }
    slot.mi->setParameter("colorFactor", float4{item.color.r, item.color.g, item.color.b, item.color.a});
    slot.mi->setParameter("emissiveColor", float3{item.emissive.x, item.emissive.y, item.emissive.z});
    slot.mi->setParameter("uvTransform", float4{item.uv_scale_x, item.uv_scale_y, item.uv_offset_x, item.uv_offset_y});
    slot.mi->setParameter("vfxParams", float4{
        item.blend == vfx::BlendMode::Additive ? 1.0f : 0.0f,
        static_cast<float>(item.falloff),
        item.normalized_age,
        0.0f
    });
}

void FilamentVfxRenderer::bind_style_field(filament::Texture* field) noexcept {
    if(!initialized_)return;
    if(!field&&!style_field_)return;
    const auto bind=[&](SubPool& pool){
        const auto count=field?pool.used:pool.slots.size();
        for(size_t i=0;i<count;++i){
            auto& slot=pool.slots[i];
            if(slot.bound_style!=field){bind_world_style(slot.mi,field,fallback_white_);slot.bound_style=field;}
        }
    };
    for(auto* pool:{&pool_billboard_,&pool_trail_,&pool_beam_,&pool_quad_,&pool_ring_,
                    &pool_crescent_,&pool_slash_triple_,&pool_octa_,&pool_disc_})bind(*pool);
    for(auto& pool:pool_prisms_)bind(pool);
    style_field_=field;
}
void FilamentVfxRenderer::bind_soft_depth(filament::Texture* depth) noexcept {
    if(!initialized_)return;
    const TextureSampler nearest(TextureSampler::MinFilter::NEAREST,TextureSampler::MagFilter::NEAREST,
                                 TextureSampler::WrapMode::CLAMP_TO_EDGE);
    const auto bind=[&](SubPool& pool) {
        for(size_t i=0;i<pool.used;++i) {
            auto& s=pool.slots[i];
            auto* tex=depth && s.soft_depth_m>0.f ? depth : fallback_white_;
            const float range=tex==depth ? s.soft_depth_m : 0.f;
            if(s.bound_depth!=tex || (depth && s.soft_depth_m>0.f)){
                s.mi->setParameter("fxSceneDepth",tex,nearest);
                s.bound_depth=tex;
            }
            if(s.bound_soft_m!=range) {
                s.mi->setParameter("fxSoftMeters",range);
                s.bound_soft_m=range;
            }
        }
    };
    for(auto* pool:{&pool_billboard_,&pool_trail_,&pool_beam_,&pool_quad_,&pool_ring_,
                    &pool_crescent_,&pool_slash_triple_,&pool_octa_,&pool_disc_})bind(*pool);
    for(auto& pool:pool_prisms_)bind(pool);
}
FilamentVfxStats FilamentVfxRenderer::sync(std::span<const vfx::VfxDrawItem> items, float3 camera_eye) noexcept {
    wants_soft_depth_=false;
    FilamentVfxStats stats{};
    if (!initialized_ || !engine_) return stats;

    pool_billboard_.used = 0;
    pool_trail_.used = 0;
    pool_beam_.used = 0;
    pool_quad_.used = 0;
    pool_ring_.used = 0;
    pool_crescent_.used = 0;
    pool_slash_triple_.used = 0;
    pool_octa_.used = 0;
    pool_disc_.used = 0;
    for (auto& p:pool_prisms_) p.used=0;

    auto& tm = engine_->getTransformManager();
    auto& rm = engine_->getRenderableManager();

    for (const auto& item : items) {
        if (item.color.a <= 1e-4f) continue;

        SubPool* target = nullptr;
        switch (item.primitive) {
            case vfx::PrimitiveKind::Billboard:
                target = &pool_billboard_;
                break;
            case vfx::PrimitiveKind::Trail:
                target = &pool_trail_;
                break;
            case vfx::PrimitiveKind::Beam:
                target = &pool_beam_;
                break;
            case vfx::PrimitiveKind::Mesh:
                switch (item.shape) {
                    case vfx::MeshShape::Quad:       target = &pool_quad_; break;
                    case vfx::MeshShape::Ring:       target = &pool_ring_; break;
                    case vfx::MeshShape::Crescent:   target = &pool_crescent_; break;
                    case vfx::MeshShape::SlashTriple:target = &pool_slash_triple_; break;
                    case vfx::MeshShape::Octahedron: target = &pool_octa_; break;
                    case vfx::MeshShape::Disc:       target = &pool_disc_; break;
                    case vfx::MeshShape::Prism4:     target = &pool_prisms_[0]; break;
                    case vfx::MeshShape::Prism6:     target = &pool_prisms_[1]; break;
                    case vfx::MeshShape::Prism8:     target = &pool_prisms_[2]; break;
                    case vfx::MeshShape::Prism12:    target = &pool_prisms_[3]; break;
                }
                break;
        }

        if (!target || target->used >= target->slots.size()) {
            ++stats.dropped;
            continue;
        }

        PoolSlot& slot = target->slots[target->used++];
        const float3 pos{item.position.x, item.position.y, item.position.z};
        const float3 dir{item.direction.x, item.direction.y, item.direction.z};
        const float3 scl{item.scale.x, item.scale.y, item.scale.z};

        mat4f xform{};
        if (item.primitive == vfx::PrimitiveKind::Billboard) {
            xform = mat4f::translation(pos) *
                    billboardBasis(pos, camera_eye, item.euler_rad.z + item.euler_rad.y) *
                    mat4f::scaling(float3{scl.x, scl.y, 1.0f});
        } else if (item.primitive == vfx::PrimitiveKind::Trail || item.primitive == vfx::PrimitiveKind::Beam) {
            const float len = (item.length > 0.0f) ? item.length : std::max(0.01f, scl.x);
            xform = mat4f::translation(pos) *
                    basisFromDirection(dir) *
                    mat4f::scaling(float3{len, scl.y, scl.z});
        } else {
            const auto& q=item.rotation_xyzw;
            const auto rotation=(q[0] || q[1] || q[2] || q[3])
                ? mat4f{normalize(quatf{q[3],q[0],q[1],q[2]})}
                : mat4f::rotation(item.euler_rad.z, float3{0.0f, 0.0f, 1.0f}) *
                  mat4f::rotation(item.euler_rad.x, float3{1.0f, 0.0f, 0.0f}) *
                  mat4f::rotation(item.euler_rad.y, float3{0.0f, 1.0f, 0.0f});
            xform = mat4f::translation(pos) * rotation * mat4f::scaling(scl);
        }

        const uint8_t layer=item.main_view_only?main_only_vfx_layer:uint8_t{1};
        if(layer!=slot.layer_mask){
            rm.setLayerMask(rm.getInstance(slot.entity),uint8_t(1u|main_only_vfx_layer),layer);
            slot.layer_mask=layer;
        }
        slot.soft_depth_m=item.soft_depth_m;
        wants_soft_depth_|=item.soft_depth_m>0.f;
        apply_material_params(slot, item);
        setEntityTransform(tm, slot.entity, xform);
        ++stats.rendered;
    }

    const mat4f hidden = offstageMatrix();
    auto hideUnused = [&](SubPool& pool) {
        for (size_t i = pool.used; i < pool.slots.size(); ++i) {
            setEntityTransform(tm, pool.slots[i].entity, hidden);
        }
    };
    hideUnused(pool_billboard_);
    hideUnused(pool_trail_);
    hideUnused(pool_beam_);
    hideUnused(pool_quad_);
    hideUnused(pool_ring_);
    hideUnused(pool_crescent_);
    hideUnused(pool_slash_triple_);
    hideUnused(pool_octa_);
    hideUnused(pool_disc_);
    for (auto& p:pool_prisms_) hideUnused(p);

    return stats;
}

void FilamentVfxRenderer::hide_all() noexcept {
    wants_soft_depth_=false;
    if (!initialized_ || !engine_) return;
    auto& tm = engine_->getTransformManager();
    const mat4f hidden = offstageMatrix();
    auto hidePool = [&](SubPool& pool) {
        pool.used = 0;
        for (auto& s : pool.slots) {
            setEntityTransform(tm, s.entity, hidden);
        }
    };
    hidePool(pool_billboard_);
    hidePool(pool_trail_);
    hidePool(pool_beam_);
    hidePool(pool_quad_);
    hidePool(pool_ring_);
    hidePool(pool_crescent_);
    hidePool(pool_slash_triple_);
    hidePool(pool_octa_);
    hidePool(pool_disc_);
    for (auto& p:pool_prisms_) hidePool(p);
}

void FilamentVfxRenderer::destroy_subpool(SubPool& pool) noexcept {
    if (!engine_) {
        pool.slots.clear();
        pool.used = 0;
        return;
    }
    for (auto& s : pool.slots) {
        if (!s.entity.isNull()) {
            if (scene_) scene_->remove(s.entity);
            engine_->destroy(s.entity);
            utils::EntityManager::get().destroy(s.entity);
            s.entity = utils::Entity{};
        }
        if (s.mi) {
            engine_->destroy(s.mi);
            s.mi = nullptr;
        }
    }
    pool.slots.clear();
    pool.used = 0;
}

void FilamentVfxRenderer::destroy_geometry(SharedGeometry& geom) noexcept {
    if (!engine_) return;
    if (geom.vb) { engine_->destroy(geom.vb); geom.vb = nullptr; }
    if (geom.ib) { engine_->destroy(geom.ib); geom.ib = nullptr; }
    geom.index_count = 0;
}

void FilamentVfxRenderer::shutdown() noexcept {
    destroy_subpool(pool_billboard_);
    destroy_subpool(pool_trail_);
    destroy_subpool(pool_beam_);
    destroy_subpool(pool_quad_);
    destroy_subpool(pool_ring_);
    destroy_subpool(pool_crescent_);
    destroy_subpool(pool_slash_triple_);
    destroy_subpool(pool_octa_);
    destroy_subpool(pool_disc_);
    for (auto& p:pool_prisms_) destroy_subpool(p);

    destroy_geometry(geom_quad_);
    destroy_geometry(geom_ribbon_);
    destroy_geometry(geom_ring_);
    destroy_geometry(geom_crescent_);
    destroy_geometry(geom_slash_triple_);
    destroy_geometry(geom_octa_);
    destroy_geometry(geom_disc_);
    for (auto& mesh:geom_prisms_) destroy_geometry(mesh);

    if (engine_ && material_) {
        engine_->destroy(material_);
        material_ = nullptr;
    }
    textures_.fill(nullptr);
    fallback_white_ = nullptr;
    scene_ = nullptr;
    engine_ = nullptr;
    initialized_ = false;
}

} // namespace desktop
