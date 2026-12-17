#include "preview.hpp"
#ifdef INSPECTOR_LIGHTING_TEST
#include <backend/PixelBufferDescriptor.h>
#endif
#include <filament/Camera.h>
#include <filament/Engine.h>
#include <filament/IndirectLight.h>
#include <filament/LightManager.h>
#include <filament/Renderer.h>
#include <filament/Scene.h>
#include <filament/SwapChain.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <gltfio/Animator.h>
#include <gltfio/AssetLoader.h>
#include <gltfio/FilamentAsset.h>
#include <gltfio/FilamentInstance.h>
#include <gltfio/MaterialProvider.h>
#include <gltfio/ResourceLoader.h>
#include <gltfio/TextureProvider.h>
#include <gltfio/materials/uberarchive.h>
#include <utils/EntityManager.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace inspector {
namespace {
using namespace filament;
using namespace filament::gltfio;
using namespace filament::math;
using Clock=std::chrono::steady_clock;
}
struct Preview::Data {
    HWND window{};
#ifdef INSPECTOR_LIGHTING_TEST
    std::vector<unsigned char> capture;
#endif
    Engine* engine{};
    Renderer* renderer{};
    Scene* scene{};
    View* view{};
    Camera* camera{};
    SwapChain* swap{};
    MaterialProvider* materials{};
    AssetLoader* loader{};
    FilamentAsset* asset{};
    Animator* animator{};
    utils::Entity cameraEntity{};
    IndirectLight* fill{};
    utils::Entity key{};
    std::vector<std::string> names;
    size_t clip=0;
    bool active=false, running=false, changed=true;
    float seconds=0, duration=0, yaw=0.32f;
    unsigned submitted=0;
    Clock::time_point last=Clock::now();

    ~Data() {
        if(!engine) return;
        if(asset && scene) scene->removeEntities(asset->getEntities(),asset->getEntityCount());
        if(asset && loader) loader->destroyAsset(asset);
        if(loader) AssetLoader::destroy(&loader);
        if(materials) { materials->destroyMaterials(); delete materials; }
        if(view) engine->destroy(view);
        if(scene) { scene->setIndirectLight(nullptr); engine->destroy(scene); }
        if(fill) engine->destroy(fill);
        if(renderer) engine->destroy(renderer);
        if(swap) engine->destroy(swap);
        if(camera) { engine->destroyCameraComponent(cameraEntity); utils::EntityManager::get().destroy(cameraEntity); }
        if(key) { engine->destroy(key); utils::EntityManager::get().destroy(key); }
        Engine::destroy(&engine);
    }
};
Preview::Preview()=default;
Preview::~Preview()=default;
void Preview::open(HWND window,const std::filesystem::path& path) {
    const auto size=std::filesystem::file_size(path);
    if(size<20 || size>256*1024*1024) throw std::runtime_error("GLB is outside the 256 MiB preview limit.");
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    if(!std::ifstream(path,std::ios::binary).read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(size)) ||
        bytes[0]!='g' || bytes[1]!='l' || bytes[2]!='T' || bytes[3]!='F')
        throw std::runtime_error("Expected a readable binary glTF (GLB).");
    d.reset();
    auto p=std::make_unique<Data>();
    p->window=window;
    p->engine=Engine::create(Engine::Backend::OPENGL);
    if(!p->engine) throw std::runtime_error("Filament OpenGL could not start.");
    auto& e=*p->engine;
#ifdef INSPECTOR_LIGHTING_TEST
    p->swap=e.createSwapChain(400,400,SwapChain::CONFIG_READABLE);
#else
    p->swap=e.createSwapChain(window);
#endif
    if(!p->swap) throw std::runtime_error("Could not open the preview surface.");
    p->renderer=e.createRenderer();
    Renderer::ClearOptions clear{};
    clear.clear=true; clear.clearColor={0.033f,0.046f,0.072f,1.0f};
    p->renderer->setClearOptions(clear);
    p->scene=e.createScene();
    p->view=e.createView();
    p->view->setShadowingEnabled(false);
    p->cameraEntity=utils::EntityManager::get().create();
    p->camera=e.createCamera(p->cameraEntity);
    p->camera->setExposure(8.0f,1.0f/100.0f,100.0f);
    p->view->setCamera(p->camera);
    p->view->setScene(p->scene);
    // Neutral, direction-independent diffuse fill. This is a preview-only
    // studio setup: no HDR image, shadows, or changes to the model materials.
    constexpr float3 uniformIrradiance{1.f,1.f,1.f};
    p->fill=IndirectLight::Builder().irradiance(1,&uniformIrradiance).intensity(16500.f).build(e);
    p->scene->setIndirectLight(p->fill);
    // A much softer key moves with the orbit camera, keeping the visible
    // side readable while retaining a little shape and material highlight.
    p->key=utils::EntityManager::get().create();
    LightManager::Builder(LightManager::Type::DIRECTIONAL)
        .color(float3{1.f,1.f,1.f}).intensity(8000.f).direction({0.f,-.34f,-.94f})
        .castShadows(false).build(e,p->key);
    p->scene->addEntity(p->key);
    p->materials=createUbershaderProvider(&e,UBERARCHIVE_DEFAULT_DATA,UBERARCHIVE_DEFAULT_SIZE);
    if(!p->materials) throw std::runtime_error("Filament GLB materials could not initialize.");
    p->loader=AssetLoader::create({&e,p->materials});
    if(!p->loader) throw std::runtime_error("Filament GLB loader could not initialize.");
    p->asset=p->loader->createAsset(bytes.data(),static_cast<uint32_t>(size));
    if(!p->asset || p->asset->getRenderableEntityCount()==0)
        throw std::runtime_error("Filament did not find a renderable model.");
    for(size_t i=0;i<p->asset->getResourceUriCount();++i) {
        const std::string_view uri=p->asset->getResourceUris()[i];
        if(!uri.starts_with("data:")) throw std::runtime_error("Preview only loads self-contained GLBs.");
    }
    {
        std::unique_ptr<TextureProvider> tex(createStbProvider(&e));
        ResourceLoader resources({&e,nullptr,true});
        resources.addTextureProvider("image/png",tex.get());
        resources.addTextureProvider("image/jpeg",tex.get());
        if(!resources.loadResources(p->asset)) throw std::runtime_error("GLB resources did not load.");
    }
    p->animator=p->asset->getInstance()->getAnimator();
    if(!p->animator) throw std::runtime_error("This GLB contains no usable animation.");
    for(size_t i=0;i<p->animator->getAnimationCount();++i) {
        const char* name=p->animator->getAnimationName(i);
        p->names.emplace_back(name?name:"");
    }
    p->scene->addEntities(p->asset->getEntities(),p->asset->getEntityCount());
    p->asset->releaseSourceData();
    d=std::move(p);
}
bool Preview::play(const std::string& clip) {
    if(!d || clip.empty() || std::count(d->names.begin(),d->names.end(),clip)!=1) return false;
    auto& p=*d;
    p.clip=static_cast<size_t>(std::find(p.names.begin(),p.names.end(),clip)-p.names.begin());
    p.duration=p.animator->getAnimationDuration(p.clip);
    p.seconds=0;
    p.active=p.running=p.changed=true;
    p.last=Clock::now();
    return true;
}
void Preview::toggle() { if(d && d->active) {d->running=!d->running; d->last=Clock::now();} }
bool Preview::playing() const { return d && d->running; }
void Preview::orbit(float radians) { if(d) {d->yaw+=radians;d->changed=true;} }
bool Preview::seek(unsigned perMille) {
    if(!d || !d->active) return false;
    d->seconds=d->duration*float(std::min(perMille,999u))/1000.f;
    d->running=false; d->changed=true;
    return true;
}
unsigned Preview::position() const {
    return d && d->duration>0 ? static_cast<unsigned>(1000*d->seconds/d->duration) : 0u;
}
unsigned Preview::frames() const {return d ? d->submitted : 0;}
const std::vector<std::string>& Preview::clips() const {
    static const std::vector<std::string> empty;
    return d ? d->names : empty;
}
#ifdef INSPECTOR_LIGHTING_TEST
std::vector<unsigned char> Preview::sampleFrame() {
    if(!d) return {};
    d->capture.assign(400*400*4,0);
    const unsigned before=d->submitted;
    d->changed=true;
    for(int attempt=0;attempt<16 && d->submitted==before;++attempt) {
        frame();
        d->engine->flushAndWait();
    }
    return std::move(d->capture);
}
#endif
void Preview::frame() {
    if(!d) return;
    auto& p=*d;
    RECT rect{};
#ifdef INSPECTOR_LIGHTING_TEST
    rect.right=rect.bottom=400;
#else
    if(!IsWindowVisible(p.window)) return;
    GetClientRect(p.window,&rect);
#endif
    if(rect.right<=0 || rect.bottom<=0) return;
    if(p.running) {
        const auto now=Clock::now();
        p.seconds+=std::min(0.1f,std::chrono::duration<float>(now-p.last).count());
        p.last=now; p.changed=true;
        p.seconds=p.duration>0 ? std::fmod(p.seconds,p.duration) : 0.f;
    }
    if(!p.changed) return;
    if(p.active) {
        p.animator->applyAnimation(p.clip,p.seconds);
        p.animator->updateBoneMatrices();
    }
    const auto b=p.asset->getBoundingBox();
    const double span=std::max(0.01,double(length(b.extent())));
    const double aspect=double(rect.right)/rect.bottom;
    const double distance=span*3.05/std::min(1.0,aspect);
    const double3 center(b.center());
    p.camera->setProjection(40.0,aspect,std::max(.001,span*.01),distance+span*10,Camera::Fov::VERTICAL);
    const float s=std::sin(p.yaw), c=std::cos(p.yaw);
    p.camera->lookAt(center+distance*double3{s,.12,c},center,{0,1,0});
    auto& lights=p.engine->getLightManager();
    lights.setDirection(lights.getInstance(p.key),normalize(float3{-s,-.34f,-c}));
    p.view->setViewport({0,0,static_cast<uint32_t>(rect.right),static_cast<uint32_t>(rect.bottom)});
    if(p.renderer->beginFrame(p.swap)) {
        p.renderer->render(p.view);
#ifdef INSPECTOR_LIGHTING_TEST
        if(!p.capture.empty()) {
            p.renderer->readPixels(0,0,400,400,backend::PixelBufferDescriptor(p.capture.data(),p.capture.size(),
                backend::PixelDataFormat::RGBA,backend::PixelDataType::UBYTE));
        }
#endif
        p.renderer->endFrame();
        ++p.submitted; p.changed=false;
    }
}
}
