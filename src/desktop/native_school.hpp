
#pragma once
#include "plate_water_native_stage.hpp"
#include <filament/TransformManager.h>
#include <math/mat4.h>

namespace desktop::plate_water_render {
class School {
public:
    explicit School(Engine& engine):e(engine){}
    School(const School&)=delete;School& operator=(const School&)=delete;
    ~School(){
        if(view)e.destroy(view);
        for(auto& a:fish){
            a.body.reset();a.tail.reset();
            if(a.material)e.destroy(a.material);
        }
        clear_quad.reset();
        if(clear_material)e.destroy(clear_material);
        if(scene)e.destroy(scene);
        if(id){e.destroyCameraComponent(id);utils::EntityManager::get().destroy(id);}
        clear_target();
    }
    void init(Material& shader,Material& clear_shader,const Pack& camera,const math::Pond& pond,unsigned n,uint32_t initial_seed) {
        if(view||!math::valid(pond)||!n||n>math::max_school)throw std::runtime_error("invalid fish-school extent or size");
        pack=camera;bounds=pond;count=n;seed=initial_seed;
        id=utils::EntityManager::get().create();cam=e.createCamera(id);
        scene=e.createScene();view=e.createView();
        if(!scene||!view||!cam)throw std::runtime_error("could not initialize native school target");
        view->setScene(scene);view->setCamera(cam);view->setShadowingEnabled(false);
        view->setPostProcessingEnabled(false);view->setFrustumCullingEnabled(false);
        view->setDithering(Dithering::NONE);view->setAntiAliasing(AntiAliasing::NONE);
        // A custom target does not inherit swapchain ClearOptions. Draw all unoccupied pixels
        // explicitly black before drawing the native fish. Coverage is independent of opaque alpha.
        clear_material=clear_shader.createInstance();
        if(!clear_material)throw std::runtime_error("could not allocate the school offscreen clean background");
        clear_quad=std::make_unique<common::Geometry>(e);
        clear_quad->quad(*scene,*clear_material,0);
        view->setBlendMode(View::BlendMode::OPAQUE);
        view->setChannelDepthClearEnabled(0,true);
        for(unsigned i=0;i<n;++i){
            auto& a=fish[i];a.material=shader.createInstance();
            if(!a.material)throw std::runtime_error("school material instance unavailable");
            const std::array<float3,4> colors{{{.82f,.22f,.09f},{.91f,.83f,.55f},{.75f,.42f,.12f},{.88f,.64f,.22f}}};
            a.material->setParameter("tint",colors[i%4]);
            a.material->setParameter("seed",float((i*37+seed)%100)*.039f);
            a.body=std::make_unique<common::Geometry>(e);
            a.tail=std::make_unique<common::Geometry>(e);
            auto [body,ind]=body_mesh();
            a.body->build(*scene,*a.material,std::move(body),std::move(ind),4);
            a.tail->build(*scene,*a.material,
              {{.04f,0.f,.02f,.16f,.50f},{-.34f,-.18f,.115f,.05f,.10f},{-.22f,0.f,.02f,.08f,.50f},
               {-.38f,.18f,.09f,.05f,.90f},{-.29f,0.f,-.13f,.03f,.50f}}, {0,1,2,0,2,3,0,4,3,0,1,4},4);
        }
    }
    void prepare(unsigned w,unsigned h,uint32_t tick,const common::p::Camera& camera,float absorption,float3 water_tint){
        if(!view||!common::p::bounded(camera)||tick>math::max_tick)throw std::runtime_error("school camera out of guard");
        allocate(w,h);
        const auto p=pack.projection;
        const double gain=(camera.zoom_per_mille*.001)*(1.0+p.overscan_per_mille*.001);
        const auto fov=2.*std::atan(std::tan(common::p::rad_per_mdeg*p.fov_horizontal_mdeg*.5)/gain)/(common::p::rad_per_mdeg*1000.);
        const double3 eye{camera.translation_mm.x*.001,-camera.translation_mm.y*.001,-camera.translation_mm.z*.001};
        const auto world_eye=pack.eye+pack.ux*float(eye.x)+pack.uy*float(eye.y)+pack.back*float(eye.z);
        cam->setProjection(fov,double(w)/h,.04,p.far_mm*.001+3,Camera::Fov::HORIZONTAL);
        cam->setShift({2*camera.offset_px_x/p.width,-2*camera.offset_px_y/p.height});
        cam->lookAt(eye,eye+common::camera_to_full({0,0,1},camera),common::camera_to_full({0,-1,0},camera));
        auto& transforms=e.getTransformManager();
        const auto view_vec=[&](float3 v)->float3 {
            return {dot(v,pack.ux),dot(v,pack.uy),dot(v,pack.back)};
        };
        const auto mv=[&](utils::Entity ent,float3 pnt,double heading,float f) {
            const auto u=view_vec({float(std::cos(heading)),float(std::sin(heading)),0.f})*f;
            const auto v=view_vec({float(-std::sin(heading)),float(std::cos(heading)),0.f})*f;
            const auto s=view_vec({0.f,0.f,1.f})*f;
            const auto q=view_vec(pnt-pack.eye);
            const mat4f tr{float4{u,0},float4{v,0},float4{s,0},float4{q,1}};
            if(!transforms.hasComponent(ent))transforms.create(ent);
            transforms.setTransform(transforms.getInstance(ent),tr);
        };
        for(unsigned i=0;i<count;++i){
            const auto a=math::fish_pose(bounds,i,count,tick,seed);
            if(!a)throw std::runtime_error("school pose missing");
            const auto l=float(a->length);
            const float3 q{float(a->x),float(a->y),float(a->h)};
            const auto direction=world_eye-q;
            const auto incidence=std::clamp(double(direction.z)/std::max(.01,double(length(direction))),.15,1.);
            const auto water_distance=std::max(.025,(bounds.surface_h-a->h)/incidence);
            const auto fade=math::w3_transmission(water_distance,absorption);
            fish[i].material->setParameter("transmitted",float3{float(fade.r),float(fade.g),float(fade.b)});
            fish[i].material->setParameter("waterTint",water_tint);
            mv(fish[i].body->entity,q,a->yaw,l);
            const auto head=float3{float(std::cos(a->yaw)),float(std::sin(a->yaw)),0.f};
            mv(fish[i].tail->entity,q-head*l*.35f,a->yaw+a->tail_angle,l);
        }
    }
    void draw(Renderer& renderer) {renderer.render(view);}
    Texture* image()const noexcept{return target_color;}
    unsigned populated()const noexcept{return count;}
private:
    struct Rig {MaterialInstance* material{};std::unique_ptr<common::Geometry> body,tail;};
    Engine& e;Pack pack{};math::Pond bounds{};
    std::array<Rig,math::max_school> fish{};
    unsigned count{},width{},height{};
    uint32_t seed{};
    Scene* scene{};View* view{};Camera* cam{};utils::Entity id{};
    Texture *target_color{},*target_depth{};
    RenderTarget* target{};MaterialInstance* clear_material{};std::unique_ptr<common::Geometry> clear_quad;
    void clear_target(){
        if(target){e.destroy(target);target=nullptr;}
        if(target_color){e.destroy(target_color);target_color=nullptr;}
        if(target_depth){e.destroy(target_depth);target_depth=nullptr;}
    }
    void allocate(unsigned w,unsigned h){
        if(!w||!h||w>3840||h>2160)throw std::runtime_error("school output extent unsupported");
        if(target&&w==width&&h==height)return;
        view->setRenderTarget(nullptr);clear_target();
        target_color=Texture::Builder().width(w).height(h).levels(1).format(Texture::InternalFormat::RGBA16F)
            .usage(Texture::Usage::COLOR_ATTACHMENT|Texture::Usage::SAMPLEABLE).build(e);
        target_depth=Texture::Builder().width(w).height(h).levels(1).format(Texture::InternalFormat::DEPTH24)
            .usage(Texture::Usage::DEPTH_ATTACHMENT).build(e);
        if(!target_color||!target_depth)throw std::runtime_error("school target allocation failed");
        target=RenderTarget::Builder().texture(RenderTarget::AttachmentPoint::COLOR,target_color)
            .texture(RenderTarget::AttachmentPoint::DEPTH,target_depth).build(e);
        if(!target)throw std::runtime_error("school render target unavailable");
        view->setRenderTarget(target);view->setViewport({0,0,w,h});width=w;height=h;
    }
    static std::pair<std::vector<common::p::PlateVertex>,std::vector<uint32_t>> body_mesh(){
        constexpr unsigned around=12,lengths=15;
        std::vector<common::p::PlateVertex> v;
        std::vector<uint32_t> ind;
        for(unsigned along=0;along<lengths;++along){
            const float u=float(along)/(lengths-1);
            const float x=u*.92f-.44f;
            float r=.022f+std::sin(u*float(math::pi))*.165f;
            if(u>.69f)r*=.93f-.32f*((u-.69f)/.31f);
            for(unsigned a=0;a<=around;++a){
                const float twist=float(2*math::pi)*a/around;
                v.push_back({x,r*.75f*std::cos(twist),r*std::sin(twist),u,float(a)/around});
                if(along+1<lengths&&a<around){
                    const uint32_t k=along*(around+1)+a;
                    ind.insert(ind.end(),{k,k+1,k+around+1,k+1,k+around+2,k+around+1});
                }
            }
        }
        return {std::move(v),std::move(ind)};
    }
};
} // namespace desktop::plate_water_render
