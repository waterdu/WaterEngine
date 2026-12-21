#include "waterengine/animation/anim_player.hpp"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <string>
#include <vector>

namespace {

std::atomic<bool> g_count_allocs{false};
std::atomic<std::size_t> g_alloc_count{0};

} // namespace

void* operator new(std::size_t size) {
    if (g_count_allocs.load(std::memory_order_relaxed)) {
        g_alloc_count.fetch_add(1, std::memory_order_relaxed);
    }
    if (void* p = std::malloc(size == 0 ? 1 : size)) return p;
    throw std::bad_alloc();
}

void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace waterengine::animation;

bool near(float a, float b, float eps = 1e-5f) { return std::fabs(a - b) <= eps; }

std::vector<Bone> make_two_bone_rig() {
    Bone root{-1, LocalPose{{0.0f, 0.0f, 0.0f}, {0, 0, 0, 1}, {1, 1, 1}}};
    Bone child{0, LocalPose{{1.0f, 0.0f, 0.0f}, {0, 0, 0, 1}, {1, 1, 1}}};
    return {root, child};
}

AnimClip make_clip(const std::string& name, float root_x_end, float child_y_end, double duration) {
    auto bones = make_two_bone_rig();
    std::vector<BoneTracks> tracks(2);
    tracks[0].translation.keys = {{0.0, {0.0f, 0.0f, 0.0f}}, {duration, {root_x_end, 0.0f, 0.0f}}};
    tracks[1].translation.keys = {{0.0, {1.0f, 0.0f, 0.0f}}, {duration, {1.0f, child_y_end, 0.0f}}};
    auto skel = Skeleton::create(bones, duration, std::move(tracks));
    return AnimClip{name, std::move(*skel), duration, Playback::Loop};
}

bool test_basic_and_rollback() {
    auto bones = make_two_bone_rig();
    std::vector<AnimClip> clips;
    clips.push_back(make_clip("idle", 2.0f, 0.0f, 1.0));
    clips.push_back(make_clip("attack", 0.0f, 4.0f, 1.0));

    auto player = AnimPlayer::create(bones, std::move(clips));
    if (!player || player->bone_count() != 2 || player->clip_count() != 2) return false;

    std::vector<LocalPose> local_a(2), local_b(2);
    std::vector<Affine3x4> model_a(2), model_b(2);

    // Deterministic tick sampling and rollback jump back to earlier tick must match identically.
    AnimQuery q30{0, ticks_to_seconds(30, 60), Playback::Hold};
    AnimQuery q60{0, ticks_to_seconds(60, 60), Playback::Hold};
    if (!player->evaluate(q30, local_a, model_a)) return false;
    if (!near(model_a[0].m[0][3], 1.0f) || !near(model_a[1].m[0][3], 2.0f)) return false;

    if (!player->evaluate(q60, local_b, model_b)) return false;
    if (!near(model_b[0].m[0][3], 2.0f)) return false;

    // Jump backwards (rollback) to tick 30 -> identical result.
    if (!player->evaluate(q30, local_b, model_b)) return false;
    for (int i = 0; i < 2; ++i) {
        if (!near(local_a[i].translation.x, local_b[i].translation.x) ||
            !near(model_a[i].m[0][3], model_b[i].m[0][3])) return false;
    }
    return true;
}

bool test_crossfade_and_weights() {
    auto bones = make_two_bone_rig();
    std::vector<AnimClip> clips;
    clips.push_back(make_clip("idle", 2.0f, 0.0f, 1.0));   // at t=1: root.x=2, child.y=0
    clips.push_back(make_clip("attack", 0.0f, 4.0f, 1.0)); // at t=1: root.x=0, child.y=4
    clips.back().morph_tracks.push_back({1,Interpolation::Linear,{0.f,1.f},{0.f,1.f,1.f,0.f}});

    auto player = AnimPlayer::create(bones, std::move(clips));
    if (!player) return false;

    std::vector<LocalPose> local(2);
    std::vector<Affine3x4> model(2);

    // Uniform 50% cross-fade: root.x=1.0, child.y=2.0 -> child model pos=(2.0, 2.0, 0.0).
    AnimQuery q{};
    q.current_clip = 1;
    q.current_seconds = 1.0;
    q.current_playback = Playback::Hold;
    q.blending = true;
    q.previous_clip = 0;
    q.previous_seconds = 1.0;
    q.previous_playback = Playback::Hold;
    q.blend_alpha = 0.5f;
    const float defaults[]{0.f,1.f};
    float face[2]{};
    if (!player->evaluate_morph(q,1,defaults,face) || face[0]!=.5f || face[1]!=.5f) return false;
    auto loop=q;
    loop.current_playback=Playback::Loop;
    loop.current_seconds=1.5;
    if (!player->evaluate_morph(loop,1,defaults,face) || face[0]!=.25f || face[1]!=.75f) return false;

    if (!player->evaluate(q, local, model)) return false;
    if (!near(model[0].m[0][3], 1.0f) || !near(model[1].m[0][3], 2.0f) || !near(model[1].m[1][3], 2.0f)) {
        return false;
    }

    // Upper-body mask: root weight=0 (stays in idle root.x=2), child weight=1 (full attack child.y=4).
    const float weights[2] = {0.0f, 1.0f};
    q.blend_alpha = 1.0f;
    q.bone_weights = weights;
    if (!player->evaluate(q, local, model)) return false;
    if (!near(model[0].m[0][3], 2.0f) || !near(model[1].m[0][3], 3.0f) || !near(model[1].m[1][3], 4.0f)) {
        return false;
    }

    // Direct skin matrix evaluation matches identity inverse_bind.
    const Affine3x4 ibm[2]{};
    float mat4[32]{};
    if (!player->evaluate_skin_mat4(q, ibm, mat4)) return false;
    if (!near(mat4[12], 2.0f) || !near(mat4[16 + 12], 3.0f) || !near(mat4[16 + 13], 4.0f)) {
        return false;
    }
    return true;
}

bool test_invalid_queries() {
    auto bones = make_two_bone_rig();
    std::vector<AnimClip> empty_clips;
    if (AnimPlayer::create(bones, std::move(empty_clips)).has_value()) return false;

    std::vector<AnimClip> clips;
    clips.push_back(make_clip("idle", 1.0f, 0.0f, 1.0));
    auto player = AnimPlayer::create(bones, std::move(clips));
    if (!player) return false;

    std::vector<LocalPose> local(2);
    std::vector<Affine3x4> model(2);
    local[0].translation.x = 42.0f;

    // Out-of-range clip, invalid alpha, wrong weight count, short output buffer.
    if (player->evaluate(AnimQuery{9, 0.0, Playback::Hold}, local, model)) return false;
    AnimQuery bad_alpha{0, 0.0, Playback::Hold, true, 0, 0.0, Playback::Hold, 1.5f, {}};
    if (player->evaluate(bad_alpha, local, model)) return false;
    const float bad_w[1] = {0.5f};
    AnimQuery bad_weights{0, 0.0, Playback::Hold, true, 0, 0.0, Playback::Hold, 0.5f, bad_w};
    if (player->evaluate(bad_weights, local, model)) return false;
    if (player->evaluate(AnimQuery{0, 0.0, Playback::Hold}, std::span<LocalPose>(local).first(1), model)) return false;

    // Caller buffer must remain untouched on validation failure.
    if (!near(local[0].translation.x, 42.0f)) return false;
    return true;
}

bool test_allocations() {
    constexpr std::size_t kBones = 256;
    std::vector<Bone> bones(kBones);
    for (std::size_t i = 0; i < kBones; ++i) {
        bones[i].parent = (i == 0) ? -1 : static_cast<int>(i - 1);
        bones[i].bind_pose.translation = {0.01f, 0.0f, 0.0f};
    }

    auto make_chain_clip = [&](const std::string& name, float dx) {
        std::vector<BoneTracks> tracks(kBones);
        tracks[0].translation.keys = {{0.0, {0.0f, 0.0f, 0.0f}}, {1.0, {dx, 0.0f, 0.0f}}};
        auto skel = Skeleton::create(bones, 1.0, std::move(tracks));
        return AnimClip{name, std::move(*skel), 1.0, Playback::Loop};
    };

    std::vector<AnimClip> clips;
    clips.push_back(make_chain_clip("a", 1.0f));
    clips.push_back(make_chain_clip("b", 2.0f));
    auto player = AnimPlayer::create(bones, std::move(clips));
    if (!player) return false;

    std::vector<Affine3x4> ibm(kBones);
    std::vector<float> mat4(kBones * 16);

    g_alloc_count.store(0, std::memory_order_relaxed);
    g_count_allocs.store(true, std::memory_order_relaxed);
    double checksum = 0.0;
    for (std::uint32_t f = 0; f < 2000; ++f) {
        AnimQuery q{};
        q.current_clip = 1;
        q.current_seconds = ticks_to_seconds(f % 60u, 60u);
        q.blending = true;
        q.previous_clip = 0;
        q.previous_seconds = ticks_to_seconds((f + 15u) % 60u, 60u);
        q.blend_alpha = static_cast<float>(f % 100u) / 100.0f;
        if (!player->evaluate_skin_mat4(q, ibm, mat4)) {
            g_count_allocs.store(false, std::memory_order_relaxed);
            return false;
        }
        checksum += mat4[(kBones - 1) * 16 + 12];
    }
    g_count_allocs.store(false, std::memory_order_relaxed);
    const std::size_t allocs = g_alloc_count.load(std::memory_order_relaxed);
    std::cout << "animation.anim_player.allocations: bones=" << kBones
              << " frames=2000 allocations=" << allocs << " checksum=" << checksum << "\n";
    return allocs == 0 && std::isfinite(checksum);
}

} // namespace

int main(int argc, char** argv) {
    const std::string suite = (argc >= 2) ? argv[1] : "all";
    bool ok = true;
    if (suite == "basic" || suite == "all") ok &= test_basic_and_rollback();
    if (suite == "blend" || suite == "all") ok &= test_crossfade_and_weights();
    if (suite == "invalid" || suite == "all") ok &= test_invalid_queries();
    if (suite == "allocations" || suite == "all") ok &= test_allocations();
    return ok ? 0 : 1;
}
