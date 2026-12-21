#include "filament_kit.hpp"

#include <SDL3/SDL.h>
#include <filament/Camera.h>
#include <filament/ColorGrading.h>
#include <filament/Color.h>
#include <filament/View.h>
#include <gltfio/FilamentAsset.h>
#include <gltfio/Animator.h>
#include <math/mat3.h>
#include <math/norm.h>
#include <math/quat.h>
#include <utils/EntityManager.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>

namespace desktop {

using namespace filament;
using namespace filament::math;

std::string toLowerAscii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool shouldSkipOutline(const std::string& rawName) {
    const std::string low = toLowerAscii(rawName);
    static constexpr const char* kSkipTags[] = {
        "brow", "eyelash", "eye shadow", "eyeshadow", "nose",
        "iris", "eye white", "eyewhite", "teeth", "tongue",
        "tears", "transport"
    };
    for (const char* tag : kSkipTags) {
        if (low.find(tag) != std::string::npos) return true;
    }
    return false;
}

ToonMaterialProvider::ToonMaterialProvider(Engine& engine, Material* opaqueMat, Material* alphaMat,
                                           Texture* fallbackWhite, float3 lightDir, float3 shadowTint)
    : engine_(engine),
      materials_{opaqueMat, alphaMat},
      fallbackWhite_(fallbackWhite),
      lightDir_(lightDir),
      shadowTint_(shadowTint),
      sampler_(TextureSampler::MinFilter::LINEAR_MIPMAP_LINEAR,
               TextureSampler::MagFilter::LINEAR,
               TextureSampler::WrapMode::REPEAT) {}

MaterialInstance* ToonMaterialProvider::createMaterialInstance(
    gltfio::MaterialKey* config, gltfio::UvMap* uvmap, const char* label, const char* /*extras*/) {
    config->unlit = true;
    const bool detail = materials_[0]->hasParameter("detailMaps");
    config->hasNormalTexture &= detail && !config->normalUV;
    config->hasMetallicRoughnessTexture &= detail && !config->metallicRoughnessUV;
    config->hasOcclusionTexture &= detail && !config->aoUV;
    config->hasEmissiveTexture &= detail && !config->emissiveUV;
    config->hasClearCoatTexture = false;
    config->hasClearCoatRoughnessTexture = false;
    config->hasClearCoatNormalTexture = false;
    config->hasClearCoat = false;
    config->hasTransmission = false;
    config->hasTransmissionTexture = false;
    config->hasSheen = false;
    config->hasSheenColorTexture = false;
    config->hasSheenRoughnessTexture = false;
    config->hasVolume = false;
    config->hasVolumeThicknessTexture = false;
    config->hasIOR = false;
    config->hasDispersion = false;
    config->hasSpecular = false;
    config->hasSpecularTexture = false;
    config->hasSpecularColorTexture = false;
    config->hasRetroreflection = false;
    config->hasRetroreflectionTexture = false;
    config->hasIridescence = false;
    config->hasIridescenceTexture = false;
    config->hasIridescenceThicknessTexture = false;
    config->hasAnisotropy = false;
    config->hasAnisotropyTexture = false;
    config->hasTextureTransforms = 0;

    gltfio::constrainMaterial(config, uvmap);

    const std::string lowLabel = label ? toLowerAscii(label) : "";
    const bool isBlend = (config->alphaMode == gltfio::AlphaMode::BLEND) ||
                         (config->alphaMode == gltfio::AlphaMode::MASK) ||
                         (lowLabel.find("eyelash") != std::string::npos) ||
                         (lowLabel.find("brow") != std::string::npos) ||
                         (lowLabel.find("eye shadow") != std::string::npos) ||
                         (lowLabel.find("nose") != std::string::npos) ||
                         (lowLabel.find("transport") != std::string::npos);

    Material* base = config->alphaMode == gltfio::AlphaMode::MASK && mask_ ? mask_ :
        (isBlend ? materials_[1] : materials_[0]);
    MaterialInstance* mi = base->createInstance(label);
    if (base->hasParameter("detailMaps")) {
        for (const char* slot : {"normalMap","metallicRoughnessMap","occlusionMap","emissiveMap"})
            mi->setParameter(slot, fallbackWhite_, sampler_);
        mi->setParameter("detailMaps", float4{float(config->hasNormalTexture),
            float(config->hasMetallicRoughnessTexture),float(config->hasOcclusionTexture),
            float(config->hasEmissiveTexture)});
    }
    mi->setParameter("baseColorMap", fallbackWhite_, sampler_);
    mi->setParameter("baseColorFactor", float4{1.0f, 1.0f, 1.0f, 1.0f});
    mi->setParameter("baseColorIndex", int32_t(0));
    mi->setParameter("baseColorUvMatrix", mat3f{});
    mi->setParameter("alphaCutoff", 0.5f);
    mi->setParameter("lightDir", lightDir_);
    if (base->hasParameter("keyColor")) mi->setParameter("keyColor", keyColor_);

    const bool isHair = (lowLabel.find("hair") != std::string::npos) ||
                        (lowLabel.find("fringe") != std::string::npos);
    const bool isFace = (lowLabel.find("face") != std::string::npos) ||
                        (lowLabel.find("skin") != std::string::npos);
    mi->setParameter("shadowTint", isFace ? float3{0.84f, 0.76f, 0.80f} : shadowTint_);
    mi->setParameter("rimColor", isHair ? float3{0.42f, 0.48f, 0.72f}
                                : isFace ? float3{0.18f, 0.16f, 0.22f}
                                         : float3{0.28f, 0.34f, 0.52f});
    mi->setParameter("emissiveColor", float3{0.0f, 0.0f, 0.0f});
    if (base->hasParameter("fabricLayer")) {
        // Leave all existing asset materials visually unchanged until a named slot opts in.
        mi->setParameter("fabricLayer",float4{0.f});
    }
    if (base->hasParameter("windShape")) {
        // W4: wind defaults off; scene_models pools opt in per frame.
        mi->setParameter("windDirAmp", float4{0.f});
        mi->setParameter("windShape", float4{0.f});
        mi->setParameter("windClock", float4{0.f});
        mi->setParameter("footPress0", float4{0.f});
        mi->setParameter("footPress1", float4{0.f});
        mi->setParameter("footPress2", float4{0.f});
    }
    if (base->hasParameter("translucencyColor")) {
        // W2: backlit leaf transmission is opt-in per material slot.
        mi->setParameter("translucencyColor", float4{1.f, 1.f, 1.f, 0.f});
    }
    if (base->hasParameter("wetness")) mi->setParameter("wetness", 0.0f);
    if (base->hasParameter("proceduralCutout")) mi->setParameter("proceduralCutout", 0.0f);
    if (base->hasParameter("skinWrap")) mi->setParameter("skinWrap", 0.0f);
    if (base->hasParameter("triplanarRock")) mi->setParameter("triplanarRock", 0.0f);
    if (base->hasParameter("surfaceClass")) mi->setParameter("surfaceClass", int32_t(0));
    if (base->hasParameter("vertexPaint")) mi->setParameter("vertexPaint",
        float2{0.f,config->hasVertexColors?1.f:0.f});
    return mi;
}

Material* ToonMaterialProvider::getMaterial(
    gltfio::MaterialKey* config, gltfio::UvMap* uvmap, const char* /*label*/) {
    config->unlit = true;
    gltfio::constrainMaterial(config, uvmap);
    const bool isBlend = (config->alphaMode == gltfio::AlphaMode::BLEND) ||
                         (config->alphaMode == gltfio::AlphaMode::MASK);
    return config->alphaMode == gltfio::AlphaMode::MASK && mask_ ? mask_ :
        (isBlend ? materials_[1] : materials_[0]);
}

bool ToonMaterialProvider::needsDummyData(VertexAttribute attrib) const noexcept {
    return attrib == VertexAttribute::UV0 || attrib == VertexAttribute::TANGENTS ||
        (attrib == VertexAttribute::COLOR && materials_[0]->hasParameter("vertexPaint"));
}

namespace {

ToonSlotResult findToonSlot(gltfio::FilamentInstance& instance,std::string_view slot,
                            MaterialInstance*& target) {
    target=nullptr;
    if (slot.empty()) return ToonSlotResult::missing;
    const auto* materials=instance.getMaterialInstances();
    for (size_t i=0;i<instance.getMaterialInstanceCount();++i) {
        const auto candidate=materials[i];
        if (!candidate || slot!=candidate->getName()) continue;
        if (target && target!=candidate) return ToonSlotResult::ambiguous;
        target=candidate;
    }
    return target ? ToonSlotResult::applied : ToonSlotResult::missing;
}

float3 linearRgb(uint32_t v) {
    return Color::toLinear<ACCURATE>(
        float3{float(v>>16&255)/255.f,float(v>>8&255)/255.f,float(v&255)/255.f});
}

bool bounded(float number,float low,float high) noexcept {
    return std::isfinite(number) && number>=low && number<=high;
}

} // namespace

ToonSlotResult applyToonSlot(gltfio::FilamentInstance& instance,std::string_view slot,
                            std::optional<uint32_t> tint_rgb,std::optional<uint32_t> emissive_rgb,
                            float emissive_strength,
                            std::optional<int> translucency_percent,
                            std::optional<int> wetness_percent,
                            std::optional<int> procedural_cutout_percent,
                            std::optional<int> skin_wrap_percent,
                            std::optional<int> triplanar_rock_percent,
                            std::optional<int> surface_class,std::optional<int> vertex_color_percent,
                            MaterialInstance** bound) {
    if (bound) *bound=nullptr;
    MaterialInstance* target=nullptr;
    const auto found=findToonSlot(instance,slot,target);
    if (found!=ToonSlotResult::applied) return found;
    const auto mat=target->getMaterial();
    // Validate both before writing either parameter.
    if ((tint_rgb && !mat->hasParameter("baseColorFactor")) ||
        (emissive_rgb && !mat->hasParameter("emissiveColor")) ||
        (translucency_percent && !mat->hasParameter("translucencyColor")) ||
        (wetness_percent && !mat->hasParameter("wetness")) ||
        (procedural_cutout_percent && !mat->hasParameter("proceduralCutout")) ||
        (skin_wrap_percent && !mat->hasParameter("skinWrap")) ||
        (triplanar_rock_percent && !mat->hasParameter("triplanarRock")) ||
        (surface_class && !mat->hasParameter("surfaceClass")) ||
        (vertex_color_percent && !mat->hasParameter("vertexPaint"))) return ToonSlotResult::incompatible;
    if (tint_rgb) {
        const auto source=target->getParameter<float4>("baseColorFactor");
        target->setParameter("baseColorFactor",float4{source.rgb*linearRgb(*tint_rgb),source.a});
    }
    if (emissive_rgb) target->setParameter("emissiveColor",linearRgb(*emissive_rgb)*emissive_strength);
    if (translucency_percent)
        target->setParameter("translucencyColor",float4{1.f,1.f,1.f,float(*translucency_percent)*.01f});
    if (wetness_percent) target->setParameter("wetness",float(*wetness_percent)*.01f);
    if (procedural_cutout_percent)
        target->setParameter("proceduralCutout",float(*procedural_cutout_percent)*.01f);
    if (skin_wrap_percent)
        target->setParameter("skinWrap",float(*skin_wrap_percent)*.01f);
    if (triplanar_rock_percent)
        target->setParameter("triplanarRock",float(*triplanar_rock_percent)*.01f);
    if (surface_class) target->setParameter("surfaceClass",int32_t(*surface_class));
    if (vertex_color_percent) {
        const auto state=target->getParameter<float2>("vertexPaint");
        target->setParameter("vertexPaint",float2{float(*vertex_color_percent)*.01f,state.y});
    }
    if (bound) *bound=target;
    return ToonSlotResult::applied;
}

ToonSlotResult applyFabricSlot(gltfio::FilamentInstance& instance,std::string_view exact_name,
                              const FabricAppearance* spec) {
    MaterialInstance* target=nullptr;
    const auto found=findToonSlot(instance,exact_name,target);
    if (found!=ToonSlotResult::applied) return found;
    const auto* material=target->getMaterial();
    if (!material->hasParameter("fabricLayer") || !material->hasParameter("fabricGlint") ||
        !material->hasParameter("fabricLining")) return ToonSlotResult::incompatible;
    if (!spec) {
        target->setParameter("fabricLayer",float4{0.f});
        return ToonSlotResult::applied;
    }
    if (!bounded(spec->optical_depth,0.f,16.f) || !bounded(spec->edge,0.f,1.f) ||
        !bounded(spec->sheen,0.f,1.f) || !bounded(spec->roughness,0.f,1.f) ||
        !bounded(spec->cap,0.f,1.f) || !bounded(spec->min_nv,.01f,1.f) ||
        !bounded(spec->alpha_scale,0.f,2.f) || spec->lining_rgb>0xffffffu)
        return ToonSlotResult::incompatible;

    // Write absolute uniforms rather than re-multiplying the material's tint per switch.
    target->setParameter("fabricGlint",float4{spec->sheen,spec->roughness,spec->cap,spec->alpha_scale});
    target->setParameter("fabricLining",float4{linearRgb(spec->lining_rgb),spec->mask_from_base_alpha?1.f:0.f});
    target->setParameter("fabricLayer",float4{1.f,spec->optical_depth,spec->edge,spec->min_nv});
    return ToonSlotResult::applied;
}

Material* loadMaterialFile(Engine& engine, const std::string& path) {
    size_t size = 0;
    auto* data = static_cast<char*>(SDL_LoadFile(path.c_str(), &size));
    if (!data || size == 0) {
        std::cerr << "WaterEngine: cannot load material " << path << '\n';
        if (data) SDL_free(data);
        return nullptr;
    }
    Material* mat = Material::Builder().package(data, size).build(engine);
    SDL_free(data);
    return mat;
}

Texture* createWhiteTexture(Engine& engine) {
    Texture* tex = Texture::Builder()
        .width(1).height(1).levels(1)
        .format(Texture::InternalFormat::SRGB8_A8)
        .build(engine);
    auto* px = new uint8_t[4]{255, 255, 255, 255};
    tex->setImage(engine, 0, Texture::PixelBufferDescriptor(
        px, 4, Texture::Format::RGBA, Texture::Type::UBYTE,
        [](void* p, size_t, void*) { delete[] static_cast<uint8_t*>(p); }));
    return tex;
}

short4 packNormalAsTangent(float3 n) {
    n = normalize(n);
    const float3 up = std::abs(n.y) < 0.99f ? float3{0, 1, 0} : float3{1, 0, 0};
    const float3 t = normalize(cross(up, n));
    const float3 b = cross(n, t);
    const mat3f tbn(t, b, n);
    return packSnorm16(tbn.toQuaternion().xyzw);
}

MeshEntity buildFloorMesh(Engine& engine, Scene& scene, MaterialInstance* mi, float halfExtent) {
    MeshEntity pm;
    const float h = halfExtent;
    const short4 tn = packNormalAsTangent({0, 1, 0});
    auto* verts = new SimpleVertex[4]{
        {{-h, 0.0f, -h}, tn, {0.0f, 0.0f}},
        {{ h, 0.0f, -h}, tn, {1.0f, 0.0f}},
        {{ h, 0.0f,  h}, tn, {1.0f, 1.0f}},
        {{-h, 0.0f,  h}, tn, {0.0f, 1.0f}},
    };
    auto* idx = new uint16_t[6]{0, 2, 1, 0, 3, 2};

    pm.vb = VertexBuffer::Builder()
        .vertexCount(4).bufferCount(1)
        .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3,
                   offsetof(SimpleVertex, pos), sizeof(SimpleVertex))
        .attribute(VertexAttribute::TANGENTS, 0, VertexBuffer::AttributeType::SHORT4,
                   offsetof(SimpleVertex, tangent), sizeof(SimpleVertex))
        .normalized(VertexAttribute::TANGENTS)
        .attribute(VertexAttribute::UV0, 0, VertexBuffer::AttributeType::FLOAT2,
                   offsetof(SimpleVertex, uv), sizeof(SimpleVertex))
        .build(engine);
    pm.ib = IndexBuffer::Builder().indexCount(6).bufferType(IndexBuffer::IndexType::USHORT).build(engine);
    pm.vb->setBufferAt(engine, 0, {verts, sizeof(SimpleVertex) * 4,
        [](void* p, size_t, void*) { delete[] static_cast<SimpleVertex*>(p); }});
    pm.ib->setBuffer(engine, {idx, sizeof(uint16_t) * 6,
        [](void* p, size_t, void*) { delete[] static_cast<uint16_t*>(p); }});

    pm.entity = utils::EntityManager::get().create();
    RenderableManager::Builder(1)
        .boundingBox({{0, 0, 0}, {h, 0.1f, h}})
        .material(0, mi)
        .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, pm.vb, pm.ib)
        .culling(false)
        .build(engine, pm.entity);
    scene.addEntity(pm.entity);
    return pm;
}

MeshEntity buildGroundRing(Engine& engine, Scene& scene, MaterialInstance* mi,
                           float innerR, float outerR, bool crescent) {
    MeshEntity pm;
    constexpr int kSegs = 32;
    constexpr float kPi = 3.14159265358979323846f;
    auto* verts = new SimpleVertex[kSegs * 2];
    auto* idx = new uint16_t[kSegs * 6];
    const short4 tn = packNormalAsTangent({0, 1, 0});
    for (int i = 0; i < kSegs; ++i) {
        const float u = float(i) / float(kSegs - 1);
        const float a = crescent ? (u - .5f) * 4.2f : 2.0f * kPi * float(i) / float(kSegs);
        const float r = crescent ? outerR - (outerR - innerR) * std::sin(kPi * u) : innerR;
        const float ca = std::cos(a), sa = std::sin(a);
        verts[i * 2 + 0] = {{r * ca, 0.015f, r * sa}, tn, {0.0f, float(i) / kSegs}};
        verts[i * 2 + 1] = {{outerR * ca, 0.015f, outerR * sa}, tn, {1.0f, float(i) / kSegs}};
        const uint16_t n0 = uint16_t((crescent ? std::min(i + 1, kSegs - 1) : (i + 1) % kSegs) * 2);
        const uint16_t c0 = uint16_t(i * 2);
        idx[i * 6 + 0] = c0;
        idx[i * 6 + 1] = n0;
        idx[i * 6 + 2] = uint16_t(c0 + 1);
        idx[i * 6 + 3] = uint16_t(c0 + 1);
        idx[i * 6 + 4] = n0;
        idx[i * 6 + 5] = uint16_t(n0 + 1);
    }
    pm.vb = VertexBuffer::Builder()
        .vertexCount(kSegs * 2).bufferCount(1)
        .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3,
                   offsetof(SimpleVertex, pos), sizeof(SimpleVertex))
        .attribute(VertexAttribute::TANGENTS, 0, VertexBuffer::AttributeType::SHORT4,
                   offsetof(SimpleVertex, tangent), sizeof(SimpleVertex))
        .normalized(VertexAttribute::TANGENTS)
        .attribute(VertexAttribute::UV0, 0, VertexBuffer::AttributeType::FLOAT2,
                   offsetof(SimpleVertex, uv), sizeof(SimpleVertex))
        .build(engine);
    pm.ib = IndexBuffer::Builder().indexCount(kSegs * 6).bufferType(IndexBuffer::IndexType::USHORT).build(engine);
    pm.vb->setBufferAt(engine, 0, {verts, sizeof(SimpleVertex) * kSegs * 2,
        [](void* p, size_t, void*) { delete[] static_cast<SimpleVertex*>(p); }});
    pm.ib->setBuffer(engine, {idx, sizeof(uint16_t) * kSegs * 6,
        [](void* p, size_t, void*) { delete[] static_cast<uint16_t*>(p); }});

    pm.entity = utils::EntityManager::get().create();
    RenderableManager::Builder(1)
        .boundingBox({{0, 0, 0}, {outerR, 0.1f, outerR}})
        .material(0, mi)
        .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, pm.vb, pm.ib)
        .culling(false)
        .build(engine, pm.entity);
    scene.addEntity(pm.entity);
    return pm;
}

void attachInstancedPairToScene(Engine& engine,
                                Scene& scene,
                                gltfio::FilamentAsset* fasset,
                                gltfio::FilamentInstance* bodyInst,
                                gltfio::FilamentInstance* outInst,
                                MaterialInstance* outMi,
                                utils::Entity& outWrist) {
    auto& rm = engine.getRenderableManager();
    gltfio::FilamentInstance* pair[2] = {bodyInst, outInst};
    for (int pIdx = 0; pIdx < 2; ++pIdx) {
        if (!pair[pIdx]) continue;
        const bool isOutline = (pIdx == 1);
        const utils::Entity* ents = pair[pIdx]->getEntities();
        const size_t count = pair[pIdx]->getEntityCount();
        for (size_t i = 0; i < count; ++i) {
            const char* rawName = fasset ? fasset->getName(ents[i]) : nullptr;
            const std::string name = rawName ? rawName : "";
            if (!isOutline && (name == "Right wrist" || name == "RightHand" || name.find("RightHand") != std::string::npos)) {
                outWrist = ents[i];
            }
            auto rInst = rm.getInstance(ents[i]);
            if (!rInst) continue;
            if (!isOutline) {
                scene.addEntity(ents[i]);
            } else if (!shouldSkipOutline(name)) {
                const size_t primCount = rm.getPrimitiveCount(rInst);
                for (size_t p = 0; p < primCount; ++p) rm.setMaterialInstanceAt(rInst, p, outMi);
                scene.addEntity(ents[i]);
            }
        }
    }
}

void detachInstancedPairFromScene(Scene& scene,
                                  gltfio::FilamentInstance* bodyInst,
                                  gltfio::FilamentInstance* outInst) {
    if (bodyInst) scene.removeEntities(bodyInst->getEntities(), bodyInst->getEntityCount());
    if (outInst) scene.removeEntities(outInst->getEntities(), outInst->getEntityCount());
}

void createSceneViewDefaults(Engine& engine,
                             Scene*& outScene,
                             View*& outView,
                             Camera*& outCamera,
                             utils::Entity& outCamEntity,
                             ColorGrading*& outGrading) {
    outCamEntity = utils::EntityManager::get().create();
    outCamera = engine.createCamera(outCamEntity);
    outScene = engine.createScene();
    outView = engine.createView();
    outView->setScene(outScene);
    outView->setCamera(outCamera);
    outView->setPostProcessingEnabled(true);
    outView->setMultiSampleAntiAliasingOptions({.enabled = true, .sampleCount = 4});

    View::BloomOptions bloom{};
    bloom.strength = 0.32f;
    bloom.threshold = true;
    bloom.enabled = true;
    outView->setBloomOptions(bloom);

    outGrading = ColorGrading::Builder().toneMapping(ColorGrading::ToneMapping::ACES).build(engine);
    outView->setColorGrading(outGrading);
}

void destroyMesh(Engine& engine, Scene& scene, MeshEntity& mesh) {
    if (!mesh.entity.isNull()) {
        scene.remove(mesh.entity);
        engine.destroy(mesh.entity);
        utils::EntityManager::get().destroy(mesh.entity);
        mesh.entity = utils::Entity{};
    }
    if (mesh.vb) { engine.destroy(mesh.vb); mesh.vb = nullptr; }
    if (mesh.ib) { engine.destroy(mesh.ib); mesh.ib = nullptr; }
}

void syncSkinnedInstancePose(gltfio::FilamentInstance* bodyInst,
                             gltfio::FilamentInstance* outlineInst,
                             size_t currentClip,
                             float currentTime,
                             int prevClip,
                             float prevTime,
                             float crossFadeAlpha) {
    auto apply = [&](gltfio::FilamentInstance* inst) {
        if (!inst) return;
        auto* animator = inst->getAnimator();
        if (!animator || currentClip >= animator->getAnimationCount()) return;
        animator->applyAnimation(currentClip, currentTime);
        if (prevClip >= 0 && size_t(prevClip) < animator->getAnimationCount() && crossFadeAlpha < 1.0f) {
            const float prevDur = std::max(0.01f, animator->getAnimationDuration(size_t(prevClip)));
            animator->applyCrossFade(size_t(prevClip), std::min(prevDur, prevTime),
                                     std::clamp(crossFadeAlpha, 0.0f, 1.0f));
        }
        animator->updateBoneMatrices();
    };
    apply(bodyInst);
    apply(outlineInst);
}

} // namespace desktop
