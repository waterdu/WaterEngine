#include "scene_batch.hpp"
#include "glb_limits.hpp"
static_assert(desktop::valid_glb_size(134217728));
static_assert(!desktop::valid_glb_size(134217729));

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace desktop {
using namespace filament::math;
short4 packNormalAsTangent(float3 n) {
    n = normalize(n);
    const float3 up = std::abs(n.y) < 0.99f ? float3{0, 1, 0} : float3{1, 0, 0};
    const float3 t = normalize(cross(up, n));
    const float3 b = cross(n, t);
    const mat3f tbn(t, b, n);
    return packSnorm16(tbn.toQuaternion().xyzw);
}
} // namespace desktop

namespace {
void append_u32(std::vector<uint8_t>& out, uint32_t v) {
    const size_t at = out.size();
    out.resize(at + 4);
    std::memcpy(out.data() + at, &v, 4);
}
void append_chunk(std::vector<uint8_t>& out, uint32_t type, const void* data, size_t size, uint8_t pad = 0) {
    const size_t header = out.size();
    append_u32(out, uint32_t(size));
    append_u32(out, type);
    const auto* bytes = static_cast<const uint8_t*>(data);
    out.insert(out.end(), bytes, bytes + size);
    while (out.size() % 4) out.push_back(pad);
    const uint32_t padded = uint32_t(out.size() - header - 8);
    std::memcpy(out.data() + header, &padded, 4);
}

// Flat n*n vertex grid triangulated into 2*(n-1)^2 triangles.
std::vector<uint8_t> make_grid_glb(int n) {
    const size_t vcount = size_t(n) * size_t(n);
    const size_t icount = size_t(2) * size_t(n - 1) * size_t(n - 1) * 3;
    std::vector<float> pos(vcount * 3), nrm(vcount * 3);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const size_t i = size_t(y) * size_t(n) + size_t(x);
            pos[i * 3 + 0] = float(x) / float(n - 1) - 0.5f;
            pos[i * 3 + 1] = 0.0f;
            pos[i * 3 + 2] = float(y) / float(n - 1) - 0.5f;
            nrm[i * 3 + 0] = 0.0f;
            nrm[i * 3 + 1] = 1.0f;
            nrm[i * 3 + 2] = 0.0f;
        }
    std::vector<uint32_t> idx;
    idx.reserve(icount);
    for (int y = 0; y + 1 < n; ++y)
        for (int x = 0; x + 1 < n; ++x) {
            const uint32_t a = uint32_t(y * n + x), b = a + 1, c = a + uint32_t(n), d = c + 1;
            idx.push_back(a); idx.push_back(c); idx.push_back(b);
            idx.push_back(b); idx.push_back(c); idx.push_back(d);
        }
    const size_t pos_bytes = pos.size() * 4, nrm_bytes = nrm.size() * 4, idx_bytes = idx.size() * 4;
    const size_t idx_off = pos_bytes + nrm_bytes;
    const size_t bin_len = idx_off + idx_bytes;
    const std::string json =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"indices\":2,\"material\":0}]}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.8,0.6,0.4,1.0]}}],"
        "\"buffers\":[{\"byteLength\":" + std::to_string(bin_len) + "}],"
        "\"bufferViews\":["
        "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":" + std::to_string(pos_bytes) + "},"
        "{\"buffer\":0,\"byteOffset\":" + std::to_string(pos_bytes) + ",\"byteLength\":" + std::to_string(nrm_bytes) + "},"
        "{\"buffer\":0,\"byteOffset\":" + std::to_string(idx_off) + ",\"byteLength\":" + std::to_string(idx_bytes) + "}],"
        "\"accessors\":["
        "{\"bufferView\":0,\"componentType\":5126,\"count\":" + std::to_string(vcount) +
        ",\"type\":\"VEC3\",\"min\":[-0.5,0,-0.5],\"max\":[0.5,0,0.5]},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":" + std::to_string(vcount) + ",\"type\":\"VEC3\"},"
        "{\"bufferView\":2,\"componentType\":5125,\"count\":" + std::to_string(icount) + ",\"type\":\"SCALAR\"}]}";
    std::vector<uint8_t> bin;
    bin.reserve(bin_len);
    const auto append_raw = [&](const void* p, size_t nbytes) {
        const auto* b = static_cast<const uint8_t*>(p);
        bin.insert(bin.end(), b, b + nbytes);
    };
    append_raw(pos.data(), pos_bytes);
    append_raw(nrm.data(), nrm_bytes);
    append_raw(idx.data(), idx_bytes);
    assert(bin.size() == bin_len);
    std::vector<uint8_t> glb;
    append_u32(glb, 0x46546C67u);
    append_u32(glb, 2);
    append_u32(glb, 0); // patched below
    append_chunk(glb, 0x4E4F534Au, json.data(), json.size(), ' ');
    append_chunk(glb, 0x004E4942u, bin.data(), bin.size());
    const uint32_t total = uint32_t(glb.size());
    std::memcpy(glb.data() + 8, &total, 4);
    return glb;
}
} // namespace

int main() {
    using namespace desktop::scenebatch;
    const int n = 252;
    const uint64_t lod0_tris = uint64_t(2) * uint64_t(n - 1) * uint64_t(n - 1);
    auto glb = make_grid_glb(n);
    const auto asset = parse_asset(glb);
    if (!asset.batchable) { std::cerr << "not batchable: " << asset.reason << '\n'; return 1; }
    if (asset.primitives.size() != 1) return 2;
    const auto& p = asset.primitives[0];
    if (p.lods[0].triangle_count() != lod0_tris) return 3;
    if (p.lods[1].triangle_count() == 0 || p.lods[1].triangle_count() >= p.lods[0].triangle_count()) return 4;
    if (p.lods[2].triangle_count() == 0 || p.lods[2].triangle_count() >= p.lods[1].triangle_count()) return 5;
    if (PoolRenderer::asset_triangles(asset) != lod0_tris) return 6;
    // Stress-scale accounting: 48 instances of a 126,002-triangle asset exceed 6M resident triangles;
    // choosing LOD0 for 10 and LOD2 for 38 leaves 1.26M visible triangles inside the 1M..2M target band.
    const uint64_t instances = 48, near_lod0 = 10;
    const uint64_t resident = instances * lod0_tris;
    const uint64_t visible = near_lod0 * uint64_t(p.lods[0].triangle_count()) +
                             (instances - near_lod0) * uint64_t(p.lods[2].triangle_count());
    if (resident < 6000000ull) return 7;
    if (visible < 1000000ull || visible > 2000000ull) return 8;
    // Negative: truncated GLB is rejected without throwing.
    auto bad = glb;
    bad.resize(12);
    const auto rejected = parse_asset(bad);
    if (rejected.batchable) return 9;
    std::cout << "SCENE_BATCH_LOD_OK lod0_tris=" << p.lods[0].triangle_count()
              << " lod1_tris=" << p.lods[1].triangle_count()
              << " lod2_tris=" << p.lods[2].triangle_count()
              << " resident_6m=" << resident << " visible_1to2m=" << visible << '\n';
    return 0;
}
