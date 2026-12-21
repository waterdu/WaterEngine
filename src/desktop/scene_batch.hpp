#pragma once

#include "waterengine/runner/scene_lod.hpp"
#include <unordered_map>
#include "waterengine/runner/world_pack.hpp"
// W1-c static-mesh GPU instancing + 3-level LOD helper for preview scene_models.
// Parses the small untextured, unskinned subset of GLB used by display assets, bakes
// runtime vertex-clustered LODs (LOD0 original, LOD1 ~16^3 grid, LOD2 ~8^3 grid),
// and renders each (pool, primitive, LOD) bucket as one Filament Renderable with an
// InstanceBuffer (automatic GPU instancing, up to Engine::getMaxAutomaticInstances()
// per draw) and per-instance tint through an instanced unlit toon material.
// Anything outside the subset (textures, skin, morphs, moving animation, material
// overrides, pbr) returns batchable=false and stays on the per-instance gltfio path.

#include <filament/Engine.h>
#include <filament/IndexBuffer.h>
#include <filament/InstanceBuffer.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/RenderableManager.h>
#include <filament/Scene.h>
#include <filament/TransformManager.h>
#include <filament/VertexBuffer.h>
#include <filament/Box.h>

#include <math/mat3.h>
#include <math/mat4.h>
#include <math/norm.h>
#include <math/quat.h>
#include <math/vec2.h>
#include <math/vec3.h>
#include <math/vec4.h>
#include <utils/Entity.h>
#include <utils/EntityManager.h>

#include "filament_kit.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace desktop::scenebatch {
namespace lod = waterengine::runner::scene_lod;

using namespace filament::math;

// ---------- minimal JSON (glTF JSON contains floats; engine strict_json is integer-only) ----------
struct J {
    enum class Kind { Null, Bool, Num, Str, Arr, Obj } kind = Kind::Null;
    double num = 0;
    bool boolean = false;
    std::string str;
    std::vector<J> arr;
    std::map<std::string, J> obj;

    const J* get(std::string_view key) const {
        if (kind != Kind::Obj) return nullptr;
        const auto it = obj.find(std::string(key));
        return it == obj.end() ? nullptr : &it->second;
    }
    bool is_obj() const { return kind == Kind::Obj; }
    bool is_arr() const { return kind == Kind::Arr; }
    bool is_num() const { return kind == Kind::Num; }
    double n(double fallback = 0) const { return kind == Kind::Num ? num : fallback; }
    int i(int fallback = 0) const { return kind == Kind::Num ? int(num) : fallback; }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view src) : s_(src) {}
    bool parse(J& out) {
        skip();
        if (!value(out, 0)) return false;
        skip();
        return pos_ == s_.size();
    }
private:
    std::string_view s_;
    size_t pos_ = 0;
    void skip() {
        while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) ++pos_;
    }
    bool value(J& out, int depth) {
        if (depth > 96 || pos_ >= s_.size()) return false;
        skip();
        if (pos_ >= s_.size()) return false;
        const char c = s_[pos_];
        if (c == '{') return object(out, depth);
        if (c == '[') return array(out, depth);
        if (c == '"') { out.kind = J::Kind::Str; return string(out.str); }
        if (s_.compare(pos_, 4, "true") == 0) { pos_ += 4; out.kind = J::Kind::Bool; out.boolean = true; return true; }
        if (s_.compare(pos_, 5, "false") == 0) { pos_ += 5; out.kind = J::Kind::Bool; out.boolean = false; return true; }
        if (s_.compare(pos_, 4, "null") == 0) { pos_ += 4; out.kind = J::Kind::Null; return true; }
        if (c == '-' || (c >= '0' && c <= '9')) return number(out);
        return false;
    }
    bool number(J& out) {
        const char* begin = s_.data() + pos_;
        char* end = nullptr;
        out.num = std::strtod(begin, &end);
        if (!end || end == begin) return false;
        // strtod may read past s_.size() only if not null-terminated; JSON chunk in GLB is padded but copy is safer.
        const size_t used = size_t(end - begin);
        if (used > s_.size() - pos_) return false;
        pos_ += used;
        out.kind = J::Kind::Num;
        return true;
    }
    bool string(std::string& out) {
        if (pos_ >= s_.size() || s_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < s_.size()) {
            const char c = s_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= s_.size()) return false;
                const char e = s_[pos_++];
                switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u':
                    if (pos_ + 4 > s_.size()) return false;
                    pos_ += 4; // names are not inspected for non-ASCII; keep a placeholder
                    out.push_back('?');
                    break;
                default: return false;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }
    bool array(J& out, int depth) {
        out.kind = J::Kind::Arr;
        out.arr.clear();
        ++pos_;
        skip();
        if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; return true; }
        while (true) {
            J item;
            if (!value(item, depth + 1)) return false;
            out.arr.push_back(std::move(item));
            skip();
            if (pos_ >= s_.size()) return false;
            if (s_[pos_] == ',') { ++pos_; continue; }
            if (s_[pos_] == ']') { ++pos_; return true; }
            return false;
        }
    }
    bool object(J& out, int depth) {
        out.kind = J::Kind::Obj;
        out.obj.clear();
        ++pos_;
        skip();
        if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; return true; }
        while (true) {
            skip();
            std::string key;
            if (pos_ >= s_.size() || s_[pos_] != '"' || !string(key)) return false;
            skip();
            if (pos_ >= s_.size() || s_[pos_] != ':') return false;
            ++pos_;
            J item;
            if (!value(item, depth + 1)) return false;
            out.obj.emplace(std::move(key), std::move(item));
            skip();
            if (pos_ >= s_.size()) return false;
            if (s_[pos_] == ',') { ++pos_; continue; }
            if (s_[pos_] == '}') { ++pos_; return true; }
            return false;
        }
    }
};

// ---------- parsed mesh + textureless LODs ----------
struct Vertex {
    float3 pos;
    short4 tangent; // Filament packs normal+tangent as a quaternion
};
static_assert(sizeof(Vertex) >= 20);

struct LodMesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    float3 bounds_min{}, bounds_max{};
    uint32_t triangle_count() const { return uint32_t(indices.size() / 3); }
};

struct Primitive {
    float4 base_color{1, 1, 1, 1};
    std::array<LodMesh, 3> lods;
};

struct Asset {
    std::vector<Primitive> primitives;
    bool batchable = false;
    std::string reason = "not_parsed";
};

// Validate the complete pair before replacing any generated tier.
inline bool replace_with_baked_lods(Asset& base,Asset& low1,Asset& low2) {
    if(!base.batchable || !low1.batchable || !low2.batchable ||
       base.primitives.empty() || base.primitives.size()!=low1.primitives.size() ||
       base.primitives.size()!=low2.primitives.size()) return false;
    for(size_t i=0;i<base.primitives.size();++i){
        const auto& reference=base.primitives[i];
        const auto& a=low1.primitives[i];
        const auto& b=low2.primitives[i];
        for(size_t ch=0;ch<4;++ch)
            if(std::abs(reference.base_color[ch]-a.base_color[ch])>.002f ||
               std::abs(reference.base_color[ch]-b.base_color[ch])>.002f)return false;
        const auto& raw=reference.lods[0];
        const auto& first=a.lods[0];
        const auto& second=b.lods[0];
        if(!waterengine::runner::world_pack::lod_chain({raw.triangle_count(),first.triangle_count(),second.triangle_count()}))
            return false;
        // All tiers retain the same origin, orientation, and approximate dimensions
        // or the swap would cause models to teleport/flip while traversing.
        for(size_t j=0;j<3;++j){
            const float width=std::max(.06f,raw.bounds_max[j]-raw.bounds_min[j]);
            const float center=(raw.bounds_max[j]+raw.bounds_min[j])*.5f;
            for(const auto* candidate : {&first,&second}){
                const float mid=(candidate->bounds_max[j]+candidate->bounds_min[j])*.5f;
                const float measure=candidate->bounds_max[j]-candidate->bounds_min[j];
                if(std::abs(center-mid)>.18f*width || measure>1.24f*width ||
                   (width>.06f && measure<.52f*width))return false;
            }
        }
    }
    for(size_t i=0;i<base.primitives.size();++i){
        base.primitives[i].lods[1]=std::move(low1.primitives[i].lods[0]);
        base.primitives[i].lods[2]=std::move(low2.primitives[i].lods[0]);
    }
    return true;
}

struct RawMesh {
    std::vector<float3> positions, normals;
    std::vector<uint32_t> indices;
};

inline float3 clamp_min(const float3& a, const float3& b) {
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}
inline float3 clamp_max(const float3& a, const float3& b) {
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}

inline LodMesh build_lod(RawMesh mesh, int grid) {
    LodMesh out;
    if (mesh.positions.empty() || mesh.indices.empty()) return out;
    float3 mn = mesh.positions[0], mx = mesh.positions[0];
    for (const auto& p : mesh.positions) { mn = clamp_min(mn, p); mx = clamp_max(mx, p); }
    if (grid > 0) {
        const float extent = std::max({mx.x - mn.x, mx.y - mn.y, mx.z - mn.z});
        if (extent > 1e-8f) {
            const float cell = extent / float(grid);
            struct Cluster { float3 pos{}; float3 nrm{}; int n = 0; };
            std::unordered_map<uint32_t, uint32_t> map;
            map.reserve(mesh.positions.size());
            std::vector<Cluster> clusters;
            std::vector<uint32_t> remap(mesh.positions.size(), 0);
            for (size_t i = 0; i < mesh.positions.size(); ++i) {
                const auto& p = mesh.positions[i];
                const int ix = std::clamp(int((p.x - mn.x) / cell), 0, grid - 1);
                const int iy = std::clamp(int((p.y - mn.y) / cell), 0, grid - 1);
                const int iz = std::clamp(int((p.z - mn.z) / cell), 0, grid - 1);
                const uint32_t key = (uint32_t(ix) << 16) | (uint32_t(iy) << 8) | uint32_t(iz);
                auto [it, inserted] = map.emplace(key, uint32_t(clusters.size()));
                if (inserted) clusters.push_back({});
                const auto c = it->second;
                remap[i] = c;
                clusters[c].pos += p;
                if (i < mesh.normals.size()) clusters[c].nrm += mesh.normals[i];
                clusters[c].n += 1;
            }
            std::vector<uint32_t> tris;
            tris.reserve(mesh.indices.size());
            for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
                const uint32_t a = remap[mesh.indices[t]], b = remap[mesh.indices[t + 1]], c = remap[mesh.indices[t + 2]];
                if (a == b || b == c || a == c) continue;
                tris.push_back(a); tris.push_back(b); tris.push_back(c);
            }
            if (!tris.empty()) {
                out.vertices.resize(clusters.size());
                for (size_t i = 0; i < clusters.size(); ++i) {
                    const float inv = 1.0f / float(clusters[i].n ? clusters[i].n : 1);
                    Vertex v{};
                    v.pos = clusters[i].pos * inv;
                    float3 n = clusters[i].nrm;
                    if (n.x * n.x + n.y * n.y + n.z * n.z < 1e-12f) n = float3{0, 1, 0};
                    v.tangent = desktop::packNormalAsTangent(n);
                    out.vertices[i] = v;
                }
                out.indices = std::move(tris);
            }
        }
    }
    if (out.indices.empty()) {
        out.vertices.resize(mesh.positions.size());
        for (size_t i = 0; i < mesh.positions.size(); ++i) {
            const float3 n = i < mesh.normals.size() ? mesh.normals[i] : float3{0, 1, 0};
            out.vertices[i] = Vertex{mesh.positions[i], desktop::packNormalAsTangent(n)};
        }
        out.indices = mesh.indices;
    }
    out.bounds_min = out.vertices[0].pos;
    out.bounds_max = out.vertices[0].pos;
    for (const auto& v : out.vertices) {
        out.bounds_min = clamp_min(out.bounds_min, v.pos);
        out.bounds_max = clamp_max(out.bounds_max, v.pos);
    }
    return out;
}

inline bool mat4_from_json_trs(const J* node, mat4f& out) {
    if (!node || node->kind != J::Kind::Obj) return false;
    if (const J* m = node->get("matrix"); m && m->is_arr() && m->arr.size() == 16) {
        mat4f v{};
        for (size_t col = 0; col < 4; ++col)
            for (size_t row = 0; row < 4; ++row)
                v[col][row] = float(m->arr[col * 4 + row].n());
        out = v; // glTF stores column-major 4x4 directly
        return true;
    }
    float3 t{0, 0, 0}, s{1, 1, 1};
    quatf q{1, 0, 0, 0};
    if (const J* tr = node->get("translation"); tr && tr->is_arr() && tr->arr.size() == 3)
        t = {float(tr->arr[0].n()), float(tr->arr[1].n()), float(tr->arr[2].n())};
    if (const J* sc = node->get("scale"); sc && sc->is_arr() && sc->arr.size() == 3)
        s = {float(sc->arr[0].n()), float(sc->arr[1].n()), float(sc->arr[2].n())};
    if (const J* ro = node->get("rotation"); ro && ro->is_arr() && ro->arr.size() == 4) {
        q = normalize(quatf{float(ro->arr[3].n()), float(ro->arr[0].n()), float(ro->arr[1].n()), float(ro->arr[2].n())});
    }
    out = mat4f::translation(t) * mat4f(q) * mat4f::scaling(s);
    return true;
}

inline Asset parse_asset(const std::vector<uint8_t>& bytes,bool generate_lod=true) {
    Asset asset;
    if (bytes.size() < 20) { asset.reason = "short_glb"; return asset; }
    uint32_t magic = 0, version = 0, total = 0, json_len = 0, json_type = 0;
    std::memcpy(&magic, bytes.data(), 4);
    std::memcpy(&version, bytes.data() + 4, 4);
    std::memcpy(&total, bytes.data() + 8, 4);
    std::memcpy(&json_len, bytes.data() + 12, 4);
    std::memcpy(&json_type, bytes.data() + 16, 4);
    if (magic != 0x46546C67u || version != 2 || total > bytes.size() || json_len > bytes.size() - 20) {
        asset.reason = "bad_glb_header"; return asset;
    }
    const size_t json_start = 20;
    const size_t bin_header = json_start + json_len;
    if (bin_header + 8 > bytes.size()) { asset.reason = "no_bin_chunk"; return asset; }
    uint32_t bin_len = 0, bin_type = 0;
    std::memcpy(&bin_len, bytes.data() + bin_header, 4);
    std::memcpy(&bin_type, bytes.data() + bin_header + 4, 4);
    if (bin_type != 0x004E4942u || bin_header + 8 + bin_len > bytes.size()) { asset.reason = "bad_bin_chunk"; return asset; }
    const uint8_t* bin = bytes.data() + bin_header + 8;
    J root;
    JsonParser parser(std::string_view(reinterpret_cast<const char*>(bytes.data() + json_start), json_len));
    if (!parser.parse(root) || !root.is_obj()) { asset.reason = "json_parse_failed"; return asset; }

    const auto* accessors = root.get("accessors");
    const auto* views = root.get("bufferViews");
    const auto* meshes = root.get("meshes");
    const auto* nodes = root.get("nodes");
    if (!accessors || !accessors->is_arr() || !views || !views->is_arr() || !meshes || !meshes->is_arr() ||
        !nodes || !nodes->is_arr()) { asset.reason = "missing_core_arrays"; return asset; }
    if (const J* skins = root.get("skins"); skins && skins->is_arr() && !skins->arr.empty()) {
        asset.reason = "has_skins"; return asset;
    }
    // Moving animations need gltfio's skinned/articulated path.
    if (const J* anims = root.get("animations"); anims && anims->is_arr()) {
        for (const auto& anim : anims->arr) {
            const J* samplers = anim.get("samplers");
            if (!samplers || !samplers->is_arr()) continue;
            for (const auto& sm : samplers->arr) {
                const J* out_idx = sm.get("output");
                if (!out_idx || !out_idx->is_num()) continue;
                const size_t ai = size_t(out_idx->i(-1));
                if (ai >= accessors->arr.size()) { asset.reason = "bad_animation_accessor"; return asset; }
                const J& acc = accessors->arr[ai];
                const J* bv_idx = acc.get("bufferView");
                if (!bv_idx || !bv_idx->is_num()) continue;
                const size_t bi = size_t(bv_idx->i(-1));
                if (bi >= views->arr.size()) { asset.reason = "bad_animation_view"; return asset; }
                const J& bv = views->arr[bi];
                const int count = acc.get("count") ? acc.get("count")->i(0) : 0;
                const int comps = strcmp(acc.get("type") && acc.get("type")->kind == J::Kind::Str ? acc.get("type")->str.c_str() : "SCALAR", "VEC3") == 0 ? 3 :
                                  strcmp(acc.get("type") && acc.get("type")->kind == J::Kind::Str ? acc.get("type")->str.c_str() : "SCALAR", "VEC4") == 0 ? 4 : 1;
                const size_t stride = size_t(bv.get("byteStride") ? bv.get("byteStride")->i(comps * 4) : comps * 4);
                const size_t off = size_t(bv.get("byteOffset") ? bv.get("byteOffset")->i(0) : 0) +
                                   size_t(acc.get("byteOffset") ? acc.get("byteOffset")->i(0) : 0);
                if (count > 1 && stride > 0) {
                    if (off + stride * size_t(count) > bin_len) { asset.reason = "animation_oob"; return asset; }
                    for (int k = 1; k < count; ++k) {
                        if (std::memcmp(bin + off, bin + off + stride * size_t(k), stride) != 0) {
                            asset.reason = "animated"; return asset;
                        }
                    }
                }
            }
        }
    }
    if (const J* materials = root.get("materials"); materials && materials->is_arr()) {
        for (const auto& m : materials->arr) {
            if (const J* am = m.get("alphaMode"); am && am->kind == J::Kind::Str && am->str != "OPAQUE") {
                asset.reason = "alpha_material"; return asset;
            }
            if (m.get("doubleSided") && m.get("doubleSided")->kind == J::Kind::Bool && m.get("doubleSided")->boolean) {
                asset.reason = "double_sided_material"; return asset;
            }
            if (const J* pbr = m.get("pbrMetallicRoughness"); pbr && pbr->is_obj()) {
                if (pbr->get("baseColorTexture")) { asset.reason = "textured_material"; return asset; }
            }
        }
    }

    auto accessor_data = [&](size_t ai, int comps, int comp_type, const uint8_t*& ptr, size_t& stride, size_t& count) -> bool {
        if (ai >= accessors->arr.size()) return false;
        const J& a = accessors->arr[ai];
        if (a.get("sparse")) return false;
        const J* bvi = a.get("bufferView");
        if (!bvi || !bvi->is_num()) return false;
        const size_t bi = size_t(bvi->i(-1));
        if (bi >= views->arr.size()) return false;
        const J& bv = views->arr[bi];
        const int type_comps = [&] {
            const J* t = a.get("type");
            if (!t || t->kind != J::Kind::Str) return 0;
            if (t->str == "VEC3") return 3;
            if (t->str == "VEC2") return 2;
            if (t->str == "VEC4") return 4;
            if (t->str == "SCALAR") return 1;
            return 0;
        }();
        if (type_comps != comps) return false;
        const int ct = a.get("componentType") ? a.get("componentType")->i(0) : 0;
        if (ct != comp_type) return false;
        count = size_t(a.get("count") ? a.get("count")->i(0) : 0);
        const size_t elem = size_t(comps) * (comp_type == 5126 ? 4 : comp_type == 5123 ? 2 : comp_type == 5125 ? 4 : 1);
        const J* st = bv.get("byteStride");
        stride = st && st->is_num() ? size_t(st->i(elem)) : elem;
        const size_t off = size_t(bv.get("byteOffset") ? bv.get("byteOffset")->i(0) : 0) +
                           size_t(a.get("byteOffset") ? a.get("byteOffset")->i(0) : 0);
        if (stride < elem || count == 0 || off > bin_len || stride * count > bin_len - off) return false;
        ptr = bin + off;
        return true;
    };

    std::vector<Primitive> primitives;
    bool failed = false;
    std::string fail_reason;
    auto process_mesh = [&](size_t mesh_idx, const mat4f& world) {
        if (failed) return;
        if (mesh_idx >= meshes->arr.size()) { failed = true; fail_reason = "bad_mesh_index"; return; }
        const J& mesh = meshes->arr[mesh_idx];
        const J* prims = mesh.get("primitives");
        if (!prims || !prims->is_arr()) { failed = true; fail_reason = "bad_primitives"; return; }
        for (const auto& p : prims->arr) {
            if (p.get("targets")) { failed = true; fail_reason = "morph_targets"; return; }
            const J* mode = p.get("mode");
            if (mode && mode->is_num() && mode->i(4) != 4) { failed = true; fail_reason = "non_triangles"; return; }
            const J* attrs = p.get("attributes");
            if (!attrs || !attrs->is_obj()) { failed = true; fail_reason = "missing_attributes"; return; }
            const J* pos_acc = attrs->get("POSITION");
            const J* nrm_acc = attrs->get("NORMAL");
            const J* idx_acc = p.get("indices");
            if (!pos_acc || !pos_acc->is_num() || !nrm_acc || !nrm_acc->is_num() || !idx_acc || !idx_acc->is_num()) {
                failed = true; fail_reason = "missing_stream"; return;
            }
            const uint8_t* pdata = nullptr; size_t pstride = 0, pcount = 0;
            const uint8_t* ndata = nullptr; size_t nstride = 0, ncount = 0;
            const uint8_t* idata = nullptr; size_t istride = 0, icount = 0;
            if (!accessor_data(size_t(pos_acc->i(-1)), 3, 5126, pdata, pstride, pcount) ||
                !accessor_data(size_t(nrm_acc->i(-1)), 3, 5126, ndata, nstride, ncount) || ncount != pcount) {
                failed = true; fail_reason = "bad_vertex_accessor"; return;
            }
            if (idx_acc->i(-1) >= 0) {
                const J& ia = accessors->arr[size_t(idx_acc->i(-1))];
                const int ct = ia.get("componentType") ? ia.get("componentType")->i(0) : 0;
                if (ct != 5123 && ct != 5125 && ct != 5121) { failed = true; fail_reason = "bad_index_type"; return; }
                if (!accessor_data(size_t(idx_acc->i(-1)), 1, ct, idata, istride, icount) || icount < 3) {
                    failed = true; fail_reason = "bad_index_accessor"; return;
                }
            } else { failed = true; fail_reason = "non_indexed"; return; }

            RawMesh raw;
            raw.positions.resize(pcount);
            raw.normals.resize(ncount);
            const mat4f inv_world = inverse(world);
            const float3 nc0 = inv_world[0].xyz, nc1 = inv_world[1].xyz, nc2 = inv_world[2].xyz;
            for (size_t i = 0; i < pcount; ++i) {
                float3 p{}, n{};
                std::memcpy(&p, pdata + pstride * i, sizeof(float3));
                std::memcpy(&n, ndata + nstride * i, sizeof(float3));
                raw.positions[i] = (world * float4{p, 1.0f}).xyz;
                // Multiply by the transpose of the inverse 3x3 (normal matrix).
                const float3 tn = normalize(float3{
                    nc0.x*n.x + nc0.y*n.y + nc0.z*n.z,
                    nc1.x*n.x + nc1.y*n.y + nc1.z*n.z,
                    nc2.x*n.x + nc2.y*n.y + nc2.z*n.z});
                raw.normals[i] = (tn.x * tn.x + tn.y * tn.y + tn.z * tn.z > 1e-12f) ? tn : float3{0, 1, 0};
            }
            raw.indices.reserve(icount);
            for (size_t i = 0; i < icount; ++i) {
                uint32_t idx = 0;
                if (istride == 2) { uint16_t v; std::memcpy(&v, idata + istride * i, 2); idx = v; }
                else if (istride == 1) { idx = idata[i]; }
                else { std::memcpy(&idx, idata + istride * i, 4); }
                if (idx >= pcount) { failed = true; fail_reason = "index_oob"; return; }
                raw.indices.push_back(idx);
            }
            Primitive prim;
            prim.base_color = float4{1, 1, 1, 1};
            if (const J* mat_idx = p.get("material"); mat_idx && mat_idx->is_num()) {
                const J* mats = root.get("materials");
                const size_t mi = size_t(mat_idx->i(-1));
                if (!mats || !mats->is_arr() || mi >= mats->arr.size()) { failed = true; fail_reason = "bad_material"; return; }
                if (const J* pbr = mats->arr[mi].get("pbrMetallicRoughness"); pbr && pbr->is_obj()) {
                    if (const J* bc = pbr->get("baseColorFactor"); bc && bc->is_arr() && bc->arr.size() == 4) {
                        prim.base_color = float4{float(bc->arr[0].n(1)), float(bc->arr[1].n(1)),
                                                 float(bc->arr[2].n(1)), float(bc->arr[3].n(1))};
                    }
                }
            }
            prim.lods[0] = build_lod(raw, 0);
            if(generate_lod){
                prim.lods[1] = build_lod(raw, 16);
                prim.lods[2] = build_lod(raw, 8);
            }
            if (prim.lods[0].indices.empty()) { failed = true; fail_reason = "empty_mesh"; return; }
            primitives.push_back(std::move(prim));
        }
    };

    // Traverse nodes from the default scene (or all parentless nodes).
    std::vector<uint8_t> has_parent(nodes->arr.size(), 0);
    for (const auto& n : nodes->arr) {
        if (const J* ch = n.get("children"); ch && ch->is_arr())
            for (const auto& c : ch->arr) if (c.is_num() && size_t(c.i()) < has_parent.size()) has_parent[size_t(c.i())] = 1;
    }
    std::vector<size_t> roots;
    const J* scenes = root.get("scenes");
    if (scenes && scenes->is_arr() && !scenes->arr.empty()) {
        const int default_scene = root.get("scene") ? root.get("scene")->i(0) : 0;
        const J& sc = scenes->arr[size_t(std::clamp(default_scene, 0, int(scenes->arr.size()) - 1))];
        if (const J* rn = sc.get("nodes"); rn && rn->is_arr())
            for (const auto& r : rn->arr) if (r.is_num() && size_t(r.i()) < nodes->arr.size()) roots.push_back(size_t(r.i()));
    }
    if (roots.empty()) {
        for (size_t i = 0; i < nodes->arr.size(); ++i) if (!has_parent[i]) roots.push_back(i);
    }
    struct StackItem { size_t node; mat4f parent; int depth; };
    std::vector<StackItem> stack;
    for (size_t r : roots) stack.push_back({r, mat4f{}, 0});
    while (!stack.empty() && !failed) {
        auto item = stack.back(); stack.pop_back();
        if (item.depth > 64) { failed = true; fail_reason = "node_depth"; break; }
        const J& node = nodes->arr[item.node];
        if (node.get("skin")) { failed = true; fail_reason = "skinned_node"; break; }
        mat4f local{};
        if (!mat4_from_json_trs(&node, local)) { failed = true; fail_reason = "bad_node_transform"; break; }
        const mat4f world = item.parent * local;
        if (const J* mesh = node.get("mesh"); mesh && mesh->is_num()) process_mesh(size_t(mesh->i(-1)), world);
        if (const J* ch = node.get("children"); ch && ch->is_arr()) {
            for (const auto& c : ch->arr) if (c.is_num() && size_t(c.i()) < nodes->arr.size())
                stack.push_back({size_t(c.i()), world, item.depth + 1});
        }
    }
    if (failed || primitives.empty()) { asset.reason = failed ? fail_reason : "no_primitives"; return asset; }
    asset.primitives = std::move(primitives);
    asset.batchable = true;
    asset.reason = "ok";
    return asset;
}

// ---------- renderer ----------
struct Item {
    mat4f world{};
    float4 tint{1, 1, 1, 1};
    float3 center{};
    uint32_t id{}; // stable author scene_model id across preview camera samples
};

class PoolRenderer {
public:
    struct Stats {
        size_t instances = 0;
        size_t batches = 0;
        std::array<size_t, 3> lod_instances{};
        uint64_t visible_triangles = 0;
        size_t fading{}, fade_dropped{};
        uint8_t min_far_steps{}, max_far_steps{};
    };
    static uint64_t asset_triangles(const Asset& asset) {
        uint64_t n = 0;
        for (const auto& p : asset.primitives) n += p.lods[0].triangle_count();
        return n;
    }
    bool init(filament::Engine& engine, filament::Scene& scene, filament::Material* material,
              const Asset& asset, const float3& light_dir, const float3& key_color,
              const float3& shadow_tint, const float3& rim_color, filament::Material* masked = nullptr) {
        engine_ = &engine;
        scene_ = &scene;
        material_ = material;
        masked_ = masked;
        lod_triangles_ = {};
        changed_pair_ = {};
        light_dir_ = light_dir; key_color_ = key_color; shadow_tint_ = shadow_tint; rim_color_ = rim_color;
        if (!engine_ || !scene_ || !material_ || !asset.batchable) return false;
        chunk_capacity_ = std::min<size_t>(64, engine.getMaxAutomaticInstances());
        if (chunk_capacity_ == 0) return false;
        prims_.resize(asset.primitives.size());
        for (size_t pi = 0; pi < asset.primitives.size(); ++pi) {
            auto& dst = prims_[pi];
            dst.base_color = asset.primitives[pi].base_color;
            const auto& levels=asset.primitives[pi].lods;
            auto equals=[](const LodMesh& a,const LodMesh& b) {
                return a.indices==b.indices && a.vertices.size()==b.vertices.size() &&
                    std::equal(a.vertices.begin(),a.vertices.end(),b.vertices.begin(),[](const Vertex& u,const Vertex& v) {
                        return u.pos.x==v.pos.x && u.pos.y==v.pos.y && u.pos.z==v.pos.z &&
                            u.tangent.x==v.tangent.x && u.tangent.y==v.tangent.y &&
                            u.tangent.z==v.tangent.z && u.tangent.w==v.tangent.w;
                    });
            };
            for(size_t li=0;li<2;++li)
                changed_pair_[li]=changed_pair_[li]||!equals(levels[li],levels[li+1]);
            for (size_t li = 0; li < 3; ++li) {
                const auto& src = asset.primitives[pi].lods[li];
                if (src.vertices.empty() || src.indices.empty()) return false;
                auto& g = dst.lods[li];
                g.bounds_min = src.bounds_min;
                g.bounds_max = src.bounds_max;
                const size_t vcount = src.vertices.size();
                const size_t icount = src.indices.size();
                lod_triangles_[li] += icount / 3u;
                auto* verts = new Vertex[vcount];
                std::copy(src.vertices.begin(), src.vertices.end(), verts);
                auto* idxs = new uint32_t[icount];
                std::copy(src.indices.begin(), src.indices.end(), idxs);
                g.vb = filament::VertexBuffer::Builder()
                    .vertexCount(uint32_t(vcount)).bufferCount(1)
                    .attribute(filament::VertexAttribute::POSITION, 0, filament::VertexBuffer::AttributeType::FLOAT3,
                               offsetof(Vertex, pos), sizeof(Vertex))
                    .attribute(filament::VertexAttribute::TANGENTS, 0, filament::VertexBuffer::AttributeType::SHORT4,
                               offsetof(Vertex, tangent), sizeof(Vertex))
                    .normalized(filament::VertexAttribute::TANGENTS)
                    .build(engine);
                g.ib = filament::IndexBuffer::Builder().indexCount(uint32_t(icount))
                    .bufferType(filament::IndexBuffer::IndexType::UINT).build(engine);
                g.vb->setBufferAt(engine, 0, filament::VertexBuffer::BufferDescriptor(
                    verts, sizeof(Vertex) * vcount, [](void* p, size_t, void*) { delete[] static_cast<Vertex*>(p); }));
                g.ib->setBuffer(engine, filament::IndexBuffer::BufferDescriptor(
                    idxs, sizeof(uint32_t) * icount, [](void* p, size_t, void*) { delete[] static_cast<uint32_t*>(p); }));
                if (!g.vb || !g.ib) return false;
            }
        }
        return true;
    }

    void shutdown() {
        if (!engine_) return;
        for (auto& prim : prims_) {
            for (auto& list : prim.chunks) {
                for (auto& chunk : list) destroy_chunk(chunk);
                list.clear();
            }
            for (size_t li = 0; li < 3; ++li) {
                auto& g = prim.lods[li];
                if (g.vb) engine_->destroy(g.vb);
                if (g.ib) engine_->destroy(g.ib);
                g.vb = nullptr; g.ib = nullptr;
            }
        }
        prims_.clear();
        engine_ = nullptr; scene_ = nullptr; material_ = nullptr; masked_ = nullptr;
        tracks_.clear();
    }

    void sync(const std::vector<Item>& items, const float3& eye, float lod1_distance_m, float lod2_distance_m,
              lod::Capacity& capacity) {
        stats_ = {};
        if (!engine_ || prims_.empty()) return;
        struct Draw { const Item* item; float signed_mix; };
        struct Fade { const Item* item; lod::Decision plan; uint64_t extra; };
        std::array<std::vector<Draw>, 6> draws; // three regular tiers, three complementary tiers
        std::vector<Fade> fades;
        ++sweep_;
        for (const auto& it : items) {
            const float3 d = it.center - eye;
            const float dist = std::sqrt(d.x*d.x + d.y*d.y + d.z*d.z);
            const auto ordinary=lod::ordinary(dist,lod1_distance_m,lod2_distance_m);
            if(!masked_ || !it.id) {
                draws[ordinary].push_back({&it,0.f});
                ++stats_.lod_instances[ordinary];
                continue;
            }
            auto& track=tracks_[it.id];
            track.seen=sweep_;
            const auto plan=lod::pick(track.state,dist,lod1_distance_m,lod2_distance_m);
            ++stats_.lod_instances[plan.settled];
            if(!plan.is_blend()||!changed_pair_[plan.near_level]) {
                draws[plan.near_level].push_back({&it,0.f});
                continue;
            }
            const auto extra=lod_triangles_[plan.near_level]+lod_triangles_[plan.far_level]-lod_triangles_[plan.settled];
            if(!capacity.reserve(extra,uint32_t(prims_.size()))) {
                ++stats_.fade_dropped;
                draws[plan.settled].push_back({&it,0.f});
                continue;
            }
            const auto signed_mix=float(plan.far_steps)/float(lod::fade_steps);
            draws[3+plan.near_level].push_back({&it,-signed_mix});
            draws[3+plan.far_level].push_back({&it,signed_mix});
            fades.push_back({&it,plan,extra});
        }
        for(auto it=tracks_.begin();it!=tracks_.end();){
            if(it->second.seen!=sweep_)it=tracks_.erase(it);else ++it;
        }
        // Both sides are preflighted for the entire pool before drawing any
        // masks. Exhaustion and material failure cannot leave half a mesh.
        bool paired=true;
        for(auto& prim:prims_)for(size_t group=3;group<6;++group){
            auto& chunks=prim.chunks[group];
            const size_t count=(draws[group].size()+chunk_capacity_-1)/chunk_capacity_;
            for(size_t i=0;i<count;++i){
                if(i>=chunks.size())chunks.push_back(create_chunk(prim,group));
                if(chunks[i].entity.isNull())paired=false;
            }
        }
        if(!paired){
            for(const auto& f:fades){
                draws[f.plan.settled].push_back({f.item,0.f});
                ++capacity.extra_instances;capacity.extra_triangles+=f.extra;
                capacity.extra_primitives+=uint32_t(prims_.size());
            }
            for(size_t i=3;i<6;++i)draws[i].clear();
            stats_.fade_dropped+=fades.size();
        } else {
            stats_.fading=fades.size();
            if(!fades.empty())stats_.min_far_steps=lod::fade_steps;
            for(const auto& f:fades){
                stats_.min_far_steps=std::min(stats_.min_far_steps,f.plan.far_steps);
                stats_.max_far_steps=std::max(stats_.max_far_steps,f.plan.far_steps);
            }
        }
        auto& rm = engine_->getRenderableManager();
        for (auto& prim : prims_) {
            for (size_t group = 0; group < 6; ++group) {
                const auto li=group%3;
                auto& chunks = prim.chunks[group];
                const auto& lod_items = draws[group];
                const size_t needed = (lod_items.size() + chunk_capacity_ - 1) / chunk_capacity_;
                if(group>=3){
                    auto& idle=prim.mask_idle[group-3];
                    if(needed)idle=0;
                    else if(!chunks.empty() && ++idle>=120) {
                        for(auto& chunk:chunks)destroy_chunk(chunk);
                        chunks.clear();idle=0;
                    }
                }
                for (size_t ci = 0; ci < needed; ++ci) {
                    if (ci >= chunks.size()) {
                        chunks.push_back(create_chunk(prim, group));
                        if (chunks.back().entity.isNull()) continue;
                    }
                    auto& chunk = chunks[ci];
                    if (chunk.entity.isNull()) continue;
                    const size_t start = ci * chunk_capacity_;
                    const size_t count = std::min(chunk_capacity_, lod_items.size() - start);
                    std::array<mat4f, 64> mats{};
                    std::array<float4, 64> tints{};
                    tints.fill(float4{1, 1, 1, 1});
                    float3 bmin{std::numeric_limits<float>::max()}, bmax{std::numeric_limits<float>::lowest()};
                    const auto& g = prim.lods[li];
                    for (size_t k = 0; k < count; ++k) {
                        const Draw& draw=lod_items[start+k];
                        const Item& it = *draw.item;
                        mats[k] = it.world;
                        if (k < tints.size()) {
                            tints[k] = it.tint;
                            if(group>=3)tints[k].w=draw.signed_mix;
                        }
                        for (int c = 0; c < 8; ++c) {
                            const float3 corner{
                                (c & 1) ? g.bounds_max.x : g.bounds_min.x,
                                (c & 2) ? g.bounds_max.y : g.bounds_min.y,
                                (c & 4) ? g.bounds_max.z : g.bounds_min.z};
                            const float3 w = (it.world * float4{corner, 1.0f}).xyz;
                            bmin = clamp_min(bmin, w);
                            bmax = clamp_max(bmax, w);
                        }
                    }
                    chunk.ib->setLocalTransforms(mats.data(), count);
                    chunk.mi->setParameter("instanceTint", tints.data(), tints.size());
                    // W4: wind displaces vertices laterally; pad the culling box
                    // so swayed foliage/trunks are not rejected at screen edges.
                    if (wind_.enabled && wind_.amplitude_m > 0.0f) {
                        const float pad = wind_.amplitude_m * (wind_.profile>0?2.0f:1.0f);
                        bmin.x -= pad; bmin.z -= pad; bmax.x += pad; bmax.z += pad;
                        if(wind_.profile>0)bmin.y-=wind_.height_m*.28f;
                    }
                    const auto ri = rm.getInstance(chunk.entity);
                    rm.setAxisAlignedBoundingBox(ri, filament::Box{bmin, bmax});
                    if (chunk.count != count) { rm.setInstanceCount(ri, count); chunk.count = count; }
                    ++stats_.batches;
                    stats_.instances += count;
                    // A draw submits this primitive, not every primitive of the asset.
                    stats_.visible_triangles += uint64_t(count) * (g.ib->getIndexCount() / 3u);
                }
                for (size_t ci = needed; ci < chunks.size(); ++ci) {
                    auto& chunk = chunks[ci];
                    if (chunk.entity.isNull()) continue;
                    if (chunk.count != 0) {
                        rm.setInstanceCount(rm.getInstance(chunk.entity), 0);
                        chunk.count = 0;
                    }
                }
            }
        }
    }

    const Stats& stats() const { return stats_; }
    template<class Visit> void for_each_active_renderable(Visit&& visit) const {
        for(const auto& prim:prims_)
            for(const auto& variant:prim.chunks)
                for(const auto& chunk:variant)
                    if(chunk.count && !chunk.entity.isNull())visit(chunk.entity);
    }

    // W4: deterministic world-space wind parameters, reapplied to every chunk
    // material instance (existing chunks now, new chunks via create_chunk).
    void set_wind(bool enabled, float dir_x, float dir_z, float amplitude_m,
                  float height_m, float ground_y_m, float gust, float time_s, int profile=0,
                  std::array<float4,3> press={}) {
        foot_press_=press;
        const bool reflag=wind_.profile!=profile;
        wind_.profile=profile;
        float len = std::sqrt(dir_x * dir_x + dir_z * dir_z);
        if (len < 1e-5f) { dir_x = 0.0f; dir_z = 1.0f; len = 1.0f; }
        wind_.enabled = enabled;
        wind_.dir_x = dir_x / len;
        wind_.dir_z = dir_z / len;
        wind_.amplitude_m = amplitude_m;
        wind_.height_m = height_m;
        wind_.ground_y_m = ground_y_m;
        wind_.gust = gust;
        wind_.time_s = time_s;
        for (auto& prim : prims_)
            for (auto& lod : prim.chunks)
                for (auto& chunk : lod) {
                    if (chunk.mi) apply_wind(chunk.mi);
                    if(reflag && !chunk.entity.isNull()){
                        auto& rm=engine_->getRenderableManager();
                        rm.setCastShadows(rm.getInstance(chunk.entity),wind_.profile>0);
                    }
                }
    }

private:
    struct WindState {
        bool enabled = false;
        int profile=0;
        float dir_x = 0.70710678f, dir_z = 0.70710678f;
        float amplitude_m = 0.0f, height_m = 2.0f, ground_y_m = 0.0f, gust = 0.35f, time_s = 0.0f;
    };
    std::array<float4,3> foot_press_{};
    void apply_wind(filament::MaterialInstance* mi) const {
        if (!mi) return;
        mi->setParameter("windDirAmp", float4{wind_.dir_x, 0.0f, wind_.dir_z, wind_.amplitude_m});
        mi->setParameter("windShape", float4{wind_.height_m, wind_.ground_y_m,
                                             wind_.enabled ? 1.0f : 0.0f, wind_.gust});
        mi->setParameter("windClock", float4{wind_.time_s, float(wind_.profile), 0.0f, 0.0f});
        mi->setParameter("footPress0",foot_press_[0]);
        mi->setParameter("footPress1",foot_press_[1]);
        mi->setParameter("footPress2",foot_press_[2]);
    }
    struct LodGpu {
        filament::VertexBuffer* vb = nullptr;
        filament::IndexBuffer* ib = nullptr;
        float3 bounds_min{}, bounds_max{};
    };
    struct Chunk {
        utils::Entity entity{};
        filament::InstanceBuffer* ib = nullptr;
        filament::MaterialInstance* mi = nullptr;
        size_t count = 0;
    };
    struct PrimGpu {
        float4 base_color{1, 1, 1, 1};
        std::array<LodGpu, 3> lods;
        std::array<std::vector<Chunk>, 6> chunks;
        std::array<uint8_t,3> mask_idle{};
    };

    void destroy_chunk(Chunk& chunk) {
        auto& em=utils::EntityManager::get();
        if(!chunk.entity.isNull()&&em.isAlive(chunk.entity)){
            if(scene_)scene_->remove(chunk.entity);
            engine_->destroy(chunk.entity);
            em.destroy(chunk.entity);
        }
        if(chunk.mi)engine_->destroy(chunk.mi);
        if(chunk.ib)engine_->destroy(chunk.ib);
        chunk={};
    }
    Chunk create_chunk(PrimGpu& prim, size_t group) {
        Chunk chunk;
        auto* mat=group<3?material_:masked_;
        if(!mat)return chunk;
        auto& g = prim.lods[group%3];
        std::array<mat4f, 64> identity{};
        for (auto& m : identity) { m = mat4f{}; m[0][0] = m[1][1] = m[2][2] = m[3][3] = 1.0f; }
        chunk.ib = filament::InstanceBuffer::Builder(chunk_capacity_)
            .localTransforms(identity.data()).build(*engine_);
        chunk.mi = mat->createInstance(group<3?"scene_batch":"scene_batch_lod_coverage");
        if (!chunk.ib || !chunk.mi) return chunk;
        chunk.mi->setParameter("baseColorFactor", prim.base_color);
        chunk.mi->setParameter("lightDir", light_dir_);
        chunk.mi->setParameter("keyColor", key_color_);
        chunk.mi->setParameter("shadowTint", shadow_tint_);
        chunk.mi->setParameter("rimColor", rim_color_);
        std::array<float4, 64> tints{};
        tints.fill(float4{1, 1, 1, 1});
        chunk.mi->setParameter("instanceTint", tints.data(), tints.size());
        apply_wind(chunk.mi);
        chunk.entity = utils::EntityManager::get().create();
        const filament::Box initial{{0, 0, 0}, {1, 1, 1}};
        const auto result = filament::RenderableManager::Builder(1)
            .boundingBox(initial)
            .material(0, chunk.mi)
            .geometry(0, filament::RenderableManager::PrimitiveType::TRIANGLES, g.vb, g.ib)
            .instances(chunk_capacity_, chunk.ib)
            .culling(true)
            .castShadows(wind_.profile>0)
            .build(*engine_, chunk.entity);
        if (result != filament::RenderableManager::Builder::Success) {
            utils::EntityManager::get().destroy(chunk.entity);
            chunk.entity = {};
            return chunk;
        }
        auto& rm = engine_->getRenderableManager();
        auto& tm = engine_->getTransformManager();
        tm.setTransform(tm.getInstance(chunk.entity), mat4f{});
        rm.setInstanceCount(rm.getInstance(chunk.entity), 0);
        chunk.count = 0;
        scene_->addEntity(chunk.entity);
        return chunk;
    }

    filament::Engine* engine_ = nullptr;
    filament::Scene* scene_ = nullptr;
    filament::Material* material_ = nullptr;
    filament::Material* masked_ = nullptr;
    struct Track { lod::State state; uint64_t seen{}; };
    std::unordered_map<uint32_t,Track> tracks_;
    uint64_t sweep_=0;
    std::array<uint64_t,3> lod_triangles_{};
    std::array<bool,2> changed_pair_{};
    float3 light_dir_{0.48f, 0.72f, 0.55f}, key_color_{1, 1, 1};
    float3 shadow_tint_{0.66f, 0.60f, 0.74f}, rim_color_{0.28f, 0.34f, 0.52f};
    size_t chunk_capacity_ = 64;
    std::vector<PrimGpu> prims_;
    WindState wind_;
    Stats stats_{};
};

} // namespace desktop::scenebatch