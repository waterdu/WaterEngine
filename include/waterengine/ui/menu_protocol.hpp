#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace waterengine::ui {

enum class MenuItemKind : std::uint8_t {
    Button = 0,
    Toggle = 1,
    Slider = 2,
    Carousel = 3,
    Label = 4
};

struct MenuItemView {
    std::string id;
    std::string label;
    std::string value_text;
    MenuItemKind kind = MenuItemKind::Button;
    bool enabled = true;
    bool selected = false;
};

struct MenuViewState {
    bool visible = false;
    bool backdrop = true;
    std::string screen_id;
    std::string title;
    std::string subtitle;
    std::string status_banner;
    std::string footer_hint;
    std::vector<MenuItemView> items;

    bool operator==(const MenuViewState&) const = default;
};

enum class MenuNavEvent : std::uint8_t {
    None = 0,
    Up = 1,
    Down = 2,
    Left = 3,
    Right = 4,
    Confirm = 5,
    Cancel = 6
};

} // namespace waterengine::ui
