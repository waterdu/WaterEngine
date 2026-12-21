#pragma once

#include <filament/Engine.h>
#include <filament/Renderer.h>
#include <utils/Entity.h>

#include "waterengine/lua_host.hpp"
#include "waterengine/ui/canvas.hpp"
#include <filesystem>
#include <map>
#include <memory>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace filament {
class Camera;
class IndexBuffer;
class Material;
class MaterialInstance;
class Scene;
class Texture;
class VertexBuffer;
class View;
} // namespace filament

namespace desktop {

struct SafeAreaInsets {
    int left{}, top{}, right{}, bottom{};
    bool operator==(const SafeAreaInsets&) const = default;
};

using UiImageAssets = std::map<std::string, std::filesystem::path, std::less<>>;
struct HudImageCache;
struct UiImageDiagnostics {
    size_t decoded_bytes{};
    size_t cached_entries{};
    size_t failed_loads{};
};

struct UiMenuItem {
    std::string id;
    std::string label;
    std::string value;
    bool enabled = true;
    bool selected = false;

    bool operator==(const UiMenuItem&) const = default;
};

struct UiMenuPanel {
    bool visible = false;
    bool hide_hud_behind = false;
    bool backdrop = true;
    std::string heading;
    std::string subtitle;
    std::vector<UiMenuItem> items;
    std::string footer_hint;

    bool operator==(const UiMenuPanel&) const = default;
};

struct HudOverlayState {
    std::string title;
    std::string hp_text;
    float hp_ratio = 1.0f;
    std::string mana_text;
    float mana_ratio = 0.0f;
    std::string lock_badge;
    std::string alert_text;
    std::string disabled_text;
    bool alert_active = false;
    bool valid = false;
    UiMenuPanel menu;
    bool disabled_badge_visible = true;
    uint8_t cinema_black = 0;
    waterengine::script::UiFrame authored_ui;
    SafeAreaInsets authored_insets;
    waterengine::ui::InteractionState authored_input;
    // Versions of referenced "text:<handle>" UI images; a change forces a repaint.
    std::map<uint32_t, uint32_t> text_texture_versions;

    bool operator==(const HudOverlayState&) const = default;
};

// Renders a resolution-adaptive, SafeArea-aware Chinese HUD onto a transparent
// Filament View (post-processing disabled so text stays crisp over Bloom).
struct HudNarrationFonts;
class HudOverlay {
public:
    HudOverlay();
    ~HudOverlay();

    HudOverlay(const HudOverlay&) = delete;
    HudOverlay& operator=(const HudOverlay&) = delete;

    bool init(filament::Engine& engine, const std::string& matPath);
    void shutdown(filament::Engine& engine);

    void update(filament::Engine& engine, int width, int height, const HudOverlayState& state,
                const std::map<uint32_t, waterengine::script::TextTextureSlot>* text_textures = nullptr);
    void render(filament::Renderer& renderer);
    void updatePerformanceBadge(filament::Engine& engine,int left,int bottom,int width,int height,
                                const wchar_t* value);

    static std::array<float,2> screenToAuthoredUi(int width, int height, float x, float y,
        waterengine::script::UiFrame::ScaleMode mode = waterengine::script::UiFrame::ScaleMode::fit);
    void setImageAssets(UiImageAssets assets);
    void setNarrationFonts(const UiImageAssets& assets);
    void invalidateImages();
    UiImageDiagnostics imageDiagnostics() const;
    size_t authoredSurfaceBytes() const { return size_t(raster_width_) * size_t(raster_height_) * 4u; }

    static bool syncAuthoredUi(waterengine::ui::InteractionState& state,
        const waterengine::script::UiFrame& frame);
    static std::vector<waterengine::ui::Target> authoredTargets(int width, int height,
        const waterengine::script::UiFrame& frame, SafeAreaInsets insets = {},
        const waterengine::ui::InteractionState& state = {});
    static uint32_t hitTestAuthoredUi(int width, int height, float x, float y,
        const waterengine::script::UiFrame& frame, SafeAreaInsets insets = {},
        const waterengine::ui::InteractionState& state = {});
    static bool scrollAuthoredUi(int width, int height, float x, float y, float dx, float dy,
        const waterengine::script::UiFrame& frame, SafeAreaInsets insets, waterengine::ui::InteractionState& state);
    static bool revealAuthoredTarget(int width, int height, uint32_t id,
        const waterengine::script::UiFrame& frame, SafeAreaInsets insets, waterengine::ui::InteractionState& state);
    static SafeAreaInsets computeSafeArea(int width, int height);
    static float computeScale(int width, int height);
    // Returns index into menu.items hit by (mouseX, mouseY) in window pixels, or -1 if none.
    static int hitTestMenuItem(int width, int height, float mouseX, float mouseY, const UiMenuPanel& menu);

private:
    void rebuildTexture(filament::Engine& engine, int width, int height);
    void paintAndUpload(filament::Engine& engine);
    std::unique_ptr<HudNarrationFonts> narration_fonts_;

    filament::Material* material_ = nullptr;
    filament::MaterialInstance* matInstance_ = nullptr;
    filament::Texture* texture_ = nullptr;
    filament::VertexBuffer* vb_ = nullptr;
    filament::IndexBuffer* ib_ = nullptr;
    filament::Scene* scene_ = nullptr;
    filament::Camera* camera_ = nullptr;
    filament::View* view_ = nullptr;
    utils::Entity quadEntity_;
    utils::Entity camEntity_;

    int width_ = 0;
    int height_ = 0;
    int raster_width_ = 0, raster_height_ = 0;
    HudOverlayState lastState_;
    bool hasUploaded_ = false;
    std::wstring badge_text_;
    uintptr_t gdipToken_ = 0;
    std::unique_ptr<HudImageCache> images_;
};

} // namespace desktop
