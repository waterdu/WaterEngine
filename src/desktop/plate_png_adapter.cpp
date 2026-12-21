#include "plate_png_adapter.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace desktop::plate_asset {
namespace detail{
struct Apartment {
    HRESULT status=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    ~Apartment(){if(SUCCEEDED(status))CoUninitialize();}
    bool available() const noexcept {return SUCCEEDED(status)||status==RPC_E_CHANGED_MODE;}
};
inline void ensure(HRESULT hr,std::string_view operation){
    if (FAILED(hr))throw std::runtime_error("plate PNG: "+std::string(operation)+" failed ("+std::to_string(hr)+")");
}
template<class P>
std::vector<P> decode(const std::filesystem::path& path,
    waterengine::rendering::plate::Shot shot,PngKind kind,const WICPixelFormatGUID& expected_format) {
    using Microsoft::WRL::ComPtr;
    constexpr uint64_t max_file=64u*1024u*1024u;
    std::error_code err;
    const auto len=std::filesystem::file_size(path,err);
    if(err||len<33||len>max_file)throw std::runtime_error("plate PNG length outside 33 B–64 MiB");
    std::ifstream file(path,std::ios::binary);
    std::array<uint8_t,33> header{};
    if(!file.read(reinterpret_cast<char*>(header.data()),std::streamsize(header.size()))||
       !png_contract(header,shot,kind))throw std::runtime_error("plate PNG has wrong signature, bit depth, channels or dimensions");
    auto raw=std::vector<uint8_t>(static_cast<size_t>(len));
    std::copy(header.begin(),header.end(),raw.begin());
    if(!file.read(reinterpret_cast<char*>(raw.data()+33),std::streamsize(len-33))||
       file.peek()!=std::char_traits<char>::eof())throw std::runtime_error("plate PNG changed or was truncated");
    if(!complete_png(raw))throw std::runtime_error("plate PNG has incomplete chunks or invalid checksum");
    Apartment apartment;
    if(!apartment.available())ensure(apartment.status,"initialize COM");
    ComPtr<IWICImagingFactory> factory;
    ensure(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)),"make decoder factory");
    ComPtr<IWICStream> stream;
    ensure(factory->CreateStream(&stream),"make input stream");
    ensure(stream->InitializeFromMemory(raw.data(),DWORD(raw.size())),"read input stream");
    ComPtr<IWICBitmapDecoder> decoder;
    ensure(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnLoad,&decoder),"decode");
    GUID container{};
    ensure(decoder->GetContainerFormat(&container),"check format");
    if(!IsEqualGUID(container,GUID_ContainerFormatPng))throw std::runtime_error("plate PNG was not decoded as PNG");
    UINT frames{};
    ensure(decoder->GetFrameCount(&frames),"check image count");
    if(frames!=1)throw std::runtime_error("plate PNG must have exactly one frame");
    ComPtr<IWICBitmapFrameDecode> frame;
    ensure(decoder->GetFrame(0,&frame),"get image");
    UINT width{},height{};WICPixelFormatGUID fmt{};
    ensure(frame->GetSize(&width,&height),"check decoded dimensions");
    ensure(frame->GetPixelFormat(&fmt),"check pixel format");
    if(width!=shot.width||height!=shot.height)throw std::runtime_error("plate PNG decoded dimensions do not match");
    ComPtr<IWICFormatConverter> converter;IWICBitmapSource* source=frame.Get();
    if(!IsEqualGUID(fmt,expected_format)){
        if(kind!=PngKind::color_rgba8)throw std::runtime_error("plate depth or vegetation decoder changed precision");
        ensure(factory->CreateFormatConverter(&converter),"make color channel converter");
        ensure(converter->Initialize(frame.Get(),expected_format,WICBitmapDitherTypeNone,nullptr,0,
               WICBitmapPaletteTypeCustom),"convert color without downcasting depth");
        source=converter.Get();
    }
    std::vector<P> pixels(size_t(width)*height);
    const auto stride=UINT(width*sizeof(P)),len_out=UINT(pixels.size()*sizeof(P));
    ensure(source->CopyPixels(nullptr,stride,len_out,reinterpret_cast<BYTE*>(pixels.data())),"get pixels");
    return pixels;
}
} // namespace detail
std::vector<std::array<uint8_t,4>> color(const std::filesystem::path& path,waterengine::rendering::plate::Shot shot) {
    return detail::decode<std::array<uint8_t,4>>(path,shot,PngKind::color_rgba8,GUID_WICPixelFormat32bppRGBA);
}
std::vector<uint16_t> depth(const std::filesystem::path& path,waterengine::rendering::plate::Shot shot) {
    return detail::decode<uint16_t>(path,shot,PngKind::depth_gray16,GUID_WICPixelFormat16bppGray);
}
std::vector<uint8_t> vegetation(const std::filesystem::path& path,waterengine::rendering::plate::Shot shot) {
    return detail::decode<uint8_t>(path,shot,PngKind::vegetation_gray8,GUID_WICPixelFormat8bppGray);
}
} // namespace desktop::plate_asset
#endif
