#pragma once

#include <filament/Camera.h>
#include <filament/Engine.h>
#include <filament/Renderer.h>
#include <filament/RenderTarget.h>
#include <filament/RenderableManager.h>
#include <filament/Scene.h>
#include <filament/Texture.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <gltfio/FilamentAsset.h>
#include <gltfio/FilamentInstance.h>
#include <algorithm>
#include <vector>

namespace desktop {

// Isolated surface-depth pass, only while at least one opted-in effect draws.
// The original scene and view are never reconfigured. Stock opaque/masked
// materials supply their own depth, so skeletal pose and cutouts stay intact.
class VfxDepthPass {
public:
    explicit VfxDepthPass(filament::Engine& engine) : engine_(engine) {}
    VfxDepthPass(const VfxDepthPass&)=delete;
    VfxDepthPass& operator=(const VfxDepthPass&)=delete;
    ~VfxDepthPass() {
        clear();
        drop_target();
        if(view_)engine_.destroy(view_);
        if(scene_)engine_.destroy(scene_);
    }
    void begin() { next_.clear(); }
    // An instanced batch is already a complete renderable; use the exact
    // material, transforms, LOD and deformation shared with the color View.
    void add(utils::Entity batch) {
        if(batch && engine_.getRenderableManager().hasComponent(batch))next_.push_back(batch);
    }
    void add(const filament::gltfio::FilamentAsset* asset) {
        if(!asset || !asset->getRenderableEntityCount())return;
        const auto* items=asset->getRenderableEntities();
        next_.insert(next_.end(),items,items+asset->getRenderableEntityCount());
    }
    // Shared-asset instances (gltfio::createInstancedAsset) own disjoint entities; only this
    // instance's renderables belong to the depth pass.
    void add(const filament::gltfio::FilamentInstance* instance) {
        if(!instance)return;
        const auto count=instance->getEntityCount();
        const auto* items=instance->getEntities();
        const auto& rm=engine_.getRenderableManager();
        for(size_t i=0;i<count;++i)if(rm.hasComponent(items[i]))next_.push_back(items[i]);
    }
    filament::Texture* render(filament::Renderer& renderer,filament::Camera& camera,uint32_t w,uint32_t h){
        using namespace filament;
        if(!w || !h || next_.empty())return nullptr;
        const double scale=std::min({1.0,1280.0/w,720.0/h});
        w=std::max(1u,uint32_t(w*scale));
        h=std::max(1u,uint32_t(h*scale));
        if(!scene_){
            scene_=engine_.createScene();
            view_=engine_.createView();
            view_->setScene(scene_);
            view_->setPostProcessingEnabled(false);
            view_->setShadowingEnabled(false);
            view_->setDithering(View::Dithering::NONE);
            view_->setAntiAliasing(View::AntiAliasing::NONE);
        }
        if(w!=w_ || h!=h_ || !target_){
            drop_target();
            using F=Texture::InternalFormat;
            using U=Texture::Usage;
            const auto format=Texture::isTextureFormatSupported(engine_,F::DEPTH32F) ? F::DEPTH32F : F::DEPTH24;
            d_=Texture::Builder().width(w).height(h).levels(1).format(format)
                .usage(U::DEPTH_ATTACHMENT | U::SAMPLEABLE).build(engine_);
            if(!d_)return nullptr;
            // A depth-only attachment avoids evaluating the main color pipeline.
            target_=RenderTarget::Builder().texture(RenderTarget::AttachmentPoint::DEPTH,d_).build(engine_);
            if(!target_)return nullptr;
            view_->setRenderTarget(target_);
            view_->setViewport({0,0,w,h});
            w_=w;h_=h;
        }
        if(current_!=next_){
            if(!current_.empty())scene_->removeEntities(current_.data(),current_.size());
            scene_->addEntities(next_.data(),next_.size());
            current_=next_;
        }
        view_->setCamera(&camera);
        renderer.render(view_);
        return d_;
    }
    filament::Texture* last_depth() const noexcept { return d_; }
    void clear() {
        if(scene_ && !current_.empty())scene_->removeEntities(current_.data(),current_.size());
        current_.clear();next_.clear();
    }
    void drop_target() noexcept {
        if(view_)view_->setRenderTarget(nullptr);
        if(target_)engine_.destroy(target_);
        if(d_)engine_.destroy(d_);
        target_=nullptr;d_=nullptr;w_=0;h_=0;
    }
private:
    filament::Engine& engine_;
    filament::Scene* scene_{};
    filament::View* view_{};
    filament::RenderTarget* target_{};
    filament::Texture* d_{};
    uint32_t w_{},h_{};
    std::vector<utils::Entity> current_,next_;
};

} // namespace desktop
