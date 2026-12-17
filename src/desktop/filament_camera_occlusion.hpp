#pragma once

#include "waterengine/runner/camera_occlusion.hpp"
#include <filament/Engine.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/RenderableManager.h>
#include <filament/TransformManager.h>
#include <gltfio/FilamentAsset.h>
#include <gltfio/FilamentInstance.h>
#include <math/mat4.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <utility>
#include <vector>

namespace desktop {

// Calls must stay on the render thread and clear() must precede GLB teardown.
class FilamentCameraOcclusion {
    using Point=waterengine::runner::CameraPoint;
    using Box=waterengine::runner::CameraOcclusionBox;
    using Conf=waterengine::runner::CameraOcclusionConfig;
    using Float4=filament::math::float4;
    using Matrix=filament::math::mat4f;
    using Mat=filament::MaterialInstance;
    using RInstance=filament::RenderableManager::Instance;
    struct Primitive { size_t index; Mat* original; Mat* fade; Float4 factor; };
    struct Entry {
        std::string name;
        utils::Entity entity;
        RInstance renderable;
        Box local;
        std::vector<Primitive> primitives;
        waterengine::runner::CameraOcclusionFade state{};
        bool swapped=false, marked=false;
    };
public:
    explicit FilamentCameraOcclusion(filament::Engine& e): engine_(e) {}
    ~FilamentCameraOcclusion() { clear(); }
    FilamentCameraOcclusion(const FilamentCameraOcclusion&)=delete;
    void clear() noexcept {
        restore();
        for (const auto& e: nodes_) for (const auto& p:e.primitives) engine_.destroy(p.fade);
        nodes_.clear();
        config_=nullptr;
    }
    void restore() noexcept {
        auto& rm=engine_.getRenderableManager();
        for (auto& e:nodes_) {
            if (e.swapped) for (const auto& p:e.primitives)
                rm.setMaterialInstanceAt(e.renderable,p.index,p.original);
            e.state={};
            e.swapped=false;
            e.marked=false;
        }
        previous_.reset();
    }

    // The GLB variant is briefly applied before the first image. On any
    // invalid mapping, restore all original primitive materials and disable.
    std::string_view bind(filament::gltfio::FilamentAsset& a,const Conf& c) {
        clear();
        if (!c.enabled || c.nodes.empty()) return {};
        auto* inst=a.getInstance();
        if (!inst) return "missing_asset_instance";
        std::optional<size_t> variant;
        for (size_t i=0;i<inst->getMaterialVariantCount();++i)
            if (const auto* name=inst->getMaterialVariantName(i);name && std::string_view(name)=="WaterEngineCameraFade") {
                if (variant) return "ambiguous_fade_variant";
                variant=i;
            }
        if (!variant) return "missing_fade_variant";
        auto& rm=engine_.getRenderableManager();
        std::vector<Entry> entries;
        entries.reserve(c.nodes.size());
        for (const auto& name:c.nodes) {
            utils::Entity match[2]{};
            if (a.getEntitiesByName(name.c_str(),match,2)!=1) return "missing_or_ambiguous_node";
            const auto r=rm.getInstance(match[0]);
            if (!r || !rm.getPrimitiveCount(r) || rm.getPrimitiveCount(r)>4) return "non_renderable_or_complex_node";
            const auto& box=rm.getAxisAlignedBoundingBox(r);
            const auto lo=box.getMin(),hi=box.getMax();
            // Planar opaque surfaces can be specified by a tight sub-centimeter slab.
            Box local{{lo.x-.002,lo.y-.002,lo.z-.002},{hi.x+.002,hi.y+.002,hi.z+.002}};
            if (!waterengine::runner::valid_occlusion_box(local)) return "invalid_bounds";
            entries.push_back(Entry{name,match[0],r,local,{}});
        }
        struct Saved { RInstance r; size_t i; Mat* original; Entry* target; };
        std::vector<Saved> originals;
        for (size_t j=0;j<a.getRenderableEntityCount();++j) {
            const auto entity=a.getRenderableEntities()[j];
            const auto r=rm.getInstance(entity);
            if (!r) continue;
            auto want=std::find_if(entries.begin(),entries.end(),[entity](const auto& e){return e.entity==entity;});
            auto* target=want==entries.end()?nullptr:&*want;
            for (size_t i=0;i<rm.getPrimitiveCount(r);++i)
                originals.push_back({r,i,rm.getMaterialInstanceAt(r,i),target});
        }
        std::vector<Mat*> variants(originals.size());
        inst->applyMaterialVariant(*variant);
        // Restore first. Afterwards validation or allocation cannot leave the GLB
        // in some intermediate appearance to be submitted by a fallback frame.
        for (size_t j=0;j<originals.size();++j) {
            const auto& s=originals[j];
            variants[j]=rm.getMaterialInstanceAt(s.r,s.i);
            if (variants[j]!=s.original) rm.setMaterialInstanceAt(s.r,s.i,s.original);
        }
        for (size_t j=0;j<originals.size();++j) {
            const auto& s=originals[j]; auto* m=variants[j];
            if (!s.target) {
                if (m!=s.original) return "unregistered_variant_target";
                continue;
            }
            using filament::BlendingMode;
            if (!m || m==s.original || !s.original) return "incomplete_fade_variant";
            const auto blend=m->getMaterial()->getBlendingMode();
            if ((blend!=BlendingMode::TRANSPARENT && blend!=BlendingMode::FADE) ||
                s.original->getMaterial()->getBlendingMode()!=BlendingMode::OPAQUE ||
                !m->getMaterial()->hasParameter("baseColorFactor") ||
                !s.original->getMaterial()->hasParameter("baseColorFactor"))
                return "incompatible_fade_material";
            const auto factor=m->getParameter<Float4>("baseColorFactor");
            const auto normal=s.original->getParameter<Float4>("baseColorFactor");
            if (!std::isfinite(factor.a) || factor.a<=0 || factor.a>1 ||
                length(factor-normal)>.0001f) return "variant_changes_base_factor";
        }
        nodes_=std::move(entries);
        // vector move preserves entry pointers with the same allocator.
        for (size_t j=0;j<originals.size();++j) {
            const auto& s=originals[j];
            if (!s.target) continue;
            auto* faded=Mat::duplicate(variants[j]);
            if (!faded) { clear(); return "material_instance_allocation_failed"; }
            s.target->primitives.push_back({s.i,s.original,faded,variants[j]->getParameter<Float4>("baseColorFactor")});
        }
        config_=&c;
        return {};
    }

    void update(Point eye,Point actor,unsigned visible_probes,uint64_t step,bool diagnostics) {
        using waterengine::runner::sight_intersects_box;
        if (!config_ || (previous_ && *previous_==step)) return;
        const auto ticks=!previous_ || step<*previous_ ? 1 : std::min<uint64_t>(4,step-*previous_);
        previous_=step;
        const auto& c=*config_;
        auto& rm=engine_.getRenderableManager();
        auto& tm=engine_.getTransformManager();
        const auto world_points=std::array{vec(eye),vec({actor.x,actor.y+c.heights_cm[0]*.01,actor.z}),
            vec({actor.x,actor.y+c.heights_cm[1]*.01,actor.z}),vec({actor.x,actor.y+c.heights_cm[2]*.01,actor.z})};
        for (auto& e:nodes_) {
            const auto t=tm.getInstance(e.entity);
            if (!t) continue;
            const auto world=tm.getWorldTransform(t);
            const auto inv=inverse(world);
            const auto eLocal=point(inv*world_points[0]);
            const bool finite=std::isfinite(eLocal.x)&&std::isfinite(eLocal.y)&&std::isfinite(eLocal.z);
            bool hit=false,close=false;
            if (finite && visible_probes) {
                const Point closest{std::clamp(eLocal.x,e.local.min.x,e.local.max.x),
                    std::clamp(eLocal.y,e.local.min.y,e.local.max.y),
                    std::clamp(eLocal.z,e.local.min.z,e.local.max.z)};
                for (size_t i=1;i<world_points.size();++i)
                    if (visible_probes&(1u<<(i-1)))
                        hit=hit || sight_intersects_box(eLocal,point(inv*world_points[i]),e.local);
                const auto delta=world*vec(closest)-world_points[0];
                const auto distance=std::hypot(delta.x,delta.y,delta.z);
                // A nearby object to the side is not allowed to fade. Only
                // the intersected sightline or an eye in the box opts it in.
                close=distance<.001f || (hit && distance<c.clearance_cm*.01f);
            }
            const auto old=e.state.value;
            const auto value=e.state.update(c,hit,close,double(ticks)/60.);
            if (value!=old || (value>0)!=e.swapped) {
                const bool swapping=(value>0)!=e.swapped;
                for (const auto& p:e.primitives) {
                    if (value>0) {
                        auto alpha=p.factor;
                        alpha.a*=float(1.-value);
                        p.fade->setParameter("baseColorFactor",alpha);
                    }
                    if (swapping) rm.setMaterialInstanceAt(e.renderable,p.index,value>0?p.fade:p.original);
                }
                e.swapped=value>0;
            }
            if (diagnostics && (e.marked!=e.state.blocked || (old>0 && value==0) ||
                    (old!=value && value>0 && value>=c.fade_percent*.01)))
                std::cout << "RUNNER_CAMERA_OCCLUSION step=" << step << " node=" << std::quoted(e.name)
                          << " blocked=" << e.state.blocked << " inside=" << close << " fade=" << value << '\n';
            e.marked=e.state.blocked;
        }
    }
private:
    static Float4 vec(Point p){return {float(p.x),float(p.y),float(p.z),1.f};}
    static Point point(Float4 p){return {p.x,p.y,p.z};}
    filament::Engine& engine_;
    const Conf* config_=nullptr;
    std::vector<Entry> nodes_;
    std::optional<uint64_t> previous_;
};

} // namespace desktop
