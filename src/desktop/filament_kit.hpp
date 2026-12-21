#pragma once

#include <filament/Camera.h>
#include <filament/ColorGrading.h>
#include <filament/Engine.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/RenderableManager.h>
#include <filament/Scene.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <filament/VertexBuffer.h>
#include <gltfio/FilamentAsset.h>
#include <gltfio/FilamentInstance.h>
#include <gltfio/MaterialProvider.h>
#include <math/vec2.h>
#include <math/vec3.h>
#include <math/vec4.h>
#include <utils/Entity.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace desktop {

// Reusable Filament desktop rendering helpers shared by WaterEngine tools and games.
// Keeps toon material binding, backface outline filtering, procedural geometry, and
// body+outline gltfio::Animator bone synchronization in one place.

std::string toLowerAscii(std::string s);

// Returns true for facial decals / translucent parts that must skip backface outline.
bool shouldSkipOutline(const std::string& rawName);

class ToonMaterialProvider final : public filament::gltfio::MaterialProvider {
public:
    void set_mask_material(filament::Material* material) noexcept { mask_ = material; }
    void setLighting(filament::math::float3 direction, filament::math::float3 fill,
                     filament::math::float3 key) noexcept {
        lightDir_ = direction; shadowTint_ = fill; keyColor_ = key;
    }
    ToonMaterialProvider(filament::Engine& engine,
                         filament::Material* opaqueMat,
                         filament::Material* alphaMat,
                         filament::Texture* fallbackWhite,
                         filament::math::float3 lightDir,
                         filament::math::float3 shadowTint);

    filament::MaterialInstance* createMaterialInstance(
        filament::gltfio::MaterialKey* config,
        filament::gltfio::UvMap* uvmap,
        const char* label,
        const char* extras) override;

    filament::Material* getMaterial(
        filament::gltfio::MaterialKey* config,
        filament::gltfio::UvMap* uvmap,
        const char* label) override;

    const filament::Material* const* getMaterials() const noexcept override { return materials_; }
    size_t getMaterialsCount() const noexcept override { return 2; }
    void destroyMaterials() override {}
    bool needsDummyData(filament::VertexAttribute attrib) const noexcept override;

private:
    filament::Engine& engine_;
    filament::Material* materials_[2];
    filament::Material* mask_ = nullptr;
    filament::Texture* fallbackWhite_;
    filament::math::float3 lightDir_;
    filament::math::float3 shadowTint_;
    filament::math::float3 keyColor_{1.0f,1.0f,1.0f};
    filament::TextureSampler sampler_;
};

filament::Material* loadMaterialFile(filament::Engine& engine, const std::string& path);
filament::Texture* createWhiteTexture(filament::Engine& engine);

// Deliberately only an override of the existing parameters in a single
// instantiated GLB slot; never touches shared Material or shader objects.
enum class ToonSlotResult { applied, missing, ambiguous, incompatible };
ToonSlotResult applyToonSlot(filament::gltfio::FilamentInstance& instance,std::string_view slot,
                            std::optional<uint32_t> tint_rgb,std::optional<uint32_t> emissive_rgb,
                            float emissive_strength,
                            std::optional<int> translucency_percent = std::nullopt,
                            std::optional<int> wetness_percent = std::nullopt,
                            std::optional<int> procedural_cutout_percent = std::nullopt,
                            std::optional<int> skin_wrap_percent = std::nullopt,
                            std::optional<int> triplanar_rock_percent = std::nullopt,
                            std::optional<int> surface_class = std::nullopt,
                            std::optional<int> vertex_color_percent = std::nullopt,
                            filament::MaterialInstance** bound = nullptr);

struct FabricAppearance {
    float optical_depth{};  // Beer-Lambert optical depth at normal incidence
    float edge{};
    float sheen{};
    float roughness{.5f};
    float cap{1.f};
    float min_nv{.18f};
    uint32_t lining_rgb{0xffffffu}; // sRGB, used only by opaque composition
    // Interpret the base texture alpha as a fabric-coverage mask instead of visibility.
    // Unmarked texels remain solid. Off: honor the ordinary texture and factor alpha.
    bool mask_from_base_alpha{};
    float alpha_scale{1.f};
};

// Exact named, unique slot; disabled/unsupported slots never alter another primitive.
// OPAQUE composites over lining; BLEND retains its depth and blends over the scene.
// nullptr disables the layer without changing any original material parameters.
ToonSlotResult applyFabricSlot(filament::gltfio::FilamentInstance& instance,
                              std::string_view exact_name,const FabricAppearance* spec);

struct SimpleVertex {
    filament::math::float3 pos;
    filament::math::short4 tangent;
    filament::math::float2 uv;
};

filament::math::short4 packNormalAsTangent(filament::math::float3 n);

struct MeshEntity {
    filament::VertexBuffer* vb = nullptr;
    filament::IndexBuffer* ib = nullptr;
    utils::Entity entity;
};

MeshEntity buildFloorMesh(filament::Engine& engine, filament::Scene& scene,
                          filament::MaterialInstance* mi, float halfExtent = 8.0f);

MeshEntity buildGroundRing(filament::Engine& engine, filament::Scene& scene,
                           filament::MaterialInstance* mi,
                           float innerR, float outerR, bool crescent = false);

void destroyMesh(filament::Engine& engine, filament::Scene& scene, MeshEntity& mesh);

// Attaches a body + backface-outline gltfio pair to the Filament scene, applying outline
// material to non-skipped parts and optionally resolving a right-hand attachment entity.
void attachInstancedPairToScene(filament::Engine& engine,
                                filament::Scene& scene,
                                filament::gltfio::FilamentAsset* fasset,
                                filament::gltfio::FilamentInstance* bodyInst,
                                filament::gltfio::FilamentInstance* outInst,
                                filament::MaterialInstance* outMi,
                                utils::Entity& outWrist);

void detachInstancedPairFromScene(filament::Scene& scene,
                                  filament::gltfio::FilamentInstance* bodyInst,
                                  filament::gltfio::FilamentInstance* outInst);

// Creates a default Filament Scene, View (ACES tone mapping, 4x MSAA, subtle bloom),
// and Camera entity ready for 3D battle / preview rendering.
void createSceneViewDefaults(filament::Engine& engine,
                             filament::Scene*& outScene,
                             filament::View*& outView,
                             filament::Camera*& outCamera,
                             utils::Entity& outCamEntity,
                             filament::ColorGrading*& outGrading);

// Synchronizes gltfio::Animator pose, optional cross-fade, and GPU bone matrices
// identically across a character body instance and its paired backface outline instance.
void syncSkinnedInstancePose(filament::gltfio::FilamentInstance* bodyInst,
                             filament::gltfio::FilamentInstance* outlineInst,
                             size_t currentClip,
                             float currentTime,
                             int prevClip = -1,
                             float prevTime = 0.0f,
                             float crossFadeAlpha = 1.0f);

} // namespace desktop
