#include "island.hpp"

#include <cmath>
#include <numbers>

namespace sample {
using namespace filament::math;

std::vector<Vertex> makeIsland() {
    std::vector<Vertex> mesh;
    auto face = [&](float3 a, float3 b, float3 c, unsigned rgb) {
        const float3 normal = normalize(cross(b - a, c - a));
        const float light = 0.64f + 0.36f * dot(normal, float3{-0.48f, 0.8f, 0.36f});
        const float3 color = float3{float(rgb >> 16), float(rgb >> 8 & 255), float(rgb & 255)}
                * (light / 255.0f);
        mesh.insert(mesh.end(), {{a, color}, {b, color}, {c, color}});
    };
    // Tapered rings, capped on top. Angles run from +Z towards +X.
    auto ring = [&](float x, float z, float y, float top, float r, float tip,
                    unsigned color, int sides = 12) {
        auto point = [&](int i) {
            const float angle = i * 2 * std::numbers::pi_v<float> / sides;
            return float3{std::sin(angle), 0, std::cos(angle)};
        };
        const float3 base{x, y, z}, cap{x, top, z};
        for (int i = 0; i < sides; ++i) {
            const auto a = base + r * point(i), b = base + r * point(i + 1);
            const auto c = cap + tip * point(i + 1), d = cap + tip * point(i);
            face(a, b, c, color);
            if (tip > 0) {
                face(a, c, d, color);
                face(cap, d, c, color);
            }
        }
    };
    constexpr unsigned navy = 0x364969, red = 0xff5543, ivory = 0xfff3d7;
    ring(0, 0, -1.94f, -1.67f, 2.24f, 2.4f, 0x1772aa, 32);
    ring(0, 0, -1.67f, -1.58f, 2.4f, 2.4f, 0x38cddb, 32);
    for (float3 p : {float3{0.12f, 1.83f, 0.32f}, {0.43f, 2.02f, 0.18f},
                     {-1.59f, 1.09f, 0.16f}, {1.72f, 0.5f, 0.24f},
                     {1.55f, 1.36f, 0.12f}, {-0.46f, -2.1f, 0.22f}}) {
        const float3 center{p.x, -1.57f, p.y};
        const float3 u{p.z, 0, -0.35f * p.z}, v{0, 0, 0.044f};
        face(center - u, center + v, center + u, 0xbefff5);
        face(center - u, center + u, center - v, 0xbefff5);
    }
    ring(-0.25f, -0.2f, -1.57f, -1.55f, 1.7f, 1.7f, 0x98eee4);
    ring(-0.25f, -0.2f, -1.55f, -1.13f, 1.6f, 1.29f, 0x78859a);
    ring(-0.25f, -0.2f, -1.13f, -1.04f, 1.31f, 1.25f, 0xa6ce69);
    for (float3 p : {float3{-1.18f, 1.18f, 0.26f}, {-0.76f, 1.42f, 0.16f},
                     {1.32f, -0.81f, 0.33f}, {1.71f, -0.58f, 0.18f}}) {
        ring(p.x, p.y, -1.58f, -1.58f + p.z, p.z, p.z * 0.54f, 0x8399ad, 6);
    }
    for (float3 p : {float3{-1.12f, -0.18f, 0.93f}, {-0.93f, 0.39f, 0.62f},
                     {0.45f, -0.87f, 0.72f}}) {
        ring(p.x, p.y, -1.04f, -0.78f, 0.06f, 0.06f, 0x905d40, 6);
        ring(p.x, p.y, -0.9f, -0.9f + p.z, 0.36f * p.z, 0, 0x188878, 8);
        ring(p.x, p.y, -0.9f + p.z * 0.34f, -0.8f + p.z, 0.29f * p.z, 0, 0x42c28b, 8);
    }
    // Lighthouse and gallery.
    ring(0, 0, -1.04f, -0.87f, 0.61f, 0.60f, navy);
    for (int i = 0; i < 5; ++i) {
        const float y = -0.87f + i * 0.43f, r = 0.55f - i * 0.04f;
        ring(0, 0, y, y + 0.43f, r, r - 0.04f, i % 2 ? red : ivory);
    }
    ring(0, 0.49f, -0.87f, -0.36f, 0.13f, 0.13f, navy, 8);
    ring(0, 0.43f, 0.09f, 0.32f, 0.074f, 0.074f, navy, 8);
    ring(0, 0.35f, 0.96f, 1.17f, 0.065f, 0.065f, navy, 8);
    ring(0, 0, 1.28f, 1.43f, 0.42f, 0.59f, navy);
    ring(0, 0, 1.43f, 1.5f, 0.59f, 0.59f, red);
    ring(0, 0, 1.5f, 1.94f, 0.34f, 0.34f, 0xffcf52);
    for (int i = 0; i < 8; ++i) {
        const float a = i * std::numbers::pi_v<float> / 4;
        ring(0.35f * std::sin(a), 0.35f * std::cos(a), 1.5f, 1.95f, 0.028f, 0.028f, navy, 5);
    }
    ring(0, 0, 1.94f, 2.0f, 0.49f, 0.49f, navy);
    ring(0, 0, 2.0f, 2.32f, 0.5f, 0.065f, red);
    ring(0, 0, 2.32f, 2.48f, 0.055f, 0, navy);
    // Sailboat.
    ring(1.16f, 1.09f, -1.58f, -1.43f, 0.19f, 0.29f, red, 7);
    ring(1.16f, 1.09f, -1.43f, -0.64f, 0.018f, 0.018f, navy, 5);
    face({0.84f,-1.35f,1.09f}, {1.13f,-1.35f,1.09f}, {1.13f,-0.67f,1.09f}, ivory);
    face({1.19f,-1.35f,1.09f}, {1.49f,-1.35f,1.09f}, {1.19f,-0.86f,1.09f}, 0xffbe42);
    return mesh;
}

} // namespace sample
