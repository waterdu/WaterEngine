#pragma once

#include <filament/Engine.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/RenderableManager.h>
#include <filament/View.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include "probe_box_material_state.hpp"
#include <string_view>
#include <gltfio/FilamentInstance.h>
#include <gltfio/MaterialProvider.h>
#include <algorithm>
#include <memory>

namespace desktop {

// Filament's temporal output dithering perturbs the resolved four-sample
// coverage path on static transparent overlaps. Suppress it only for the
// coverage-enabled main color draw. Do not inherit that override into aux
// views, subsequent scenes or the stock material paths.
class OpticalCoveragePass final {
    using View = filament::View;
    View* view_ = nullptr;
    View::MultiSampleAntiAliasingOptions samples_{};
    View::Dithering dithering_ = View::Dithering::NONE;

public:
    explicit OpticalCoveragePass(View& view, bool active) noexcept {
        if (!active) return;
        view_ = &view;
        samples_ = view.getMultiSampleAntiAliasingOptions();
        dithering_ = view.getDithering();
        auto four = samples_;
        four.enabled = true;
        four.sampleCount = 4;
        view.setMultiSampleAntiAliasingOptions(four);
        if (dithering_ == View::Dithering::TEMPORAL)
            view.setDithering(View::Dithering::NONE);
    }

    ~OpticalCoveragePass() noexcept {
        if (!view_) return;
        if (dithering_ == View::Dithering::TEMPORAL)
            view_->setDithering(dithering_);
        view_->setMultiSampleAntiAliasingOptions(samples_);
    }

    OpticalCoveragePass(const OpticalCoveragePass&) = delete;
    OpticalCoveragePass& operator=(const OpticalCoveragePass&) = delete;
};

// Only specialize simple two-sided dielectrics with explicit IOR. In particular,
// keep authored volume thickness, textured materials and ordinary alpha on gltfio.
class PbrOptics final : public filament::gltfio::MaterialProvider {
    using Key = filament::gltfio::MaterialKey;
    using UV = filament::gltfio::UvMap;
    using Material = filament::Material;
    filament::Engine& engine_;
    std::unique_ptr<MaterialProvider> stock_;
    Material* glass_ = nullptr;
    Material* ice_ = nullptr;
    Material* probe_coat_ = nullptr;
    filament::Texture* neutral_probe_=nullptr;
    using Sampler=filament::TextureSampler;

    static bool raw_probe_label(const char* label) noexcept {
        return label && std::string_view(label).starts_with("WE_RAW_PROBE_");
    }
    static bool boxed_probe_label(const char* label) noexcept {
        return label && std::string_view(label).starts_with("WE_BOX_PROBE_");
    }
    [[nodiscard]] Material* probe_variant() {
        if (!probe_coat_) {
            static constexpr unsigned char bytes[] = {
#include "box_probe_coat.inc"
            };
            probe_coat_=Material::Builder().package(bytes,sizeof bytes).build(engine_);
        }
        if (probe_coat_ && !neutral_probe_) {
            using Tex=filament::Texture;
            neutral_probe_=Tex::Builder().width(1).height(1).levels(1)
                .sampler(Tex::Sampler::SAMPLER_CUBEMAP).format(Tex::InternalFormat::RGBA8).build(engine_);
            if (neutral_probe_) {
                static constexpr std::array<std::uint32_t,6> black{};
                Tex::PixelBufferDescriptor data(black.data(),sizeof(black),Tex::Format::RGBA,Tex::Type::UBYTE);
                neutral_probe_->setImage(engine_,0,0,0,0,1,1,6,std::move(data));
            }
        }
        return neutral_probe_ ? probe_coat_ : nullptr;
    }
    Material* variant(const Key& k,const char* label) {
        using filament::gltfio::AlphaMode;
        if ((boxed_probe_label(label) || raw_probe_label(label)) &&
            k.alphaMode==AlphaMode::OPAQUE && !k.doubleSided && !k.unlit && !k.hasIOR && !k.hasVolume &&
            !k.hasVertexColors && !k.hasBaseColorTexture && !k.hasNormalTexture && !k.hasOcclusionTexture &&
            !k.hasEmissiveTexture && !k.hasMetallicRoughnessTexture && !k.hasTransmissionTexture &&
            !k.hasClearCoat && !k.useSpecularGlossiness && !k.hasSheen && !k.hasSpecular &&
            !k.hasIridescence && !k.hasDispersion && !k.hasRetroreflection && !k.hasAnisotropy &&
            !k.hasDiffuseTransmission && !k.hasTransmission) return probe_variant();
        if (!k.hasIOR || !k.doubleSided || k.unlit || k.hasVolume || k.hasVertexColors ||
            k.hasBaseColorTexture || k.hasNormalTexture || k.hasOcclusionTexture ||
            k.hasEmissiveTexture || k.hasMetallicRoughnessTexture || k.hasTransmissionTexture ||
            k.hasClearCoat || k.useSpecularGlossiness || k.hasSheen || k.hasSpecular ||
            k.hasIridescence || k.hasDispersion || k.hasRetroreflection || k.hasAnisotropy ||
            k.hasDiffuseTransmission) return nullptr;
        if (k.hasTransmission && k.alphaMode==AlphaMode::OPAQUE) {
            static constexpr unsigned char bytes[] = {
#include "glass_slab.inc"
            };
            if (!glass_) glass_=Material::Builder().package(bytes,sizeof bytes).build(engine_);
            return glass_;
        }
        if (!k.hasTransmission && k.alphaMode==AlphaMode::BLEND) {
            static constexpr unsigned char bytes[] = {
#include "ice_coverage.inc"
            };
            if (!ice_) ice_=Material::Builder().package(bytes,sizeof bytes).build(engine_);
            return ice_;
        }
        return nullptr;
    }

public:
    PbrOptics(filament::Engine& engine, MaterialProvider* stock) : engine_(engine),stock_(stock) {}

    filament::MaterialInstance* createMaterialInstance(Key* key,UV* uv,const char* label,
                                                       const char* extras) override {
        auto* mat=variant(*key,label);
        if (!mat) return stock_->createMaterialInstance(key,uv,label,extras);
        filament::gltfio::constrainMaterial(key,uv);
        auto* mi=mat->createInstance(label);
        if (mat==glass_) mi->setParameter("slabThickness",0.f);
        if (mat==probe_coat_) {
            mi->setParameter("rawDirection",raw_probe_label(label)?1.f:0.f);
            bind_box_probe(*mi,{});
        }
        return mi;
    }
    Material* getMaterial(Key* key,UV* uv,const char* label) override {
        if (auto* mat=variant(*key,label)) {
            filament::gltfio::constrainMaterial(key,uv);
            return mat;
        }
        return stock_->getMaterial(key,uv,label);
    }
    bool needsDummyData(filament::VertexAttribute a) const noexcept override {
        return stock_->needsDummyData(a);
    }
    const Material* const* getMaterials() const noexcept override { return stock_->getMaterials(); }
    size_t getMaterialsCount() const noexcept override { return stock_->getMaterialsCount(); }
    void destroyMaterials() override {
        if (glass_) engine_.destroy(glass_);
        if (ice_) engine_.destroy(ice_);
        if (probe_coat_) engine_.destroy(probe_coat_);
        if (neutral_probe_) engine_.destroy(neutral_probe_);
        glass_=ice_=probe_coat_=nullptr;
        neutral_probe_=nullptr;
        stock_->destroyMaterials();
    }

    size_t configure_box_probes(filament::gltfio::FilamentInstance& instance,const BoxProbeMaterialState& state) const {
        if (!probe_coat_) return 0;
        size_t count=0;
        for (std::size_t i=0;i<instance.getMaterialInstanceCount();++i) {
            auto* m=instance.getMaterialInstances()[i];
            if (m->getMaterial()==probe_coat_) {bind_box_probe(*m,state);++count;}
        }
        return count;
    }
    void bind_box_probe(filament::MaterialInstance& m,const BoxProbeMaterialState& state) const {
        using namespace filament;
        static constexpr std::array<const char*,4> loc{"lo0","lo1","lo2","lo3"};
        static constexpr std::array<const char*,4> hic{"hi0","hi1","hi2","hi3"};
        static constexpr std::array<const char*,4> origin{"anchor0","anchor1","anchor2","anchor3"};
        static constexpr std::array<const char*,5> cubes{"probe0","probe1","probe2","probe3","globalProbe"};
        const Sampler sampler(Sampler::MinFilter::LINEAR_MIPMAP_LINEAR,Sampler::MagFilter::LINEAR,Sampler::WrapMode::CLAMP_TO_EDGE);
        m.setParameter("boxEnabled",state.enabled?1.f:0.f);
        m.setParameter("contribution",state.intensity);
        m.setParameter("mipMax",state.mip_max);
        m.setParameter("globalContribution",state.global_lux);
        m.setParameter("globalMipMax",state.global_mip);
        for (std::size_t i=0;i<cubes.size();++i) {
            m.setParameter(cubes[i],state.textures[i]?state.textures[i]:neutral_probe_,sampler);
            if (i<loc.size()) {
                m.setParameter(loc[i],state.lo[i]);
                m.setParameter(hic[i],state.hi[i]);
                m.setParameter(origin[i],state.center[i]);
            }
        }
    }

    bool configure(filament::gltfio::FilamentInstance& instance) const {
        bool coverage=false;
        if (ice_) {
            for (size_t i=0;i<instance.getMaterialInstanceCount();++i)
                if (instance.getMaterialInstances()[i]->getMaterial()==ice_) coverage=true;
        }
        if (!glass_) return coverage;
        auto& rm=engine_.getRenderableManager();
        for (size_t i=0;i<instance.getEntityCount();++i) {
            const auto ri=rm.getInstance(instance.getEntities()[i]);
            if (!ri || rm.getPrimitiveCount(ri)!=1) continue;
            auto* mi=rm.getMaterialInstanceAt(ri,0);
            if (!mi || mi->getMaterial()!=glass_) continue;
            // Thin slab approximation in model units. Never invent a depth for a flat pane.
            const auto h=rm.getAxisAlignedBoundingBox(ri).halfExtent;
            const auto d=std::min({h.x,h.y,h.z});
            if (d>0 && d<=0.25f*std::max({h.x,h.y,h.z}))
                mi->setParameter("slabThickness",2.f*d);
        }
        return coverage;
    }
};

} // namespace desktop
