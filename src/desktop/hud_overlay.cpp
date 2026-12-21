#include "hud_overlay.hpp"
#include "waterengine/ui/narration_cells.hpp"
#include <fstream>
#include <iostream>
#include "waterengine/ui/frame_layout.hpp"

#include <SDL3/SDL.h>
#include <filament/Camera.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/RenderableManager.h>
#include <filament/Scene.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <filament/VertexBuffer.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <math/vec2.h>
#include <math/vec3.h>
#include <utils/EntityManager.h>

#include <windows.h>
#include <gdiplus.h>
#include <Shlwapi.h>
#include <cwctype>
#include <fstream>
#include <set>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <vector>

namespace desktop {
namespace {

using namespace filament;
using namespace filament::math;
using namespace Gdiplus;
using GColor = Gdiplus::Color;

struct QuadVertex {
    float3 pos;
    float2 uv;
};

std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
    if (needed <= 0) return L"\uFFFD";
    std::wstring out(size_t(needed), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), out.data(), needed)) return L"\uFFFD";
    return out;
}

void addRoundedRectPath(GraphicsPath& path, REAL x, REAL y, REAL w, REAL h, REAL r) {
    const REAL d = std::min(r * 2.0f, std::min(w, h));
    if (d <= 0.5f) {
        path.AddRectangle(RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void fillRoundedRect(Graphics& g, REAL x, REAL y, REAL w, REAL h, REAL r, GColor fill, GColor border, REAL borderW = 1.5f) {
    GraphicsPath path;
    addRoundedRectPath(path, x, y, w, h, r);
    SolidBrush brush(fill);
    g.FillPath(&brush, &path);
    if (borderW > 0.0f && border.GetA() > 0) {
        Pen pen(border, borderW);
        g.DrawPath(&pen, &path);
    }
}

void fillGradientBar(Graphics& g, REAL x, REAL y, REAL w, REAL h, REAL r, GColor leftCol, GColor rightCol) {
    if (w < 2.0f || h < 2.0f) return;
    GraphicsPath path;
    addRoundedRectPath(path, x, y, w, h, r);
    LinearGradientBrush grad(PointF(x, y), PointF(x + w, y), leftCol, rightCol);
    g.FillPath(&grad, &path);
}

void drawTextBox(Graphics& g,
                 const std::wstring& text,
                 REAL x, REAL y, REAL w, REAL h,
                 REAL fontPx,
                 GColor color,
                 StringAlignment align = StringAlignmentNear,
                 bool bold = true) {
    Font font(L"Microsoft YaHei UI", fontPx, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    SolidBrush brush(color);
    StringFormat fmt;
    fmt.SetAlignment(align);
    fmt.SetLineAlignment(StringAlignmentCenter);
    fmt.SetTrimming(StringTrimmingNone);
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    RectF rect(x, y, w, h);
    g.DrawString(text.c_str(), -1, &font, rect, &fmt, &brush);
}

void drawPadlockIcon(Graphics& g, REAL cx, REAL cy, REAL size, GColor strokeCol, GColor fillCol) {
    const REAL bodyW = size * 0.72f;
    const REAL bodyH = size * 0.50f;
    const REAL bodyX = cx - bodyW * 0.5f;
    const REAL bodyY = cy - bodyH * 0.10f;
    const REAL archW = size * 0.44f;
    const REAL archH = size * 0.44f;
    Pen archPen(strokeCol, std::max(1.8f, size * 0.13f));
    g.DrawArc(&archPen, cx - archW * 0.5f, bodyY - archH * 0.55f, archW, archH, 180.0f, 180.0f);
    fillRoundedRect(g, bodyX, bodyY, bodyW, bodyH, size * 0.10f, fillCol, strokeCol, std::max(1.2f, size * 0.08f));
}

struct MenuLayoutMetrics {
    REAL panelX = 0, panelY = 0, panelW = 0, panelH = 0;
    REAL itemX = 0, itemW = 0, itemH = 0, itemGap = 0, itemsStartY = 0;
    REAL pad = 0;
};

MenuLayoutMetrics computeMenuLayout(int width, int height, float s, size_t itemCount) {
    MenuLayoutMetrics m{};
    m.pad = 28.0f * s;
    m.itemH = 52.0f * s;
    m.itemGap = 12.0f * s;
    const REAL headerH = 110.0f * s;
    const REAL footerH = 44.0f * s;
    const REAL itemsTotalH = itemCount > 0
        ? (REAL(itemCount) * m.itemH + REAL(itemCount - 1) * m.itemGap)
        : 0.0f;

    m.panelW = std::min(REAL(width) * 0.84f, 640.0f * s);
    m.panelH = std::min(REAL(height) * 0.86f, headerH + itemsTotalH + footerH + m.pad * 2.0f);
    m.panelX = (REAL(width) - m.panelW) * 0.5f;
    m.panelY = (REAL(height) - m.panelH) * 0.5f;
    m.itemX = m.panelX + m.pad;
    m.itemW = m.panelW - m.pad * 2.0f;
    m.itemsStartY = m.panelY + m.pad + headerH;
    return m;
}

} // namespace


struct HudImageCache {
    static constexpr size_t max_encoded = 8u*1024*1024;
    static constexpr size_t max_decoded = 32u*1024*1024;
    static constexpr size_t max_entries = 24;
    static constexpr uint32_t max_dimension = 2048;
    struct Item {
        std::vector<uint8_t> pixels; // keeps GDI+ scan0 alive for "text:<handle>" bitmaps
        std::unique_ptr<Gdiplus::Bitmap> bitmap;
        size_t bytes{};
        uint64_t used{};
        uint32_t version{};
    };
    UiImageAssets assets;
    const std::map<uint32_t, waterengine::script::TextTextureSlot>* text_textures = nullptr;
    std::map<std::string, Item, std::less<>> entries;
    std::set<std::string,std::less<>> unavailable;
    size_t bytes{}, failures{};
    uint64_t stamp{};

    static bool dimensions(std::span<const uint8_t> raw, bool png) {
        const auto ok=[](uint32_t w,uint32_t h){return w && h && w<=max_dimension && h<=max_dimension;};
        const auto be16=[&](size_t i){return uint32_t(raw[i])*256+raw[i+1];};
        const auto be32=[&](size_t i){return be16(i)*65536+be16(i+2);};
        if (png) {
            static constexpr uint8_t sig[]{137,80,78,71,13,10,26,10};
            return raw.size()>=33 && std::equal(std::begin(sig),std::end(sig),raw.begin()) &&
                be32(8)==13 && be32(12)==0x49484452u && ok(be32(16),be32(20));
        }
        if (raw.size()<4 || raw[0]!=0xff || raw[1]!=0xd8) return false;
        for (size_t i=2;i+3<raw.size();) {
            if (raw[i++]!=0xff) return false;
            while (i<raw.size() && raw[i]==0xff) ++i;
            if (i>=raw.size()) return false;
            const unsigned marker=raw[i++];
            if (marker==0xd9 || marker==0xda || i+1>=raw.size()) return false;
            if (marker==0x01 || (marker>=0xd0 && marker<=0xd7)) continue;
            const auto length=be16(i);
            if (length<2 || length>raw.size()-i) return false;
            const bool sof=(marker>=0xc0 && marker<=0xcf && marker!=0xc4 && marker!=0xc8 && marker!=0xcc);
            if (sof) return length>=8 && ok(be16(i+5),be16(i+3));
            i+=length;
        }
        return false;
    }

    static std::unique_ptr<Gdiplus::Bitmap> decode(const std::filesystem::path& file) {
        if (!file.is_absolute()) return {};
        auto suffix=file.extension().wstring();
        std::transform(suffix.begin(),suffix.end(),suffix.begin(),[](wchar_t c){return wchar_t(std::towlower(c));});
        const bool png=suffix==L".png";
        if (!png && suffix!=L".jpg" && suffix!=L".jpeg") return {};
        std::error_code ec;
        if (!std::filesystem::is_regular_file(file,ec) || ec) return {};
        const auto size=std::filesystem::file_size(file,ec);
        if (ec || size==0 || size>max_encoded) return {};
        std::ifstream in(file,std::ios::binary);
        std::vector<uint8_t> raw(static_cast<size_t>(size));
        if (!in.read(reinterpret_cast<char*>(raw.data()),static_cast<std::streamsize>(raw.size())) ||
            in.peek()!=std::ifstream::traits_type::eof() || !dimensions(raw,png)) return {};
        const auto release=[](IStream* stream){if(stream)stream->Release();};
        const std::unique_ptr<IStream,decltype(release)> stream(
            SHCreateMemStream(raw.data(),static_cast<UINT>(raw.size())),release);
        if(!stream) return {};
        std::unique_ptr<Gdiplus::Bitmap> source(Gdiplus::Bitmap::FromStream(stream.get(),FALSE));
        if (!source || source->GetLastStatus()!=Gdiplus::Ok) return {};
        const auto w=source->GetWidth(),h=source->GetHeight();
        if (!w || !h || w>max_dimension || h>max_dimension) return {};
        // Detach pixel data from the IStream before it dies: reopening or
        // replacing the original asset is safe after decode.
        auto out=std::make_unique<Gdiplus::Bitmap>(INT(w),INT(h),PixelFormat32bppPARGB);
        Gdiplus::Graphics copier(out.get());
        copier.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        if (copier.DrawImage(source.get(),0,0,INT(w),INT(h))!=Gdiplus::Ok) return {};
        return out;
    }

    Item makeTextItem(const waterengine::script::TextTextureSlot& slot) const {
        Item item;
        const int w = slot.width, h = slot.height;
        if (w <= 0 || h <= 0 || w > int(max_dimension) || h > int(max_dimension) ||
            slot.rgba.size() < size_t(w) * size_t(h) * 4u) return item;
        item.version = slot.version;
        item.pixels.resize(size_t(w) * size_t(h) * 4u);
        // LuaHost rows are RGBA (row 0 = top); GDI+ 32bpp ARGB memory is BGRA.
        for (size_t i = 0; i < size_t(w) * size_t(h); ++i) {
            item.pixels[i * 4 + 0] = slot.rgba[i * 4 + 2];
            item.pixels[i * 4 + 1] = slot.rgba[i * 4 + 1];
            item.pixels[i * 4 + 2] = slot.rgba[i * 4 + 0];
            item.pixels[i * 4 + 3] = slot.rgba[i * 4 + 3];
        }
        item.bytes = item.pixels.size();
        item.bitmap = std::make_unique<Gdiplus::Bitmap>(
            w, h, w * 4, PixelFormat32bppARGB, item.pixels.data());
        if (!item.bitmap || item.bitmap->GetLastStatus() != Gdiplus::Ok) {
            item.bitmap.reset();
            item.pixels.clear();
            item.bytes = 0;
        }
        return item;
    }

    Gdiplus::Bitmap* find(const std::string& id) {
        if (const auto textHandle = waterengine::script::ui_text_texture_handle(id)) {
            if (!text_textures) return nullptr;
            const auto slot = text_textures->find(*textHandle);
            if (slot == text_textures->end()) return nullptr;
            auto p = entries.find(id);
            if (p != entries.end() && p->second.bitmap && p->second.version == slot->second.version) {
                p->second.used = ++stamp;
                return p->second.bitmap.get();
            }
            auto item = makeTextItem(slot->second);
            if (p != entries.end()) { bytes -= p->second.bytes; entries.erase(p); }
            if (!item.bitmap) return nullptr;
            while (!entries.empty() && (entries.size() >= max_entries || bytes + item.bytes > max_decoded)) {
                const auto stale = std::min_element(entries.begin(), entries.end(),
                    [](const auto& a, const auto& b) { return a.second.used < b.second.used; });
                bytes -= stale->second.bytes;
                entries.erase(stale);
            }
            auto* result = item.bitmap.get();
            bytes += item.bytes;
            entries.emplace(id, std::move(item));
            return result;
        }
        if (const auto p=entries.find(id); p!=entries.end()) {
            p->second.used=++stamp;
            return p->second.bitmap.get();
        }
        const auto file=assets.find(id);
        if(file==assets.end() || unavailable.contains(id)) return nullptr;
        auto bitmap=decode(file->second);
        const auto usage=bitmap?size_t(bitmap->GetWidth())*bitmap->GetHeight()*4:0;
        if(!bitmap) {
            unavailable.insert(id);
            ++failures;
            std::cerr << "WATERENGINE_UI_IMAGE_UNAVAILABLE id=" << id << '\n';
            return nullptr;
        }
        while (!entries.empty() && (entries.size()>=max_entries || bytes+usage>max_decoded)) {
            const auto stale=std::min_element(entries.begin(),entries.end(),
                [](const auto& a,const auto& b){return a.second.used<b.second.used;});
            bytes-=stale->second.bytes;
            entries.erase(stale);
        }
        auto* result=bitmap.get();
        bytes+=usage;
        entries.emplace(id,Item{{},std::move(bitmap),usage,++stamp,0});
        return result;
    }
};


struct HudNarrationFonts {
    struct Font {
        std::vector<char> data;
        Gdiplus::PrivateFontCollection collection;
        Gdiplus::FontFamily family;
    };
    std::map<std::string,std::unique_ptr<Font>,std::less<>> fonts;
    const Gdiplus::FontFamily* find(std::string_view id)const{
        const auto it=fonts.find(id);
        return it==fonts.end()?nullptr:&it->second->family;
    }
};
HudOverlay::HudOverlay() = default;
HudOverlay::~HudOverlay() = default;
void HudOverlay::setNarrationFonts(const UiImageAssets& assets){
    narration_fonts_=std::make_unique<HudNarrationFonts>();
    for(const auto& [id,p]:assets){
        auto f=std::make_unique<HudNarrationFonts::Font>();
        std::ifstream source(p,std::ios::binary|std::ios::ate);
        const auto bytes=source.tellg();
        bool ok=false;
        if(source && bytes>=12 && bytes<=std::streamoff(16u*1024u*1024u)){
            f->data.resize(std::size_t(bytes));
            source.seekg(0);
            if(source.read(f->data.data(),std::streamsize(bytes)) &&
                  f->collection.AddMemoryFont(f->data.data(),static_cast<INT>(std::streamoff(bytes)))==Gdiplus::Ok){
                INT found=0;
                ok=f->collection.GetFamilyCount()==1 &&
                   f->collection.GetFamilies(1,&f->family,&found)==Gdiplus::Ok && found==1;
            }
        }
        if(ok)narration_fonts_->fonts.emplace(id,std::move(f));
        std::cout<<"RUNNER_UI_FONT id="<<id<<" private="<<ok
                 <<" fallback="<<(ok?"none":"system")<<'\n';
    }
    hasUploaded_=false;
}

void HudOverlay::setImageAssets(UiImageAssets assets) {
    if (images_ && images_->assets==assets) return;
    images_=std::make_unique<HudImageCache>();
    images_->assets=std::move(assets);
    images_->text_textures=nullptr;
    hasUploaded_=false;
}
void HudOverlay::invalidateImages() {
    if (images_) { images_->entries.clear(); images_->unavailable.clear(); images_->bytes=0; images_->failures=0; }
    hasUploaded_=false;
}
UiImageDiagnostics HudOverlay::imageDiagnostics() const {
    return images_ ? UiImageDiagnostics{images_->bytes,images_->entries.size(),images_->failures}
                   : UiImageDiagnostics{};
}
int HudOverlay::hitTestMenuItem(int width, int height, float mouseX, float mouseY, const UiMenuPanel& menu) {
    if (!menu.visible || menu.items.empty() || width <= 0 || height <= 0) return -1;
    const float s = computeScale(width, height);
    const auto m = computeMenuLayout(width, height, s, menu.items.size());
    if (mouseX < m.itemX || mouseX > m.itemX + m.itemW) return -1;
    for (size_t i = 0; i < menu.items.size(); ++i) {
        const REAL y = m.itemsStartY + REAL(i) * (m.itemH + m.itemGap);
        if (mouseY >= y && mouseY <= y + m.itemH) {
            return int(i);
        }
    }
    return -1;
}



namespace {
using waterengine::script::UiCommand;
namespace ui=waterengine::ui;

ui::Insets insets_for(SafeAreaInsets insets) {
    return {insets.left,insets.top,insets.right,insets.bottom};
}
ui::Fit fit_for(UiCommand::Fit value) {
    switch(value) {
    case UiCommand::Fit::stretch:return ui::Fit::stretch;
    case UiCommand::Fit::cover:return ui::Fit::cover;
    default:return ui::Fit::contain;
    }
}

void drawAuthoredText(Graphics& g,const UiCommand& c,ui::Rect b,float scale,GColor color,
        std::string_view locale,const FontFamily* supplied,std::size_t& narration_budget) {
    // Author supplies a language, never an arbitrary file path or font family.
    const auto matches=[&](std::string_view language) {
        return locale.size()>=language.size() &&
            (locale.size()==language.size() || locale[language.size()]=='-') &&
            std::equal(language.begin(),language.end(),locale.begin(),[](char expected,char letter) {
                return expected==(letter>='A' && letter<='Z'?letter-'A'+'a':letter);
            });
    };
    const auto primary=matches("ja")?L"Yu Gothic UI":matches("zh-hant")?L"Microsoft JhengHei UI":
        locale.empty()||matches("zh")?L"Microsoft YaHei UI":L"Segoe UI";
    const auto regional_fallback=matches("ja")?L"MS Gothic":L"Microsoft YaHei UI";
    const wchar_t* family=primary;
    if (c.font_family=="sans") family=L"Segoe UI";
    else if (c.font_family=="serif") family=L"Georgia";
    else if (c.font_family=="mono") family=L"Consolas";
    const auto style=c.bold?FontStyleBold:FontStyleRegular;
    FontFamily requested(family);
    FontFamily regional(regional_fallback);
    const auto* default_family=requested.GetLastStatus()==Ok?&requested:
        (regional.GetLastStatus()==Ok?&regional:FontFamily::GenericSansSerif());
    Font chosen(supplied?supplied:default_family,c.size*scale,
                supplied && !supplied->IsStyleAvailable(style)?FontStyleRegular:style,UnitPixel);
    Font fallback(FontFamily::GenericSansSerif(),c.size*scale,FontStyleRegular,UnitPixel);
    StringFormat fmt;
    fmt.SetAlignment(c.align==UiCommand::Align::center?StringAlignmentCenter:
                     c.align==UiCommand::Align::right?StringAlignmentFar:StringAlignmentNear);
    fmt.SetLineAlignment(StringAlignmentCenter);
    switch (c.overflow) {
    case UiCommand::Overflow::ellipsis:
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        break;
    case UiCommand::Overflow::wrap:
        fmt.SetFormatFlags(StringFormatFlagsLineLimit);
        fmt.SetTrimming(StringTrimmingEllipsisWord);
        break;
    default:
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetTrimming(StringTrimmingNone);
        break;
    }
    const auto saved=g.Save();
    const RectF box(b.x,b.y,b.w,b.h);
    g.SetClip(box,CombineModeIntersect);
    const auto text=utf8ToWide(c.text);
    SolidBrush brush(color);
    const auto* active_font=chosen.GetLastStatus()==Ok?&chosen:&fallback;
    if(!c.vertical_text && (!c.highlight_count || !c.highlight_color)){
        g.DrawString(text.c_str(),-1,active_font,box,&fmt,&brush);
        g.Restore(saved);return;
    }
    using namespace waterengine::ui::narration;
    const auto sequence=cells(text,std::min<std::size_t>(narration_budget,256u));
    narration_budget-=sequence.size();
    const auto tint=c.highlight_color.value_or(c.color);
    const auto rgba=[](uint32_t a){return GColor(BYTE(a&255u),BYTE(a>>24),BYTE(a>>16),BYTE(a>>8));};
    SolidBrush highlight(rgba(tint));
    if(c.vertical_text){
        const auto em=std::max(1.f,c.size*scale);
        const float step=em*1.23f;
        const auto rows=int(std::floor(b.h/step)),cols=int(std::floor(b.w/step));
        auto layout=columns(sequence,rows,cols,int(c.highlight_count));
        StringFormat cell;
        cell.SetAlignment(StringAlignmentCenter);cell.SetLineAlignment(StringAlignmentCenter);
        cell.SetFormatFlags(StringFormatFlagsNoWrap);
        for(const auto& v:layout){
            const RectF glyph_box(b.x+b.w-step*(v.column+1),b.y+step*v.row,step,step);
            g.DrawString(text.data()+v.text.begin,v.text.length,active_font,glyph_box,&cell,
                         v.highlighted && c.highlight_color?&highlight:&brush);
        }
    }else{
        g.DrawString(text.c_str(),-1,active_font,box,&fmt,&brush);
        if(const INT n=first_code_units(sequence,int(c.highlight_count));n>0){
            CharacterRange range(0,n);
            if(fmt.SetMeasurableCharacterRanges(1,&range)==Ok){
                Region cover;
                if(g.MeasureCharacterRanges(text.c_str(),INT(text.size()),active_font,box,&fmt,1,&cover)==Ok){
                    g.SetClip(&cover,CombineModeIntersect);
                    g.DrawString(text.c_str(),-1,active_font,box,&fmt,&highlight);
                }
            }
        }
    }
    g.Restore(saved);
}
} // namespace

std::array<float,2> HudOverlay::screenToAuthoredUi(int width,int height,float x,float y,
        waterengine::script::UiFrame::ScaleMode mode) {
    const auto p=ui::to_reference(ui::authored_viewport(width,height,mode),x,y);
    return {p.x,p.y};
}

bool HudOverlay::syncAuthoredUi(ui::InteractionState& state,const waterengine::script::UiFrame& frame) {
    if (!ui::sync_layout(state,frame.layout_id)) return false;
    state.hovered=state.pressed=state.focused=0;
    return true;
}
std::vector<ui::Target> HudOverlay::authoredTargets(int width,int height,
        const waterengine::script::UiFrame& frame,SafeAreaInsets insets,const ui::InteractionState& state) {
    return ui::authored_targets(ui::authored_layout(ui::authored_viewport(width,height,frame.scale_mode,insets_for(insets)),frame,state),frame);
}
uint32_t HudOverlay::hitTestAuthoredUi(int width,int height,float x,float y,
        const waterengine::script::UiFrame& frame,SafeAreaInsets insets,const ui::InteractionState& state) {
    return ui::authored_hit(ui::authored_layout(ui::authored_viewport(width,height,frame.scale_mode,insets_for(insets)),frame,state),frame,x,y);
}
bool HudOverlay::scrollAuthoredUi(int width,int height,float x,float y,float dx,float dy,
        const waterengine::script::UiFrame& frame,SafeAreaInsets insets,ui::InteractionState& state) {
    syncAuthoredUi(state,frame);
    return ui::authored_layout(ui::authored_viewport(width,height,frame.scale_mode,insets_for(insets)),frame,state).scroll_at(x,y,{dx,dy},state);
}
bool HudOverlay::revealAuthoredTarget(int width,int height,uint32_t id,
        const waterengine::script::UiFrame& frame,SafeAreaInsets insets,ui::InteractionState& state) {
    syncAuthoredUi(state,frame);
    const auto before=state.scroll;
    ui::authored_reveal(ui::authored_layout(ui::authored_viewport(width,height,frame.scale_mode,insets_for(insets)),frame,state),frame,id,state);
    return before!=state.scroll;
}
SafeAreaInsets HudOverlay::computeSafeArea(int width, int height) {
    const int marginX = std::max(16, int(std::lround(width * 0.032)));
    const int marginY = std::max(16, int(std::lround(height * 0.038)));
    return SafeAreaInsets{marginX, marginY, marginX, marginY};
}

float HudOverlay::computeScale(int width, int height) {
    const float sx = float(width) / 1920.0f;
    const float sy = float(height) / 1080.0f;
    return std::clamp(std::min(sx, sy), 0.55f, 1.50f);
}

bool HudOverlay::init(Engine& engine, const std::string& matPath) {
    GdiplusStartupInput gdipInput;
    ULONG_PTR token = 0;
    if (GdiplusStartup(&token, &gdipInput, nullptr) != Ok) {
        std::cerr << "C03b: GdiplusStartup failed\n";
        return false;
    }
    gdipToken_ = static_cast<uintptr_t>(token);

    size_t size = 0;
    auto* data = static_cast<char*>(SDL_LoadFile(matPath.c_str(), &size));
    if (!data || size == 0) {
        std::cerr << "C03b: cannot load HUD material " << matPath << '\n';
        if (data) SDL_free(data);
        return false;
    }
    material_ = Material::Builder().package(data, size).build(engine);
    SDL_free(data);
    if (!material_) return false;

    matInstance_ = material_->createInstance();

    // Fullscreen quad in NDC [-1, 1]; top edge (y=+1) maps to uv.y=0 (top row of GDI+ bitmap).
    auto* verts = new QuadVertex[4]{
        {{-1.0f, -1.0f, 0.0f}, {0.0f, 1.0f}},
        {{ 1.0f, -1.0f, 0.0f}, {1.0f, 1.0f}},
        {{ 1.0f,  1.0f, 0.0f}, {1.0f, 0.0f}},
        {{-1.0f,  1.0f, 0.0f}, {0.0f, 0.0f}},
    };
    auto* idx = new uint16_t[6]{0, 1, 2, 0, 2, 3};

    vb_ = VertexBuffer::Builder()
        .vertexCount(4).bufferCount(1)
        .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3,
                   offsetof(QuadVertex, pos), sizeof(QuadVertex))
        .attribute(VertexAttribute::UV0, 0, VertexBuffer::AttributeType::FLOAT2,
                   offsetof(QuadVertex, uv), sizeof(QuadVertex))
        .build(engine);
    ib_ = IndexBuffer::Builder().indexCount(6).bufferType(IndexBuffer::IndexType::USHORT).build(engine);
    vb_->setBufferAt(engine, 0, {verts, sizeof(QuadVertex) * 4,
        [](void* p, size_t, void*) { delete[] static_cast<QuadVertex*>(p); }});
    ib_->setBuffer(engine, {idx, sizeof(uint16_t) * 6,
        [](void* p, size_t, void*) { delete[] static_cast<uint16_t*>(p); }});

    scene_ = engine.createScene();
    camEntity_ = utils::EntityManager::get().create();
    camera_ = engine.createCamera(camEntity_);
    camera_->setProjection(Camera::Projection::ORTHO, -1.0, 1.0, -1.0, 1.0, -1.0, 1.0);

    view_ = engine.createView();
    view_->setScene(scene_);
    view_->setCamera(camera_);
    view_->setPostProcessingEnabled(false);
    view_->setShadowingEnabled(false);
    view_->setFrustumCullingEnabled(false);

    quadEntity_ = utils::EntityManager::get().create();
    RenderableManager::Builder(1)
        .boundingBox({{0, 0, 0}, {1, 1, 1}})
        .material(0, matInstance_)
        .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, vb_, ib_)
        .culling(false)
        .castShadows(false)
        .receiveShadows(false)
        .build(engine, quadEntity_);
    scene_->addEntity(quadEntity_);
    return true;
}

void HudOverlay::shutdown(Engine& engine) {
    narration_fonts_.reset();
    if (quadEntity_) {
        if (scene_) scene_->remove(quadEntity_);
        engine.destroy(quadEntity_);
        utils::EntityManager::get().destroy(quadEntity_);
        quadEntity_ = utils::Entity();
    }
    if (vb_) { engine.destroy(vb_); vb_ = nullptr; }
    if (ib_) { engine.destroy(ib_); ib_ = nullptr; }
    if (texture_) { engine.destroy(texture_); texture_ = nullptr; }
    if (matInstance_) { engine.destroy(matInstance_); matInstance_ = nullptr; }
    if (material_) { engine.destroy(material_); material_ = nullptr; }
    if (view_) { engine.destroy(view_); view_ = nullptr; }
    if (scene_) { engine.destroy(scene_); scene_ = nullptr; }
    if (camEntity_) {
        engine.destroyCameraComponent(camEntity_);
        utils::EntityManager::get().destroy(camEntity_);
        camEntity_ = utils::Entity();
        camera_ = nullptr;
    }
    width_ = 0;
    height_ = 0;
    raster_width_ = raster_height_ = 0;
    hasUploaded_ = false;
    images_.reset();
    if (gdipToken_ != 0) {
        GdiplusShutdown(static_cast<ULONG_PTR>(gdipToken_));
        gdipToken_ = 0;
    }
}

void HudOverlay::rebuildTexture(Engine& engine, int width, int height) {
    if (texture_) {
        engine.destroy(texture_);
        texture_ = nullptr;
    }
    width_ = width;
    height_ = height;
    const float downscale = std::min({1.0f,2560.0f/width,1440.0f/height});
    raster_width_ = std::clamp(int(std::lround(width*downscale)),1,2560);
    raster_height_ = std::clamp(int(std::lround(height*downscale)),1,1440);
    texture_ = Texture::Builder()
        .width(uint32_t(raster_width_))
        .height(uint32_t(raster_height_))
        .levels(1)
        .format(Texture::InternalFormat::RGBA8)
        .build(engine);
    TextureSampler sampler(TextureSampler::MinFilter::LINEAR, TextureSampler::MagFilter::LINEAR);
    matInstance_->setParameter("hudMap", texture_, sampler);
    view_->setViewport({0, 0, uint32_t(width), uint32_t(height)});
}

void HudOverlay::update(Engine& engine, int width, int height, const HudOverlayState& state,
                        const std::map<uint32_t, waterengine::script::TextTextureSlot>* text_textures) {
    if (!view_ || width <= 0 || height <= 0) return;

    const bool resized = (width != width_ || height != height_);
    if (resized) {
        rebuildTexture(engine, width, height);
    }
    if (!resized && hasUploaded_ && state == lastState_) {
        return;
    }

    lastState_ = state;
    if (text_textures && !text_textures->empty() && !images_) {
        // Projects without static ui_images still need the decoded-image cache
        // for dynamic "text:<handle>" references.
        images_ = std::make_unique<HudImageCache>();
    }
    if (images_) images_->text_textures = text_textures;
    paintAndUpload(engine);
    if (images_) images_->text_textures = nullptr;
    hasUploaded_ = true;
}

void HudOverlay::paintAndUpload(Engine& engine) {
    if (!texture_ || width_ <= 0 || height_ <= 0) return;

    const size_t byteCount = authoredSurfaceBytes();
    auto* pixels = new uint8_t[byteCount];
    std::memset(pixels, 0, byteCount);

    Bitmap bmp(raster_width_, raster_height_, raster_width_ * 4, PixelFormat32bppPARGB, pixels);
    Graphics g(&bmp);
    // Keep layout and mouse in physical pixels even when a huge window needs a bounded CPU surface.
    g.ScaleTransform(REAL(raster_width_) / width_, REAL(raster_height_) / height_);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    if(lastState_.cinema_black){
        SolidBrush black(GColor(lastState_.cinema_black,0,0,0));
        g.FillRectangle(&black,0.f,0.f,REAL(width_),REAL(height_));
    }

    const SafeAreaInsets safe = computeSafeArea(width_, height_);
    const float s = computeScale(width_, height_);

    // Demo palette (deep blue glass, warm gold <=3 accents, teal secondary).
    const GColor panelBg(216, 19, 25, 40);          // RGB ~ 0.075, 0.098, 0.157
    const GColor panelBgSoft(196, 22, 30, 48);
    const GColor borderTeal(155, 107, 217, 235);    // AccentTeal
    const GColor accentGold(255, 245, 194, 89);     // AccentGold (0.96, 0.76, 0.35)
    const GColor textPrimary(255, 240, 246, 255);
    const GColor textMuted(235, 178, 200, 226);
    const GColor barTrack(220, 12, 18, 30);

    const GColor hpNormalL(255, 44, 196, 178);
    const GColor hpNormalR(255, 118, 238, 232);
    const GColor hpLowL(255, 226, 70, 74);
    const GColor hpLowR(255, 255, 152, 72);
    const GColor manaL(255, 58, 122, 226);
    const GColor manaR(255, 114, 220, 246);

    const REAL pad = 16.0f * s;
    const REAL radius = 12.0f * s;
    const bool authored = !lastState_.authored_ui.commands.empty();
    const bool hideLegacy = authored && lastState_.authored_ui.hide_legacy;
    const bool drawHud = !hideLegacy && !(lastState_.menu.visible && lastState_.menu.hide_hud_behind);

    if (drawHud) {
    // -------------------------------------------------------------------------
    // 1) Top-Left Status Card (inside SafeArea): Name, HP gradient bar, Mana gradient bar
    // -------------------------------------------------------------------------
    const REAL cardX = REAL(safe.left);
    const REAL cardY = REAL(safe.top);
    const REAL cardW = 468.0f * s;
    const REAL cardH = 164.0f * s;
    fillRoundedRect(g, cardX, cardY, cardW, cardH, radius, panelBg, borderTeal, std::max(1.2f, 1.5f * s));

    // Gold accent #1: slim vertical emblem beside character name.
    fillRoundedRect(g, cardX + pad, cardY + 18.0f * s, 5.0f * s, 30.0f * s, 2.5f * s, accentGold, GColor(0, 0, 0, 0), 0.0f);

    const REAL titleFont = std::max(16.0f, 26.0f * s);
    const REAL titleH = titleFont * 1.48f; // >= 1.4x font size for crisp Chinese rendering
    drawTextBox(g, utf8ToWide(lastState_.title),
                cardX + pad + 14.0f * s, cardY + 13.0f * s, cardW - pad * 2.0f - 14.0f * s, titleH,
                titleFont, textPrimary, StringAlignmentNear, true);

    // HP row + gradient bar
    const REAL statFont = std::max(15.0f, 22.0f * s);
    const REAL statH = statFont * 1.45f;
    const REAL hpLabelY = cardY + 54.0f * s;
    drawTextBox(g, utf8ToWide(lastState_.hp_text),
                cardX + pad, hpLabelY, cardW - pad * 2.0f, statH,
                statFont, lastState_.alert_active ? GColor(255, 255, 178, 116) : textPrimary,
                StringAlignmentNear, true);

    const REAL barX = cardX + pad;
    const REAL barW = cardW - pad * 2.0f;
    const REAL hpBarY = hpLabelY + statH + 4.0f * s;
    const REAL hpBarH = 16.0f * s;
    fillRoundedRect(g, barX, hpBarY, barW, hpBarH, 6.0f * s, barTrack, GColor(110, 107, 217, 235), 1.0f);
    const REAL hpFillW = barW * std::clamp(lastState_.hp_ratio, 0.0f, 1.0f);
    fillGradientBar(g, barX, hpBarY, hpFillW, hpBarH, 6.0f * s,
                    lastState_.alert_active ? hpLowL : hpNormalL,
                    lastState_.alert_active ? hpLowR : hpNormalR);

    // Mana row + gradient bar
    const REAL manaLabelY = hpBarY + hpBarH + 8.0f * s;
    const REAL manaFont = std::max(14.0f, 20.0f * s);
    const REAL manaH = manaFont * 1.45f;
    drawTextBox(g, utf8ToWide(lastState_.mana_text),
                cardX + pad, manaLabelY, barW, manaH,
                manaFont, textMuted, StringAlignmentNear, true);

    const REAL manaBarY = manaLabelY + manaH + 3.0f * s;
    const REAL manaBarH = 12.0f * s;
    fillRoundedRect(g, barX, manaBarY, barW, manaBarH, 5.0f * s, barTrack, GColor(90, 107, 217, 235), 1.0f);
    const REAL manaFillW = barW * std::clamp(lastState_.mana_ratio, 0.0f, 1.0f);
    fillGradientBar(g, barX, manaBarY, manaFillW, manaBarH, 5.0f * s, manaL, manaR);

    // -------------------------------------------------------------------------
    // 2) Top-Right Camera & Lock-On Capsule (inside SafeArea)
    // -------------------------------------------------------------------------
    const bool isLocked = lastState_.lock_badge.find("\xE9\x94\x81\xE5\xAE\x9A") != std::string::npos; // "锁定"
    const REAL lockW = 368.0f * s;
    const REAL lockH = 56.0f * s;
    const REAL lockX = REAL(width_ - safe.right) - lockW;
    const REAL lockY = REAL(safe.top);
    // Gold accent #2: lock-on border & indicator when locked.
    const GColor lockBorder = isLocked ? accentGold : borderTeal;
    fillRoundedRect(g, lockX, lockY, lockW, lockH, 10.0f * s, panelBg, lockBorder, std::max(1.4f, 1.8f * s));

    const REAL dotR = 6.5f * s;
    SolidBrush dotBrush(isLocked ? accentGold : GColor(255, 107, 217, 235));
    g.FillEllipse(&dotBrush, lockX + 18.0f * s, lockY + (lockH - dotR * 2.0f) * 0.5f, dotR * 2.0f, dotR * 2.0f);

    const REAL lockFont = std::max(15.0f, 22.0f * s);
    drawTextBox(g, utf8ToWide(lastState_.lock_badge),
                lockX + 40.0f * s, lockY + 4.0f * s, lockW - 54.0f * s, lockH - 8.0f * s,
                lockFont, isLocked ? accentGold : textPrimary, StringAlignmentNear, true);

    // -------------------------------------------------------------------------
    // 3) Bottom-Left Skill Bar (inside SafeArea): Active skills + Explicit Disabled State
    // -------------------------------------------------------------------------
    const REAL bottomBarH = 54.0f * s;
    const REAL skillRowY = REAL(height_ - safe.bottom) - bottomBarH - 14.0f * s - 62.0f * s;
    const REAL skillH = 56.0f * s;
    const REAL skillGap = 12.0f * s;
    const REAL skillFont = std::max(14.0f, 21.0f * s);

    // Active skill A
    const REAL sk1W = 210.0f * s;
    fillRoundedRect(g, cardX, skillRowY, sk1W, skillH, 10.0f * s, panelBgSoft, borderTeal, 1.4f);
    drawTextBox(g, L"[J]  Primary", cardX + 14.0f * s, skillRowY + 4.0f * s, sk1W - 28.0f * s, skillH - 8.0f * s,
                skillFont, textPrimary, StringAlignmentCenter, true);

    // Active skill B
    const REAL sk2X = cardX + sk1W + skillGap;
    const REAL sk2W = 210.0f * s;
    fillRoundedRect(g, sk2X, skillRowY, sk2W, skillH, 10.0f * s, panelBgSoft, borderTeal, 1.4f);
    drawTextBox(g, L"[K]  Secondary", sk2X + 14.0f * s, skillRowY + 4.0f * s, sk2W - 28.0f * s, skillH - 8.0f * s,
                skillFont, textPrimary, StringAlignmentCenter, true);

    // Explicit Disabled Skill Card (high-contrast lock icon + legible text, never dim-only)
    const REAL disX = sk2X + sk2W + skillGap;
    const REAL disW = 420.0f * s;
    const GColor disBg(222, 34, 40, 56);
    const GColor disBorder(210, 170, 186, 210);
    const GColor disText(255, 224, 232, 245); // High contrast, clearly legible
    if (!lastState_.disabled_text.empty()) {
        fillRoundedRect(g, disX, skillRowY, disW, skillH, 10.0f * s, disBg, disBorder, 1.5f);
        const REAL textStart = (lastState_.disabled_badge_visible ? 48.0f : 14.0f) * s;
        if (lastState_.disabled_badge_visible) {
            drawPadlockIcon(g, disX + 26.0f * s, skillRowY + skillH * 0.5f, 22.0f * s,
                            GColor(255, 245, 194, 89), GColor(255, 62, 72, 94));
        }
        drawTextBox(g, utf8ToWide(lastState_.disabled_text),
                    disX + textStart, skillRowY + 4.0f * s, disW - textStart - 12.0f * s, skillH - 8.0f * s,
                    skillFont, disText, StringAlignmentNear, true);
    }

    // -------------------------------------------------------------------------
    // 4) Bottom Center Hint / Low-HP Alert Bar (inside SafeArea)
    // -------------------------------------------------------------------------
    const REAL alertW = std::min(REAL(width_ - safe.left - safe.right), 980.0f * s);
    const REAL alertX = (REAL(width_) - alertW) * 0.5f;
    const REAL alertY = REAL(height_ - safe.bottom) - bottomBarH;
    // Gold accent #3 (only when alert active): warm amber/gold warning highlight.
    const GColor alertBg = lastState_.alert_active ? GColor(228, 72, 24, 32) : panelBg;
    const GColor alertBorder = lastState_.alert_active ? accentGold : GColor(125, 107, 217, 235);
    const GColor alertTextCol = lastState_.alert_active ? GColor(255, 255, 224, 152) : textMuted;
    fillRoundedRect(g, alertX, alertY, alertW, bottomBarH, 10.0f * s, alertBg, alertBorder,
                    lastState_.alert_active ? 2.0f : 1.2f);

    const REAL alertFont = std::max(14.0f, 21.0f * s);
    drawTextBox(g, utf8ToWide(lastState_.alert_text),
                alertX + 18.0f * s, alertY + 4.0f * s, alertW - 36.0f * s, bottomBarH - 8.0f * s,
                alertFont, alertTextCol, StringAlignmentCenter, lastState_.alert_active);
    } // end if (drawHud)

    // -------------------------------------------------------------------------
    // 5) Optional Interactive Menu Panel Overlay (Main Menu / Setup / Settings / Pause / Result)
    // -------------------------------------------------------------------------
    if (!hideLegacy && lastState_.menu.visible) {
        const auto& menu = lastState_.menu;
        if (menu.backdrop) {
            SolidBrush dimBrush(GColor(168, 8, 12, 22));
            g.FillRectangle(&dimBrush, 0.0f, 0.0f, REAL(width_), REAL(height_));
        }

        const auto ml = computeMenuLayout(width_, height_, s, menu.items.size());
        const GColor cardBg(236, 16, 22, 36);
        fillRoundedRect(g, ml.panelX, ml.panelY, ml.panelW, ml.panelH, 16.0f * s,
                        cardBg, borderTeal, std::max(1.6f, 2.0f * s));
        // Top gold accent rule
        fillRoundedRect(g, ml.panelX + ml.pad, ml.panelY + ml.pad, 72.0f * s, 4.0f * s, 2.0f * s,
                        accentGold, GColor(0, 0, 0, 0), 0.0f);

        const REAL headFont = std::max(20.0f, 32.0f * s);
        const REAL subFont = std::max(14.0f, 18.0f * s);
        drawTextBox(g, utf8ToWide(menu.heading),
                    ml.panelX + ml.pad, ml.panelY + ml.pad + 12.0f * s, ml.itemW, headFont * 1.45f,
                    headFont, textPrimary, StringAlignmentNear, true);
        drawTextBox(g, utf8ToWide(menu.subtitle),
                    ml.panelX + ml.pad, ml.panelY + ml.pad + 60.0f * s, ml.itemW, subFont * 1.45f,
                    subFont, textMuted, StringAlignmentNear, false);

        const REAL itemFont = std::max(15.0f, 22.0f * s);
        for (size_t i = 0; i < menu.items.size(); ++i) {
            const auto& it = menu.items[i];
            const REAL y = ml.itemsStartY + REAL(i) * (ml.itemH + ml.itemGap);
            const GColor bg = !it.enabled ? GColor(180, 24, 28, 40)
                            : it.selected ? GColor(235, 34, 52, 82)
                                          : GColor(208, 22, 31, 50);
            const GColor bd = !it.enabled ? GColor(100, 110, 125, 145)
                            : it.selected ? accentGold
                                          : GColor(135, 107, 217, 235);
            const GColor fg = !it.enabled ? GColor(180, 146, 158, 178)
                            : it.selected ? accentGold
                                          : textPrimary;
            fillRoundedRect(g, ml.itemX, y, ml.itemW, ml.itemH, 10.0f * s,
                            bg, bd, it.selected ? 2.2f : 1.3f);

            if (it.selected && it.enabled) {
                fillRoundedRect(g, ml.itemX + 10.0f * s, y + 10.0f * s, 4.5f * s, ml.itemH - 20.0f * s,
                                2.0f * s, accentGold, GColor(0, 0, 0, 0), 0.0f);
            }

            if (it.value.empty()) {
                drawTextBox(g, utf8ToWide(it.label),
                            ml.itemX + 24.0f * s, y + 4.0f * s, ml.itemW - 48.0f * s, ml.itemH - 8.0f * s,
                            itemFont, fg, StringAlignmentNear, true);
            } else {
                const REAL leftW = ml.itemW * 0.56f;
                drawTextBox(g, utf8ToWide(it.label),
                            ml.itemX + 24.0f * s, y + 4.0f * s, leftW - 24.0f * s, ml.itemH - 8.0f * s,
                            itemFont, fg, StringAlignmentNear, true);
                drawTextBox(g, utf8ToWide(it.value),
                            ml.itemX + leftW, y + 4.0f * s, ml.itemW - leftW - 24.0f * s, ml.itemH - 8.0f * s,
                            itemFont, it.selected ? textPrimary : GColor(255, 114, 220, 246),
                            StringAlignmentFar, true);
            }
        }

        if (!menu.footer_hint.empty()) {
            const REAL footFont = std::max(13.0f, 17.0f * s);
            drawTextBox(g, utf8ToWide(menu.footer_hint),
                        ml.panelX + ml.pad, ml.panelY + ml.panelH - ml.pad - 32.0f * s, ml.itemW, 30.0f * s,
                        footFont, textMuted, StringAlignmentCenter, false);
        }
    }


    if (authored) {
        const auto v=ui::authored_viewport(width_,height_,lastState_.authored_ui.scale_mode,
                                         insets_for(lastState_.authored_insets));
        const auto layout=ui::authored_layout(v,lastState_.authored_ui,lastState_.authored_input);
        const auto col=[](uint32_t n) {
            return GColor(n&255,(n>>24)&255,(n>>16)&255,(n>>8)&255);
        };
        const auto add_light=[](GColor color,int step) {
            return GColor(color.GetA(),std::clamp(int(color.GetR())+step,0,255),
                std::clamp(int(color.GetG())+step,0,255),std::clamp(int(color.GetB())+step,0,255));
        };
        std::size_t narration_budget=2048;
        for (const auto& c:lastState_.authored_ui.commands) {
            const auto [b,band]=layout.resolve(ui::authored_placement(c));
            const auto clipped=ui::intersection(b,band);
            if (!(clipped.w>0 && clipped.h>0)) continue;
            const auto saved=g.Save();
            g.SetClip(RectF(band.x,band.y,band.w,band.h));
            const auto x=b.x,y=b.y,w=b.w,h=b.h,k=v.scale;
            if (c.kind==UiCommand::Kind::image) {
                if(c.radius>0) {
                    GraphicsPath mask;
                    addRoundedRectPath(mask,x,y,w,h,c.radius*k);
                    g.SetClip(&mask,CombineModeIntersect);
                } else g.SetClip(RectF(x,y,w,h),CombineModeIntersect);
                if (auto* asset=images_?images_->find(c.asset):nullptr) {
                    const auto crop=c.crop?ui::Rect{c.crop->x,c.crop->y,c.crop->w,c.crop->h}:ui::Rect{0,0,1,1};
                    const auto fit=ui::image_geometry(b,float(asset->GetWidth()),float(asset->GetHeight()),crop,fit_for(c.fit));
                    const auto src=fit.source,dst=fit.destination;
                    if (src.w>0 && src.h>0) {
                        // Sampling adjacent atlas icons is never allowed.
                        g.SetInterpolationMode(c.crop?InterpolationModeNearestNeighbor:InterpolationModeHighQualityBilinear);
                        g.SetPixelOffsetMode(PixelOffsetModeHalf);
                        ImageAttributes attrs;
                        const auto shade=col(c.color);
                        const ColorMatrix tint={{
                            {shade.GetR()/255.0f,0,0,0,0},{0,shade.GetG()/255.0f,0,0,0},
                            {0,0,shade.GetB()/255.0f,0,0},{0,0,0,shade.GetA()/255.0f,0},{0,0,0,0,1}}};
                        attrs.SetColorMatrix(&tint);
                        attrs.SetWrapMode(WrapModeTileFlipXY);
                        g.DrawImage(asset,RectF(dst.x,dst.y,dst.w,dst.h),src.x,src.y,src.w,src.h,UnitPixel,&attrs);
                    }
                } else {
                    const auto s=std::max(1.0f,k);
                    const auto m=std::min(w,h)*0.22f;
                    fillRoundedRect(g,x,y,w,h,4*k,GColor(190,17,21,31),GColor(170,128,143,166),s);
                    Pen pen(GColor(180,137,156,181),s);
                    g.DrawLine(&pen,x+m,y+m,x+w-m,y+h-m);
                    g.DrawLine(&pen,x+w-m,y+m,x+m,y+h-m);
                }
            } else if (c.kind==UiCommand::Kind::progress) {
                const auto edge=col(c.stroke.value_or(0));
                fillRoundedRect(g,x,y,w,h,c.radius*k,col(c.color),edge,1.4f*k);
                const auto reveal=ui::progress_clip(b,c.value,c.reverse);
                if (reveal.w>=1.0f) {
                    const auto fill=col(c.to.value_or(0xffffffffu));
                    if (c.fill_to) {
                        // Sample the same gradient at a given track coordinate
                        // whether the gauge is at 25% or 100%. Its end caps stay
                        // on the track; only the visible fraction changes.
                        const auto reveal_scope=g.Save();
                        g.SetClip(RectF(reveal.x,reveal.y,reveal.w,reveal.h),CombineModeIntersect);
                        const auto stop=col(*c.fill_to);
                        fillGradientBar(g,x,y,w,h,c.radius*k,c.reverse?stop:fill,c.reverse?fill:stop);
                        g.Restore(reveal_scope);
                    } else fillRoundedRect(g,reveal.x,y,reveal.w,h,c.radius*k,fill,GColor(0,0,0,0),0);
                    if(edge.GetA()>0) fillRoundedRect(g,x,y,w,h,c.radius*k,GColor(0,0,0,0),edge,1.4f*k);
                }
            } else if (c.kind==UiCommand::Kind::rect || c.kind==UiCommand::Kind::button) {
                GColor base=col(c.color),edge=col(c.stroke.value_or(0));
                const bool button=c.kind==UiCommand::Kind::button;
                bool focused=false;
                bool custom_state=false;
                if (button) {
                    const auto& input=lastState_.authored_input;
                    focused=c.id==input.focused && !c.disabled;
                    if (c.disabled) {
                        custom_state=c.disabled_color.has_value();
                        base=custom_state?col(*c.disabled_color):
                            GColor(std::min<int>(base.GetA(),175),base.GetR(),base.GetG(),base.GetB());
                    } else if (c.id==input.pressed) {
                        custom_state=c.press_color.has_value();
                        base=custom_state?col(*c.press_color):add_light(base,-22);
                    } else if (c.id==input.hovered) {
                        custom_state=c.hover_color.has_value();
                        base=custom_state?col(*c.hover_color):add_light(base,19);
                    } else if (focused && c.focus_color) {
                        custom_state=true; base=col(*c.focus_color);
                    }
                    if(focused && edge.GetA()==0) edge=GColor(255,235,243,255);
                }
                if (c.to && !custom_state) {
                    fillGradientBar(g,x,y,w,h,c.radius*k,base,col(*c.to));
                    if (edge.GetA()>0) fillRoundedRect(g,x,y,w,h,c.radius*k,GColor(0,0,0,0),edge,(focused?2.7f:1.4f)*k);
                } else fillRoundedRect(g,x,y,w,h,c.radius*k,base,edge,(focused?2.7f:1.4f)*k);
            } else if (c.kind==UiCommand::Kind::polyline) {
                const auto stroke=col(c.color);
                const REAL width=std::max(0.5f,c.line_width*k);
                std::vector<PointF> pts;
                pts.reserve(c.points.size());
                for(const auto& p:c.points) pts.emplace_back(x+p.x*w,y+p.y*h);
                if(pts.size()>=2) {
                    if(c.closed && c.fill_color) {
                        SolidBrush fill(col(*c.fill_color));
                        g.FillPolygon(&fill,pts.data(),static_cast<INT>(pts.size()));
                    }
                    Pen pen(stroke,width);
                    pen.SetLineJoin(LineJoinRound);
                    pen.SetStartCap(LineCapRound);
                    pen.SetEndCap(LineCapRound);
                    if(c.closed) g.DrawPolygon(&pen,pts.data(),static_cast<INT>(pts.size()));
                    else g.DrawLines(&pen,pts.data(),static_cast<INT>(pts.size()));
                }
            } else if (c.kind==UiCommand::Kind::circle) {
                const auto stroke=col(c.color);
                const REAL width=std::max(0.5f,c.line_width*k);
                const bool full=c.end_deg-c.start_deg>=359.999f;
                if(c.fill_color) {
                    SolidBrush fill(col(*c.fill_color));
                    if(full) g.FillEllipse(&fill,x,y,w,h);
                    else g.FillPie(&fill,x,y,w,h,c.start_deg,c.end_deg-c.start_deg);
                }
                Pen pen(stroke,width);
                pen.SetLineJoin(LineJoinRound);
                pen.SetStartCap(LineCapRound);
                pen.SetEndCap(LineCapRound);
                if(full) g.DrawEllipse(&pen,x,y,w,h);
                else g.DrawArc(&pen,x,y,w,h,c.start_deg,c.end_deg-c.start_deg);
            } else if (c.kind==UiCommand::Kind::polygon) {
                std::vector<PointF> pts;
                pts.reserve(c.points.size());
                for(const auto& p:c.points) pts.emplace_back(x+p.x*w,y+p.y*h);
                if(pts.size()>=3) {
                    SolidBrush fill(col(c.fill_color.value_or(c.color)));
                    g.FillPolygon(&fill,pts.data(),static_cast<INT>(pts.size()));
                    if(c.stroke) {
                        Pen pen(col(*c.stroke),std::max(0.5f,c.line_width*k));
                        pen.SetLineJoin(LineJoinRound);
                        g.DrawPolygon(&pen,pts.data(),static_cast<INT>(pts.size()));
                    }
                }
            } else {
                drawAuthoredText(g,c,b,k,col(c.color),lastState_.authored_ui.locale,
                    narration_fonts_?narration_fonts_->find(c.font_asset):nullptr,narration_budget);
            }
            g.Restore(saved);
        }
    }
    texture_->setImage(engine, 0, Texture::PixelBufferDescriptor(
        pixels, byteCount, Texture::Format::RGBA, Texture::Type::UBYTE,
        [](void* p, size_t, void*) { delete[] static_cast<uint8_t*>(p); }));
}

void HudOverlay::updatePerformanceBadge(Engine& engine,int left,int bottom,int width,int height,
                                        const wchar_t* value) {
    if(!view_ || width<1 || height<1) return;
    const bool resized=width!=width_ || height!=height_;
    if(resized) rebuildTexture(engine,width,height);
    view_->setViewport({left,bottom,static_cast<uint32_t>(width),static_cast<uint32_t>(height)});
    if(!resized && hasUploaded_ && badge_text_==value) return;
    badge_text_=value;
    const std::size_t bytes=static_cast<std::size_t>(width)*height*4;
    auto* pixels=new uint8_t[bytes]{};
    {
        Bitmap bmp(width,height,width*4,PixelFormat32bppPARGB,pixels);
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        const float font=std::clamp(height*.47f,11.f,23.f);
        fillRoundedRect(g,1,1,REAL(width-2),REAL(height-2),6.0f,GColor(219,8,17,29),GColor(185,86,146,157),1.0f);
        drawTextBox(g,badge_text_,6,1,REAL(width-12),REAL(height-2),font,GColor(255,213,248,236),StringAlignmentFar,false);
    }
    texture_->setImage(engine,0,Texture::PixelBufferDescriptor(pixels,bytes,Texture::Format::RGBA,Texture::Type::UBYTE,
                       [](void* p,size_t,void*) { delete[] static_cast<uint8_t*>(p); }));
    hasUploaded_=true;
}

void HudOverlay::render(Renderer& renderer) {
    if (!view_ || !hasUploaded_) return;
    Renderer::ClearOptions noClear;
    noClear.clear = false;
    renderer.setClearOptions(noClear);
    renderer.render(view_);
}

} // namespace desktop
