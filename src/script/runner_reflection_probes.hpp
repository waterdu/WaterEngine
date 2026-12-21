#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace waterengine::runner {
inline constexpr std::size_t max_reflection_probes=4;
inline constexpr std::size_t global_reflection_probe=max_reflection_probes;

struct ProbeCaptureBox {
    std::array<int,3> lo_cm{},hi_cm{},center_cm{};
};
struct SceneReflectionProbe {
    std::string id;
    std::array<int,3> min_cm{},max_cm{};
    std::filesystem::path texture;
    int intensity_lux=16000,exit_margin_cm=40;
    std::optional<ProbeCaptureBox> capture_box;
};
inline bool inside_reflection_probe(const SceneReflectionProbe& zone,
                                    const std::array<double,3>& camera_cm,int margin) noexcept {
    for (std::size_t a=0;a<3;++a)
        if (!std::isfinite(camera_cm[a]) || camera_cm[a]<zone.min_cm[a]-margin ||
            camera_cm[a]>zone.max_cm[a]+margin) return false;
    return true;
}
// Array order is priority. An already-selected box survives in its exit
// margin, except when the camera enters a higher-priority valid box.
inline std::size_t select_reflection_probe(std::span<const SceneReflectionProbe> probes,
        unsigned available,const std::array<double,3>& camera_cm,std::size_t current) noexcept {
    const auto n=probes.size()<max_reflection_probes?probes.size():max_reflection_probes;
    std::size_t best=global_reflection_probe;
    for (std::size_t i=0;i<n;++i)
        if ((available&(1u<<i)) && inside_reflection_probe(probes[i],camera_cm,0)) { best=i;break; }
    if (current<n && (available&(1u<<current)) && best>=current &&
        inside_reflection_probe(probes[current],camera_cm,probes[current].exit_margin_cm)) return current;
    return best;
}

template<class Value,class Object,class Fields,class Integer,class Fail,class Asset>
std::vector<SceneReflectionProbe> parse_reflection_probes(const Value& list,const std::string& key,
        const Object& object,const Fields& fields,const Integer& integer,const Fail& fail,const Asset& asset) {
    if (!list.is_array() || list.as_array().empty() || list.as_array().size()>max_reflection_probes)
        fail(key,"expected an array of one to four reflection probes");
    std::vector<SceneReflectionProbe> out;
    for (const auto& item:list.as_array()) {
        const auto path=key+"["+std::to_string(out.size())+"]";
        const auto& o=object(item,path);
        fields(o,path,{"id","min_cm","max_cm","reflections","intensity_lux","exit_margin_cm","capture_box"});
        const auto id_value=o.find("id");
        if (id_value==o.end() || !id_value->second.is_string()) fail(path+".id","expected a probe ID");
        const auto id=std::string_view(id_value->second.as_string());
        if (id.empty() || id.size()>32 || id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")!=id.npos)
            fail(path+".id","expected 1..32 letters a-z, digits, underscores or hyphens");
        if (id=="global") fail(path+".id","global is reserved for the fallback");
        for (const auto& old:out) if (id==old.id) fail(path+".id","duplicate probe ID");
        const auto bounds=[&](const char* name) {
            const auto where=path+"."+name;
            const auto it=o.find(name);
            if (it==o.end() || !it->second.is_array() || it->second.as_array().size()!=3)
                fail(where,"expected three integer XYZ centimetre coordinates");
            std::array<int,3> result{};
            for (std::size_t a=0;a<3;++a) {
                const auto& v=it->second.as_array()[a];
                if (!v.is_int() || v.as_int()<-1000000 || v.as_int()>1000000)
                    fail(where,"expected coordinates in -1000000..1000000 centimetres");
                result[a]=int(v.as_int());
            }
            return result;
        };
        SceneReflectionProbe probe;
        probe.id=std::string(id);
        probe.min_cm=bounds("min_cm");
        probe.max_cm=bounds("max_cm");
        for (std::size_t a=0;a<3;++a) if (probe.min_cm[a]>=probe.max_cm[a])
            fail(path+".max_cm","each bound must be greater than the corresponding minimum");
        const auto f=o.find("reflections");
        if (f==o.end()) fail(path+".reflections","required reflection KTX1 path");
        probe.texture=asset(f->second,path+".reflections",true,true);
        probe.intensity_lux=integer(o,"intensity_lux",path,16000,1,120000);
        probe.exit_margin_cm=integer(o,"exit_margin_cm",path,40,0,300);
        if (const auto cb=o.find("capture_box");cb!=o.end()) {
            const auto k=path+".capture_box";
            const auto& b=object(cb->second,k);
            fields(b,k,{"min_cm","max_cm","capture_cm"});
            const auto read_box_vec=[&](const char* name) {
                const auto where=k+"."+name;
                const auto it=b.find(name);
                if (it==b.end() || !it->second.is_array() || it->second.as_array().size()!=3)
                    fail(where,"expected three integer XYZ centimetre coordinates");
                std::array<int,3> xyz{};
                for (std::size_t a=0;a<3;++a) {
                    const auto& v=it->second.as_array()[a];
                    if (!v.is_int() || v.as_int()<-1000000 || v.as_int()>1000000)
                        fail(where,"expected coordinates in -1000000..1000000 centimetres");
                    xyz[a]=int(v.as_int());
                }
                return xyz;
            };
            ProbeCaptureBox bspec{read_box_vec("min_cm"),read_box_vec("max_cm"),read_box_vec("capture_cm")};
            for (std::size_t a=0;a<3;++a) {
                if (bspec.lo_cm[a]>=bspec.hi_cm[a])
                    fail(k+".max_cm","each box bound must exceed its minimum");
                if (bspec.center_cm[a]<=bspec.lo_cm[a] || bspec.center_cm[a]>=bspec.hi_cm[a])
                    fail(k+".capture_cm","baked probe origin must lie strictly inside the capture box");
            }
            probe.capture_box=bspec;
        }
        out.push_back(std::move(probe));
    }
    return out;
}
} // namespace waterengine::runner
