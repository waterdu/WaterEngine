#pragma once
#include "../script/runner_environment.hpp"
#include "filament_environment.hpp"
#include "waterengine/rendering/authored_sky.hpp"

namespace desktop {
// W17 runtime radiance is generated from the same directional KTX as the visible sky.
// Only one current snapshot is resident. Upload is driven by an explicit cell in the
// authored timeline; no wall clock, asynchronous order or frame accumulation.
class CelestialRadiance {
public:
    using Vec=waterengine::rendering::authored_sky::Vec;
    using Frame=waterengine::runner::atmosphere::Frame;
    using Texture=filament::Texture;
    explicit CelestialRadiance(filament::Engine& e):engine_(e){}
    ~CelestialRadiance(){ clear(); }
    CelestialRadiance(const CelestialRadiance&)=delete;
    bool configure(const std::filesystem::path& path){
        clear();
        using namespace waterengine::runner;
        std::ifstream f(path,std::ios::binary|std::ios::ate);
        if(!f || f.tellg()<64 || uint64_t(f.tellg())>radiance_asset_max)return false;
        std::string bytes(static_cast<size_t>(f.tellg()),'\0');
        f.seekg(0); if(!f.read(bytes.data(),static_cast<std::streamsize>(bytes.size())))return false;
        RadianceLayout sig;
        std::string why;
        if(!parse_radiance_ktx(bytes,false,sig,why))return false;
        source_side_=std::min(sig.mips[0].side,64u);
        const auto& mip=sig.mips[0];
        const auto ratio=mip.side/source_side_;
        source_.resize(6u*source_side_*source_side_);
        for(unsigned face=0;face<6;++face)for(unsigned y=0;y<source_side_;++y)
            for(unsigned x=0;x<source_side_;++x){
                std::array<double,3> c{};
                for(unsigned sy=0;sy<ratio;++sy)for(unsigned sx=0;sx<ratio;++sx){
                    uint32_t packed{};
                    const size_t at=mip.offset+face*mip.bytes_per_face+4u*((y*ratio+sy)*mip.side+x*ratio+sx);
                    std::memcpy(&packed,bytes.data()+at,sizeof(packed));
                    const auto v=waterengine::rendering::authored_sky::unpack_radiance(packed);
                    if(!v){clear();return false;}
                    c[0]+=v->x;c[1]+=v->y;c[2]+=v->z;
                }
                const float scale=1.f/float(ratio*ratio);
                source_[(face*source_side_+y)*source_side_+x]={
                    float(c[0])*scale,float(c[1])*scale,float(c[2])*scale};
            }
        return true;
    }
    [[nodiscard]] bool ready()const noexcept {return source_side_>0;}
    [[nodiscard]] Texture* texture()const noexcept {return cube_;}
    [[nodiscard]] std::optional<uint32_t> tick()const noexcept{return tick_;}
    [[nodiscard]] const std::array<filament::math::float3,9>& harmonics()const noexcept{return sh_;}
    [[nodiscard]] unsigned uploads()const noexcept{return uploads_;}
    bool update(uint32_t tick,const Frame& f,const waterengine::runner::PanoramaCycle& sky,
                filament::math::float3 solar_tint) {
        using namespace waterengine::rendering::authored_sky;
        using filament::math::float3;
        if(tick_ && *tick_==tick)return true;
        if(!ready())return false;
        if(!cube_)cube_=Texture::Builder().width(side).height(side).levels(levels)
            .sampler(Texture::Sampler::SAMPLER_CUBEMAP).format(Texture::InternalFormat::R11F_G11F_B10F).build(engine_);
        if(!cube_)return false;
        const float yaw=float((sky.reference_yaw_degrees-f.sun_yaw_degrees)*rad);
        const double c=std::cos(yaw),s=std::sin(yaw);
        const auto sun=direction(f.sun_yaw_degrees,f.sun_elevation_degrees);
        const auto moon=direction(f.sun_yaw_degrees+sky.moon_yaw_offset_degrees,sky.moon_altitude_degrees);
        const float daylight=std::clamp(f.key_percent*.0065f,0.f,1.f);
        const auto radiance=[&](Vec d) {
            const Vec projected{d.x*c+d.z*s,d.y,-d.x*s+d.z*c};
            const float edge=float(smooth(-.04,.17,d.y)),h=float(std::pow(std::abs(d.y),.58));
            const auto& pole=d.y>=0?f.zenith:f.nadir;
            float3 col{};
            const float3 panorama=lookup(projected);
            const float m=edge*sky.blend_percent*.01f, gain=std::lerp(.038f,.82f,daylight);
            const float aura=std::pow(float(std::max(0.0,dot(sun,d))),13.f)*.20f*daylight*edge;
            const float sun_n=sky.sun_radius_tenths*.1f, moon_n=sky.moon_radius_tenths*.1f;
            // At 32px a physical solar disc can miss a sample. Preserve a bounded
            // angular pixel footprint for lighting only; authored visual radius is exact.
            const float sun_sample=float(disc(d,sun,std::max(sun_n,2.8f),1.2))*sky.sun_luminance_percent*.007f*daylight;
            const float moon_sample=float(disc(d,moon,std::max(moon_n,2.8f),1.2))*sky.moon_luminance_percent*.008f*f.stars_percent*.01f;
            constexpr float3 moon_color{.58f,.72f,1.f};
            for(size_t i=0;i<3;++i)
                col[i]=std::clamp(std::lerp(std::lerp(f.horizon[i],pole[i],h),panorama[i]*gain,m)
                    + solar_tint[i]*(aura+sun_sample*edge)+moon_color[i]*moon_sample*edge,0.f,512.f);
            return col;
        };
        std::array<float3,side*side*6> sharp{};
        std::array<double,9> weight_check{};
        std::array<std::array<double,3>,9> harmonics{};
        for(unsigned face=0;face<6;++face)for(unsigned y=0;y<side;++y)for(unsigned x=0;x<side;++x){
            const double u=(x+.5)/side,v=(y+.5)/side;
            const auto d=*cube_ray(face,u,v);
            const auto rgb=radiance(d);
            sharp[(face*side+y)*side+x]=rgb;
            const double omega=4./(side*side*std::pow(1.+(2.*u-1.)*(2.*u-1.)+(2.*v-1.)*(2.*v-1.),1.5));
            const std::array<double,9> b{.282095,-.488603*d.y,.488603*d.z,-.488603*d.x,1.092548*d.x*d.y,
                      -1.092548*d.y*d.z,.315392*(3.*d.z*d.z-1.),-1.092548*d.x*d.z,.546274*(d.x*d.x-d.y*d.y)};
            for(size_t i=0;i<9;++i)for(size_t j=0;j<3;++j)harmonics[i][j]+=rgb[j]*b[i]*omega;
            weight_check[0]+=omega;
        }
        // Filament's radiance(3,...) takes the unmodified real SH coefficients:
        // it folds in diffuse cosine convolution/normalization for its shader.
        const float normalize=float(4.*pi/weight_check[0]);
        for(size_t i=0;i<9;++i)for(size_t j=0;j<3;++j)sh_[i][j]=float(harmonics[i][j])*normalize;
        // Fixed Hammersley taps, GGX distribution mirrored about each cube ray.
        // The complete mip chain is regenerated for the current world-light cell.
        constexpr unsigned taps=24;
        for(unsigned lod=0;lod<levels;++lod){
            const unsigned n=side>>lod;
            auto buf=std::make_unique<float[]>(n*n*6u*3u);
            float* pixel=buf.get();
            const float p=float(lod)/float(levels-1);
            const double alpha2=double(p)*p*p*p;
            std::array<Vec,taps> halfway{};
            if(lod)for(unsigned k=0;k<taps;++k){
                unsigned bits=k;
                double v=0,w=.5;
                for(;bits;bits>>=1,w*=.5)v+=w*double(bits&1u);
                const double theta=2.*pi*(k+.5)/taps,z=std::sqrt((1.-v)/(1.+(alpha2-1.)*v));
                const double r=std::sqrt(std::max(0.,1.-z*z));
                halfway[k]={r*std::cos(theta),r*std::sin(theta),z};
            }
            for(unsigned face=0;face<6;++face)for(unsigned y=0;y<n;++y)for(unsigned x=0;x<n;++x){
                float3 value{};
                if(!lod)value=sharp[(face*side+y)*side+x];
                else {
                    const auto d=*cube_ray(face,(x+.5)/n,(y+.5)/n);
                    const auto up=std::abs(d.y)<.98?Vec{0,1,0}:Vec{1,0,0};
                    const auto tangent=*unit(cross(up,d)),bitangent=cross(d,tangent);
                    float sum=0.f;
                    for(const auto& q:halfway){
                        const Vec half{tangent.x*q.x+bitangent.x*q.y+d.x*q.z,
                                       tangent.y*q.x+bitangent.y*q.y+d.y*q.z,
                                       tangent.z*q.x+bitangent.z*q.y+d.z*q.z};
                        const Vec l{2.*q.z*half.x-d.x,2.*q.z*half.y-d.y,2.*q.z*half.z-d.z};
                        const float weight=float(dot(d,l));
                        if(weight<=0.f)continue;
                        value+=texel(sharp.data(),side,l)*weight;
                        sum+=weight;
                    }
                    value=sum>0.f?value/sum:radiance(d);
                }
                *pixel++=value.r;*pixel++=value.g;*pixel++=value.b;
            }
            Texture::PixelBufferDescriptor pixels(buf.release(),n*n*6u*3u*sizeof(float),Texture::Format::RGB,
                Texture::Type::FLOAT,[](void* data,size_t,void*){delete[] static_cast<float*>(data);});
            cube_->setImage(engine_,lod,0,0,0,n,n,6,std::move(pixels));
        }
        tick_=tick;
        ++uploads_;
        return true;
    }
    void clear(){
        if(cube_)engine_.destroy(cube_);
        cube_=nullptr;source_.clear();source_side_=0;tick_.reset();sh_={};uploads_=0;
    }
    static constexpr unsigned side=32, levels=6;
private:
    static Vec cross(Vec a,Vec b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
    using RGB=filament::math::float3;
    static RGB texel(const RGB* data,unsigned side,Vec direction) {
        const auto f=waterengine::rendering::authored_sky::cube_face_uv(direction);
        if(!f)return {};
        const auto x=std::clamp(f->u*side-.5,0.,side-1.),y=std::clamp(f->v*side-.5,0.,side-1.);
        const unsigned a=unsigned(x),b=unsigned(y),c=std::min(a+1,side-1),d=std::min(b+1,side-1);
        const auto* face=data+f->face*side*side;
        const auto mix=[](RGB a,RGB b,float q){return a+(b-a)*q;};
        return mix(mix(face[b*side+a],face[b*side+c],float(x-a)),
                   mix(face[d*side+a],face[d*side+c],float(x-a)),float(y-b));
    }
    RGB lookup(Vec direction)const {return texel(source_.data(),source_side_,direction);}
    filament::Engine& engine_;
    Texture* cube_{};
    unsigned source_side_{},uploads_{};
    std::vector<RGB> source_;
    std::optional<uint32_t> tick_;
    std::array<RGB,9> sh_{};
};
} // namespace desktop

