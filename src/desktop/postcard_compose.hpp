#pragma once

#include "waterengine/lua_host.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <gdiplus.h>
#endif

namespace desktop {

// Composes an in-memory RGBA frame into a bordered postcard with an optional
// caption band. Windows uses GDI+ for UTF-8 caption rasterization; other
// platforms get the border/band only (caption omitted).
inline bool compose_postcard(const std::vector<uint8_t>& rgba, int w, int h,
                             const waterengine::script::ScreenshotStyle& style,
                             std::vector<uint8_t>& out, int& out_w, int& out_h) {
    if (w <= 0 || h <= 0 || rgba.size() < size_t(w) * size_t(h) * 4) return false;
    const int border = style.border_percent > 0 ? std::max(1, w * style.border_percent / 100) : 0;
    const int band = style.band_percent > 0 && !style.caption.empty() ? std::max(1, h * style.band_percent / 100) : 0;
    out_w = w + border * 2;
    out_h = h + border * 2 + band;
    out.assign(size_t(out_w) * size_t(out_h) * 4, 0);
    const auto put = [&](uint32_t rgb) {
        return std::array<uint8_t, 4>{uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb), 255};
    };
    const auto border_px = put(style.border_rgb);
    const auto band_px = put(style.band_rgb);
    for (int y = 0; y < out_h; ++y) {
        for (int x = 0; x < out_w; ++x) {
            auto* dst = &out[(size_t(y) * size_t(out_w) + size_t(x)) * 4];
            const bool inside_image = x >= border && x < border + w && y >= border && y < border + h;
            if (inside_image) {
                const auto* src = &rgba[(size_t(y - border) * size_t(w) + size_t(x - border)) * 4];
                std::copy_n(src, 4, dst);
            } else if (y >= border + h) {
                std::copy_n(band_px.begin(), 4, dst);
            } else {
                std::copy_n(border_px.begin(), 4, dst);
            }
        }
    }
#ifdef _WIN32
    if (band > 0 && !style.caption.empty()) {
        Gdiplus::GdiplusStartupInput input;
        ULONG_PTR token = 0;
        if (Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok) {
            const size_t pixels = size_t(out_w) * size_t(out_h);
            std::vector<uint8_t> bgra(pixels * 4);
            for (size_t i = 0; i < pixels; ++i) {
                bgra[i * 4 + 0] = out[i * 4 + 2];
                bgra[i * 4 + 1] = out[i * 4 + 1];
                bgra[i * 4 + 2] = out[i * 4 + 0];
                bgra[i * 4 + 3] = out[i * 4 + 3];
            }
            {
                Gdiplus::Bitmap canvas(out_w, out_h, out_w * 4, PixelFormat32bppARGB, bgra.data());
                Gdiplus::Graphics g(&canvas);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
                const auto color = [&](uint32_t rgb) {
                    return Gdiplus::Color(255, uint8_t(rgb >> 16), uint8_t(rgb >> 8), uint8_t(rgb));
                };
                Gdiplus::SolidBrush band_brush(color(style.band_rgb));
                g.FillRectangle(&band_brush, 0, border + h, out_w, band);
                const int size = style.caption_size_px > 0 ? style.caption_size_px
                    : std::clamp(band * 9 / 20, 12, 64);
                Gdiplus::FontFamily family(L"Microsoft YaHei");
                Gdiplus::Font fallback(Gdiplus::FontFamily::GenericSansSerif(), float(size),
                                       Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                Gdiplus::Font font(&family, float(size), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                const auto* chosen = font.GetLastStatus() == Gdiplus::Ok ? &font : &fallback;
                const int wide_len = MultiByteToWideChar(CP_UTF8, 0, style.caption.c_str(),
                    int(style.caption.size()), nullptr, 0);
                std::wstring wide(size_t(std::max(wide_len, 0)), L'\0');
                if (wide_len > 0)
                    MultiByteToWideChar(CP_UTF8, 0, style.caption.c_str(), int(style.caption.size()),
                                        wide.data(), wide_len);
                Gdiplus::SolidBrush text_brush(color(style.caption_rgb));
                Gdiplus::StringFormat fmt;
                fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
                fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
                Gdiplus::RectF rect(float(border + 8), float(border + h), float(out_w - border * 2 - 16), float(band));
                g.DrawString(wide.c_str(), int(wide.size()), chosen, rect, &fmt, &text_brush);
            }
            for (size_t i = 0; i < pixels; ++i) {
                out[i * 4 + 0] = bgra[i * 4 + 2];
                out[i * 4 + 1] = bgra[i * 4 + 1];
                out[i * 4 + 2] = bgra[i * 4 + 0];
                out[i * 4 + 3] = bgra[i * 4 + 3];
            }
            Gdiplus::GdiplusShutdown(token);
        }
    }
#endif
    return true;
}

} // namespace desktop