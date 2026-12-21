#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace waterengine {

// Built-in deterministic 5x7 glyphs for ASCII text textures and headless tests.
// Uppercase A-Z, digits and common punctuation are covered; lowercase folds to
// uppercase and unknown bytes render as '?'.
inline const char* bitmap_text_rows(char input) {
    const char c = (input >= 'a' && input <= 'z') ? char(input - 'a' + 'A') : input;
    switch (c) {
        case 'A': return "01110100011000111111100011000110001";
        case 'B': return "11110100011000111110100011000111110";
        case 'C': return "01110100011000010000100001000101110";
        case 'D': return "11110100011000110001100011000111110";
        case 'E': return "11111100001000011110100001000011111";
        case 'F': return "11111100001000011110100001000010000";
        case 'G': return "01110100011000010111100011000101111";
        case 'H': return "10001100011000111111100011000110001";
        case 'I': return "11111001000010000100001000010011111";
        case 'J': return "00111000100001000010000101001001100";
        case 'K': return "10001100101010011000101001001010001";
        case 'L': return "10000100001000010000100001000011111";
        case 'M': return "10001110111010110101100011000110001";
        case 'N': return "10001100011100110101100111000110001";
        case 'O': return "01110100011000110001100011000101110";
        case 'P': return "11110100011000111110100001000010000";
        case 'Q': return "01110100011000110001101011001001101";
        case 'R': return "11110100011000111110101001001010001";
        case 'S': return "01111100001000001110000010000111110";
        case 'T': return "11111001000010000100001000010000100";
        case 'U': return "10001100011000110001100011000101110";
        case 'V': return "10001100011000110001100010101000100";
        case 'W': return "10001100011000110101101011101110001";
        case 'X': return "10001100010101000100010101000110001";
        case 'Y': return "10001100010101000100001000010000100";
        case 'Z': return "11111000010001000100010001000011111";
        case '0': return "01110100111001110101100111000101110";
        case '1': return "00100011000010000100001000010001110";
        case '2': return "01110100010000100010001000100011111";
        case '3': return "11110000010000101110000010000111110";
        case '4': return "00010001100101010010111110001000010";
        case '5': return "11111100001000011110000010000111110";
        case '6': return "01110100001000011110100011000101110";
        case '7': return "11111000010001000100010000100001000";
        case '8': return "01110100011000101110100011000101110";
        case '9': return "01110100011000101111000010000101110";
        case ' ': return "00000000000000000000000000000000000";
        case '.': return "00000000000000000000000000110001100";
        case ',': return "00000000000000000000011000010001000";
        case '!': return "00100001000010000100001000000000100";
        case '?': return "01110100010000100010001000000000100";
        case ':': return "00000001000010000000001000010000000";
        case '-': return "00000000000000011111000000000000000";
        case '_': return "00000000000000000000000000000011111";
        case '/': return "00001000100010001000100010001000000";
        case '+': return "00000001000010011111001000010000000";
        case '%': return "11000110010001000100010001001100011";
        case '(': return "00010001000100001000010000010000010";
        case ')': return "01000001000001000010000100010001000";
        case '\'': return "00100001000010000000000000000000000";
        case '"': return "01010010100000000000000000000000000";
        default: return "01110100010000100100001000000000100";
    }
}

// Optional bitmap glyph source loaded from a user-supplied BDF font (for
// example an OFL/GPL+font-exception CJK/Japanese bitmap font shipped by the
// project). The engine bundles no third-party font file; authorization stays
// with the project asset.
struct BitmapGlyph {
    int width = 0, height = 0;
    int xoff = 0, yoff = 0;
    int advance = 0;
    std::vector<uint8_t> coverage; // width*height, 0..255, top row first
};

struct BitmapGlyphSet {
    int pixel_height = 16;
    int ascent = 14, descent = 2;
    int default_advance = 8;
    std::unordered_map<uint32_t, BitmapGlyph> glyphs;

    bool has_glyph(uint32_t cp) const { return glyphs.find(cp) != glyphs.end(); }
};

// Parses a plain-text Adobe BDF bitmap font. Supported records: FONTBOUNDINGBOX,
// FONT_ASCENT/FONT_DESCENT, DWIDTH, BBX, ENCODING, BITMAP/ENDCHAR. Returns false
// with a diagnostic on malformed input or an empty glyph table.
inline bool parse_bdf_font(std::string_view text, BitmapGlyphSet& out, std::string* error = nullptr) {
    const auto fail = [&](const char* why) {
        if (error) *error = why;
        return false;
    };
    BitmapGlyphSet parsed;
    bool have_bbox = false, have_endfont = false;
    int bbox_w = 8, bbox_h = 16, bbox_yoff = -2;
    bool in_char = false;
    uint32_t encoding = 0xFFFFFFFFu;
    bool has_encoding = false;
    int dwidth = 0, bbw = 0, bbh = 0, bbx_off = 0, bby_off = 0;
    bool rows_bad = false;
    std::vector<uint8_t> coverage;
    size_t cursor = 0;
    const auto next_line = [&](std::string_view& line) {
        if (cursor >= text.size()) return false;
        size_t end = text.find('\n', cursor);
        if (end == std::string_view::npos) end = text.size();
        line = text.substr(cursor, end - cursor);
        cursor = (end < text.size()) ? end + 1 : text.size();
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        return true;
    };
    std::string_view line;
    bool in_bitmap = false;
    int bitmap_row = 0;
    const auto finish_bitmap = [&]() {
        if (encoding != 0xFFFFFFFFu && bbh >= 0 && bbw >= 0 && bitmap_row == bbh && !rows_bad) {
            BitmapGlyph g;
            g.width = bbw;
            g.height = bbh;
            g.xoff = bbx_off;
            g.yoff = bby_off;
            g.advance = dwidth > 0 ? dwidth : std::max(bbw, 1);
            g.coverage = coverage;
            parsed.glyphs[encoding] = std::move(g);
        }
        in_char = false;
        in_bitmap = false;
        has_encoding = false;
        encoding = 0xFFFFFFFFu;
        dwidth = bbw = bbh = bbx_off = bby_off = 0;
        rows_bad = false;
        coverage.clear();
        bitmap_row = 0;
    };
    while (next_line(line)) {
        if (in_bitmap) {
            if (line == "ENDCHAR") { finish_bitmap(); continue; }
            if (bitmap_row >= bbh) { rows_bad = true; continue; }
            const size_t bytes = size_t((bbw + 7) / 8);
            if (bytes == 0 || line.size() < bytes * 2) { rows_bad = true; continue; }
            for (size_t b = 0; b < bytes; ++b) {
                auto hex = [](char c) -> int {
                    if (c >= '0' && c <= '9') return c - '0';
                    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                    return -1;
                };
                const int hi = hex(line[b * 2]), lo = hex(line[b * 2 + 1]);
                if (hi < 0 || lo < 0) { rows_bad = true; break; }
                const uint8_t byte = uint8_t((hi << 4) | lo);
                for (int bit = 0; bit < 8; ++bit) {
                    const int x = int(b * 8) + bit;
                    if (x >= bbw) break;
                    coverage.push_back((byte & (0x80u >> bit)) ? 255u : 0u);
                }
            }
            ++bitmap_row;
            continue;
        }
        if (line.empty()) continue;
        size_t sp = line.find(' ');
        const std::string_view key = line.substr(0, sp);
        const std::string_view rest = sp == std::string_view::npos ? std::string_view{} : line.substr(sp + 1);
        auto read_ints = [](std::string_view s, int* out, int max) {
            int n = 0;
            size_t p = 0;
            while (p < s.size() && n < max) {
                while (p < s.size() && s[p] == ' ') ++p;
                if (p >= s.size()) break;
                bool neg = false;
                if (s[p] == '-') { neg = true; ++p; }
                else if (s[p] == '+') ++p;
                int v = 0; bool any = false;
                while (p < s.size() && s[p] >= '0' && s[p] <= '9') { v = v * 10 + (s[p] - '0'); ++p; any = true; }
                if (!any) return n;
                out[n++] = neg ? -v : v;
            }
            return n;
        };
        int vals[4]{};
        if (key == "FONTBOUNDINGBOX") {
            if (read_ints(rest, vals, 4) != 4 || vals[0] <= 0 || vals[0] > 256 || vals[1] <= 0 || vals[1] > 256)
                return fail("invalid FONTBOUNDINGBOX");
            bbox_w = vals[0]; bbox_h = vals[1]; bbox_yoff = vals[3]; have_bbox = true;
            parsed.pixel_height = bbox_h;
            parsed.ascent = bbox_h + bbox_yoff;
            parsed.descent = -bbox_yoff;
            parsed.default_advance = std::max(1, bbox_w / 2);
        } else if (key == "FONT_ASCENT") {
            if (read_ints(rest, vals, 4) >= 1) parsed.ascent = vals[0];
        } else if (key == "FONT_DESCENT") {
            if (read_ints(rest, vals, 4) >= 1) parsed.descent = vals[0];
        } else if (key == "STARTCHAR") {
            if (in_char) return fail("nested STARTCHAR");
            in_char = true; has_encoding = false; encoding = 0xFFFFFFFFu;
        } else if (key == "ENCODING") {
            const int n = read_ints(rest, vals, 4);
            if (n >= 1 && vals[0] >= 0) { encoding = uint32_t(vals[0]); has_encoding = true; }
        } else if (key == "DWIDTH") {
            if (read_ints(rest, vals, 4) >= 1) dwidth = vals[0];
        } else if (key == "BBX") {
            if (read_ints(rest, vals, 4) != 4 || vals[0] < 0 || vals[1] < 0 || vals[0] > 256 || vals[1] > 256)
                return fail("invalid BBX");
            bbw = vals[0]; bbh = vals[1]; bbx_off = vals[2]; bby_off = vals[3];
        } else if (key == "BITMAP") {
            if (!in_char || !has_encoding) return fail("BITMAP outside encoded character");
            in_bitmap = true; bitmap_row = 0; rows_bad = false;
            coverage.assign(size_t(bbw) * size_t(bbh), 0);
        } else if (key == "ENDCHAR") {
            if (in_char) finish_bitmap();
        } else if (key == "ENDFONT") {
            have_endfont = true;
            break;
        }
    }
    if (in_bitmap || in_char) return fail("unterminated character");
    (void)have_bbox;
    (void)have_endfont;
    if (parsed.glyphs.empty()) return fail("font has no encoded glyphs");
    if (parsed.ascent <= 0) parsed.ascent = std::max(1, parsed.pixel_height - parsed.descent);
    if (parsed.ascent + parsed.descent <= 0) parsed.descent = 0;
    if (parsed.default_advance <= 0) parsed.default_advance = std::max(1, parsed.pixel_height / 2);
    out = std::move(parsed);
    return true;
}

struct BitmapTextOptions {
    int font_size = 16;
    uint32_t color_rgba = 0xffffffffu;
    uint32_t background_rgba = 0x00000000u;
    int padding = -1;
    bool center = false;
    // E5 layout options (defaults preserve the legacy single-line renderer).
    int max_width = 0;               // 0 = no wrapping; else wrap content pixels
    std::string align;               // "", "left", "center", "right"
    int line_height_percent = 120;   // 100..300
    bool outline = false;
    int outline_px = 1;              // 1..8
    uint32_t outline_rgba = 0x000000ffu;
    const BitmapGlyphSet* font = nullptr; // optional user BDF font (CJK/Japanese)
};

struct BitmapTextResult {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
};

// Strict UTF-8 decoder: returns false on malformed sequences or control bytes
// other than '\n'. Used by both the renderer and the Lua option validator.
inline bool decode_utf8_codepoint(std::string_view text, size_t& pos, uint32_t& out) {
    if (pos >= text.size()) return false;
    const auto b0 = uint8_t(text[pos]);
    if (b0 < 0x80) { out = b0; ++pos; return true; }
    int extra = 0;
    uint32_t cp = 0;
    if ((b0 & 0xE0) == 0xC0) { cp = b0 & 0x1Fu; extra = 1; if (cp < 2) return false; }
    else if ((b0 & 0xF0) == 0xE0) { cp = b0 & 0x0Fu; extra = 2; }
    else if ((b0 & 0xF8) == 0xF0) { cp = b0 & 0x07u; extra = 3; if (cp > 4) return false; }
    else return false;
    if (pos + size_t(extra) >= text.size()) return false;
    for (int i = 1; i <= extra; ++i) {
        const auto b = uint8_t(text[pos + size_t(i)]);
        if ((b & 0xC0) != 0x80) return false;
        cp = (cp << 6) | (b & 0x3F);
    }
    if ((extra == 2 && cp < 0x800) || (extra == 3 && cp < 0x10000) || cp > 0x10FFFF ||
        (cp >= 0xD800 && cp <= 0xDFFF))
        return false;
    pos += size_t(extra) + 1;
    out = cp;
    return true;
}

inline bool valid_bitmap_text_utf8(std::string_view text) {
    size_t pos = 0;
    while (pos < text.size()) {
        uint32_t cp = 0;
        if (!decode_utf8_codepoint(text, pos, cp)) return false;
        if (cp < 0x20 && cp != 0x0A) return false;
        if (cp == 0x7F) return false;
    }
    return true;
}

inline BitmapTextResult render_bitmap_text(std::string_view text, const BitmapTextOptions& options) {
    BitmapTextResult out;
    if (text.empty()) return out;
    struct SrcGlyph {
        int draw_w = 0, draw_h = 0, advance = 0;
        int xoff = 0, top = 0; // top relative to line top (builtin) or baseline (custom)
        std::vector<uint8_t> cov; // draw_w * draw_h
        bool custom = false;
    };
    const int scale = std::clamp(options.font_size / 7, 1, 16);
    const int builtin_w = 5 * scale, builtin_h = 7 * scale, builtin_adv = 6 * scale;
    const int font_scale = options.font
        ? std::clamp(options.font_size / std::max(1, options.font->pixel_height), 1, 8) : 1;
    const int custom_ascent = options.font ? options.font->ascent * font_scale : 0;
    const int custom_line_h = options.font
        ? std::max(1, (options.font->ascent + options.font->descent) * font_scale) : builtin_h;
    const int base_line_h = options.font ? custom_line_h : builtin_h;
    const int line_spacing = std::max(1, int(std::lround(
        float(base_line_h) * float(std::clamp(options.line_height_percent, 100, 300)) / 100.f)));

    const auto make_glyph = [&](uint32_t cp) {
        SrcGlyph g;
        if (options.font) {
            const auto it = options.font->glyphs.find(cp);
            if (it != options.font->glyphs.end()) {
                const auto& b = it->second;
                g.custom = true;
                g.draw_w = b.width * font_scale;
                g.draw_h = b.height * font_scale;
                g.advance = std::max(1, b.advance) * font_scale;
                g.xoff = b.xoff * font_scale;
                // Baseline-relative top: BDF BBX yoff is offset to bitmap lower edge.
                g.top = -(b.yoff + b.height) * font_scale;
                g.cov.assign(size_t(std::max(0, g.draw_w)) * size_t(std::max(0, g.draw_h)), 0);
                for (int y = 0; y < b.height; ++y)
                    for (int x = 0; x < b.width; ++x) {
                        const uint8_t v = b.coverage[size_t(y) * size_t(b.width) + size_t(x)];
                        if (!v) continue;
                        for (int sy = 0; sy < font_scale; ++sy)
                            for (int sx = 0; sx < font_scale; ++sx)
                                g.cov[size_t(y * font_scale + sy) * size_t(g.draw_w) +
                                      size_t(x * font_scale + sx)] = v;
                    }
                return g;
            }
            if (cp >= 0x80) {
                // Deterministic tofu box for glyphs absent from the loaded BDF.
                g.custom = true;
                g.draw_w = g.draw_h = std::max(4, options.font->pixel_height * font_scale * 3 / 4);
                g.advance = std::max(g.draw_w + font_scale, options.font->default_advance * font_scale);
                g.top = -(g.draw_h); // sits on baseline
                g.cov.assign(size_t(g.draw_w) * size_t(g.draw_h), 0);
                for (int x = 0; x < g.draw_w; ++x) {
                    g.cov[size_t(x)] = 255u;
                    g.cov[size_t(g.draw_h - 1) * size_t(g.draw_w) + size_t(x)] = 255u;
                }
                for (int y = 0; y < g.draw_h; ++y) {
                    g.cov[size_t(y) * size_t(g.draw_w)] = 255u;
                    g.cov[size_t(y) * size_t(g.draw_w) + size_t(g.draw_w - 1)] = 255u;
                }
                return g;
            }
        }
        if (cp >= 0x80) cp = '?';
        const char* rows = bitmap_text_rows(char(cp));
        g.custom = false;
        g.draw_w = builtin_w; g.draw_h = builtin_h;
        g.advance = builtin_adv; g.xoff = 0; g.top = 0;
        g.cov.assign(size_t(builtin_w) * size_t(builtin_h), 0);
        for (int gy = 0; gy < 7; ++gy)
            for (int gx = 0; gx < 5; ++gx)
                if (rows[gy * 5 + gx] == '1')
                    for (int sy = 0; sy < scale; ++sy)
                        for (int sx = 0; sx < scale; ++sx)
                            g.cov[size_t(gy * scale + sy) * size_t(builtin_w) + size_t(gx * scale + sx)] = 255u;
        return g;
    };

    // Decode into a flat sequence; explicit '\n' flushes the current line.
    struct Placed { SrcGlyph glyph; int x = 0; };
    struct Line { std::vector<Placed> glyphs; int width = 0; };
    std::vector<Line> lines;
    std::vector<uint32_t> current_cps;
    const auto flush_line = [&](std::vector<uint32_t> cps) {
        Line line;
        int pen = 0;
        std::vector<Placed> placed;
        for (const uint32_t cp : cps) {
            SrcGlyph g = make_glyph(cp);
            placed.push_back({std::move(g), pen});
            pen += placed.back().glyph.advance;
        }
        if (!placed.empty()) line.width = pen - (placed.back().glyph.advance - placed.back().glyph.draw_w);
        line.glyphs = std::move(placed);
        lines.push_back(std::move(line));
    };
    std::vector<std::vector<uint32_t>> raw_lines;
    {
        size_t pos = 0;
        while (pos < text.size()) {
            uint32_t cp = 0;
            if (!decode_utf8_codepoint(text, pos, cp)) { cp = '?'; }
            if (cp == 0x0A) { raw_lines.push_back(std::move(current_cps)); current_cps.clear(); }
            else current_cps.push_back(cp);
        }
        raw_lines.push_back(std::move(current_cps));
    }
    const int max_content = options.max_width > 0 ? std::clamp(options.max_width, 16, 2048) : 0;
    if (max_content == 0) {
        for (auto& cps : raw_lines) flush_line(std::move(cps));
    } else {
        // Greedy wrap at glyph boundaries; prefer the last ASCII space when one fits.
        for (const auto& cps : raw_lines) {
            std::vector<uint32_t> cur;
            int cur_w = 0;
            size_t last_space = std::string::npos;
            int width_at_space = 0;
            for (const uint32_t cp : cps) {
                SrcGlyph g = make_glyph(cp);
                if (!cur.empty() && cur_w + g.draw_w > max_content) {
                    if (cp == ' ') continue; // drop leading space after wrap
                    if (last_space != std::string::npos && last_space > 0 &&
                        last_space + 1 < cur.size()) {
                        std::vector<uint32_t> head(cur.begin(), cur.begin() + std::ptrdiff_t(last_space));
                        std::vector<uint32_t> tail(cur.begin() + std::ptrdiff_t(last_space + 1), cur.end());
                        flush_line(std::move(head));
                        cur = std::move(tail);
                        cur.push_back(cp);
                        // Recompute width for wrapped tail.
                        cur_w = 0;
                        for (const auto c : cur) cur_w += make_glyph(c).advance;
                    } else {
                        flush_line(std::move(cur));
                        cur.clear();
                        cur.push_back(cp);
                        cur_w = g.advance;
                    }
                    last_space = std::string::npos;
                    width_at_space = 0;
                    continue;
                }
                if (cp == ' ') { last_space = cur.size(); width_at_space = cur_w; }
                (void)width_at_space;
                cur.push_back(cp);
                cur_w += g.advance;
            }
            if (!cur.empty()) flush_line(std::move(cur));
        }
        if (lines.empty()) lines.push_back(Line{});
    }

    const int padding = options.padding >= 0 ? options.padding : 2 * scale;
    int content_w = 0;
    for (const auto& line : lines) content_w = std::max(content_w, line.width);
    if (max_content > 0) content_w = max_content;
    const std::string align = !options.align.empty() ? options.align : (options.center ? "center" : "left");
    out.width = std::max(1, padding * 2 + content_w);
    out.height = std::max(1, padding * 2 + base_line_h +
        (lines.empty() ? 0 : int(lines.size() - 1) * line_spacing));
    out.rgba.assign(size_t(out.width) * size_t(out.height) * 4, 0);

    const auto blend_pixel = [&](int x, int y, uint32_t color, float coverage) {
        if (x < 0 || y < 0 || x >= out.width || y >= out.height || coverage <= 0.f) return;
        const float a = std::clamp(coverage * float(color & 255u) / 255.f, 0.f, 1.f);
        auto* p = &out.rgba[(size_t(y) * size_t(out.width) + size_t(x)) * 4];
        const uint8_t sr = uint8_t(color >> 24), sg = uint8_t(color >> 16),
                      sb = uint8_t(color >> 8);
        // Existing alpha is interpreted as straight pixel alpha.
        const float da = float(p[3]) / 255.f;
        const float oa = a + da * (1.f - a);
        if (oa > 1e-5f) {
            p[0] = uint8_t(std::lround((float(sr) * a + float(p[0]) * da * (1.f - a)) / oa));
            p[1] = uint8_t(std::lround((float(sg) * a + float(p[1]) * da * (1.f - a)) / oa));
            p[2] = uint8_t(std::lround((float(sb) * a + float(p[2]) * da * (1.f - a)) / oa));
        }
        p[3] = uint8_t(std::lround(std::clamp(oa, 0.f, 1.f) * 255.f));
    };
    if ((options.background_rgba & 255u) != 0)
        for (int y = 0; y < out.height; ++y)
            for (int x = 0; x < out.width; ++x) {
                auto* p = &out.rgba[(size_t(y) * size_t(out.width) + size_t(x)) * 4];
                p[0] = uint8_t(options.background_rgba >> 24);
                p[1] = uint8_t(options.background_rgba >> 16);
                p[2] = uint8_t(options.background_rgba >> 8);
                p[3] = uint8_t(options.background_rgba);
            }

    for (size_t li = 0; li < lines.size(); ++li) {
        const auto& line = lines[li];
        const int line_w = line.width;
        int offset_x = 0;
        if (align == "center") offset_x = (content_w - line_w) / 2;
        else if (align == "right") offset_x = content_w - line_w;
        offset_x = std::max(0, offset_x) + padding;
        int line_top = padding + int(li) * line_spacing;
        int baseline = line_top + (options.font ? custom_ascent : 0);
        for (const auto& placed : line.glyphs) {
            const auto& g = placed.glyph;
            const int gx0 = offset_x + placed.x + g.xoff;
            const int gy0 = g.custom ? baseline + g.top : (options.font ? baseline - g.draw_h : line_top);
            if (options.outline && options.outline_px > 0) {
                const int r = std::clamp(options.outline_px, 1, 8);
                for (int y = 0; y < g.draw_h; ++y)
                    for (int x = 0; x < g.draw_w; ++x) {
                        const uint8_t c = g.cov[size_t(y) * size_t(g.draw_w) + size_t(x)];
                        if (!c) continue;
                        for (int dy = -r; dy <= r; ++dy)
                            for (int dx = -r; dx <= r; ++dx) {
                                if (dx == 0 && dy == 0) continue;
                                if (dx * dx + dy * dy > r * r) continue;
                                blend_pixel(gx0 + x + dx, gy0 + y + dy, options.outline_rgba, float(c) / 255.f);
                            }
                    }
            }
            for (int y = 0; y < g.draw_h; ++y)
                for (int x = 0; x < g.draw_w; ++x) {
                    const uint8_t c = g.cov[size_t(y) * size_t(g.draw_w) + size_t(x)];
                    if (c) blend_pixel(gx0 + x, gy0 + y, options.color_rgba, float(c) / 255.f);
                }
        }
    }
    return out;
}

} // namespace waterengine