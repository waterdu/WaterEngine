#pragma once
#include "waterengine/vfx/flow_ribbon.hpp"
#include <filament/Engine.h>
#include <filament/Box.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/Scene.h>
#include <filament/VertexBuffer.h>
#include <utils/Entity.h>
#include <map>
#include <vector>

namespace desktop {
class FilamentFlowRibbons {
public:
    using Definitions=std::map<std::string,waterengine::vfx::FlowRibbon,std::less<>>;
    ~FilamentFlowRibbons(){reset();}
    bool init(filament::Engine&,filament::Scene&,const std::string& material,const std::string& volume_material,const Definitions&);
    void draw(const std::vector<waterengine::vfx::FlowRibbonCue>&,bool visible);
    void reset();
private:
    struct VolumeLayer {
        utils::Entity entity{};
        filament::VertexBuffer* vb=nullptr;
        filament::IndexBuffer* ib=nullptr;
        filament::VertexBuffer* dynamic_vb=nullptr;
        filament::IndexBuffer* dynamic_ib=nullptr;
        filament::MaterialInstance* mi=nullptr;
        filament::Box static_bounds;
        float width_scale=1.f, layer_fraction=0.f;
        bool dynamic=false;
    };
    struct Ribbon {
        utils::Entity entity{};
        filament::VertexBuffer* vb=nullptr;
        filament::IndexBuffer* ib=nullptr;
        filament::VertexBuffer* dynamic_vb=nullptr;
        filament::IndexBuffer* dynamic_ib=nullptr;
        std::vector<waterengine::vfx::FlowPoint> last_points;
        bool dynamic=false;
        filament::MaterialInstance* mi=nullptr;
        const waterengine::vfx::FlowRibbon* def=nullptr;
        float length{},draw_length{};
        filament::Box static_bounds;
        bool shown=false;
        std::vector<VolumeLayer> volume_layers;
    };
    bool update_geometry(Ribbon&,const std::vector<waterengine::vfx::FlowPoint>&);
    filament::Engine* engine_=nullptr;
    filament::Scene* scene_=nullptr;
    filament::Material* material_=nullptr;
    filament::Material* volume_material_=nullptr;
    std::map<std::string,Ribbon,std::less<>> ribbons_;
};
}