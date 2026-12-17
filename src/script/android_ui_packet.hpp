#pragma once

#include "waterengine/ui/surface_ui.hpp"

#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

namespace waterengine::runner::android {
// The Activity receives UTF-8 bytes, not NewStringUTF's modified encoding.
inline std::string authored_ui_packet(const ui::SurfaceSnapshot& snap) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(8);
    const auto str = [&](std::string_view s) {
        constexpr char hex[]="0123456789abcdef";
        out << '"';
        for (unsigned char c:s) {
            if (c=='"' || c=='\\') out << '\\' << char(c);
            else if (c<32) out << "\\u00" << hex[c>>4] << hex[c&15];
            else out << char(c);
        }
        out << '"';
    };
    const auto rect = [&](const ui::Rect& r) {
        out << '[' << r.x << ',' << r.y << ',' << r.w << ',' << r.h << ']';
    };
    const auto color = [&](const char* key,std::optional<uint32_t> v) {
        if (v) out << ",\"" << key << "\":" << *v;
    };
    out << "{\"version\":1,\"generation\":" << snap.stamp.generation
        << ",\"revision\":" << snap.stamp.revision
        << ",\"width\":" << snap.metrics.width << ",\"height\":" << snap.metrics.height
        << ",\"scale\":" << snap.viewport.scale
        << ",\"active\":" << (!snap.frame.commands.empty() && snap.viewport.scale>0 ? "true":"false")
        << ",\"hideLegacy\":" << (snap.frame.hide_legacy?"true":"false")
        << ",\"locale\":";
    str(snap.frame.locale);
    out << ",\"items\":[";
    bool first=true;
    for (const auto& d:snap.draw) {
        const auto& c=snap.frame.commands.at(d.command_index);
        if (!first) out << ',';
        first=false;
        out << "{\"kind\":" << int(c.kind) << ",\"id\":" << c.id << ",\"box\":";
        rect(d.box);
        out << ",\"clip\":";
        rect(d.clip);
        out << ",\"color\":" << c.color << ",\"radius\":" << c.radius
            << ",\"hovered\":" << (d.hovered?"true":"false")
            << ",\"pressed\":" << (d.pressed?"true":"false")
            << ",\"focused\":" << (d.focused?"true":"false")
            << ",\"disabled\":" << (c.disabled?"true":"false");
        color("to",c.to); color("stroke",c.stroke); color("hover",c.hover_color);
        color("press",c.press_color); color("focus",c.focus_color); color("disabledColor",c.disabled_color);
        if (c.kind==script::UiCommand::Kind::image) {
            out << ",\"fit\":" << int(c.fit) << ",\"asset\":";
            str(c.asset);
            if (c.crop) {
                out << ",\"crop\":";
                rect({c.crop->x,c.crop->y,c.crop->w,c.crop->h});
            }
        } else if (c.kind==script::UiCommand::Kind::text) {
            out << ",\"size\":" << c.size << ",\"align\":" << int(c.align)
                << ",\"overflow\":" << int(c.overflow)
                << ",\"bold\":" << (c.bold?"true":"false") << ",\"font\":";
            str(c.font_family);
            out << ",\"text\":";
            str(c.text);
        } else if (c.kind==script::UiCommand::Kind::progress) {
            out << ",\"value\":" << c.value << ",\"reverse\":" << (c.reverse?"true":"false");
            color("fillTo",c.fill_to);
        }
        out << '}';
    }
    return std::move(out).str()+"]}";
}
} // namespace waterengine::runner::android
