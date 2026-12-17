#include "waterengine/move.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

using namespace waterengine::move;

namespace {
void check(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}

template<class F> void rejects(F operation) {
    try { operation(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("accepted invalid data");
}

void save(const std::string& path, const Bytes& bytes) {
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    stream.close();
    check(stream.good(), "write " + path);
}

Replay load(const std::string& path) {
    std::ifstream stream(path, std::ios::binary);
    check(stream.good(), "read " + path);
    Bytes bytes(std::istreambuf_iterator<char>{stream}, {});
    return decode(bytes);
}

void boundaries() {
    State s;
    Config c;
    auto seed = s.rng;
    check(draw(seed) == 270369 && draw(seed) == 67634689, "rng");
    seed = 0;
    rejects([&]{ draw(seed); });
    check(digest(Bytes{97}) == 0xaf63dc4c8601ec8cull, "FNV");
    Inputs in{{{-64,64,0,7,7},{127,-127}}};
    s.players[1].x = c.max_x - 100;
    auto next = step(c, s, in);
    check(next.players[0].x == -252 && next.players[0].z == 252 &&
          next.players[1].vx == 100 && next.players[1].x == c.max_x &&
          next.players[1].z == -500, "axes and clamp");
    check(next.players[0].buffer && next.players[0].buffer->bit == 2 &&
          snapshot(c,next).size() == 186, "tap priority");
    for (int i=0; i<7; ++i) next = step(c, next, {});
    check(next.players[0].buffer && next.players[0].buffer->age == 8 &&
          !step(c,next,{}).players[0].buffer, "buffer age");
    auto single = encode(record(c,s,std::span(&in,1)));
    check(single.size() == 315 && single[283] == 0xc0 &&
          snapshot(c,s).size() == 182 && events(1,0).size() == 24, "wire sizes");
    for (int i : {0,4,16,22,38,93,275,279,285}) {
        auto bad = single;
        bad[i] ^= 1;
        rejects([&]{ decode(bad); });
    }
    single.pop_back();
    rejects([&]{ decode(single); });
    in[1].x = -128;
    rejects([&]{ step(c,s,in); });
    in[1] = {0,0,1};
    rejects([&]{ step(c,s,in); });
    check(s.tick == 0 && s.players[0].x == 0, "atomic failure");
    s.tick = last_tick;
    try { step(c,s,{}); }
    catch (const std::overflow_error&) { return; }
    throw std::runtime_error("tick wrapped");
}

void exercise(unsigned count) {
    boundaries();
    Config c;
    State start;
    start.match = 42;
    start.rng = 1234567;
    start.players[0].x = -3000;
    start.players[1].x = 3000;
    start.players[1].facing = -1;
    std::vector<Inputs> inputs(count);
    for (unsigned t=0; t<count; ++t) {
        auto& [a,b] = inputs[t];
        a.x = t % 400 < 200 ? 127 : -127;
        a.z = int8_t(int(t%255)-127);
        b.x = t % 80 < 40 ? -64 : 64;
        b.z = -a.x;
        if (t%20 == 0) a.pressed = a.released = 1;
        b.held = t%30 < 10 ? 2 : 0;
        b.pressed = t%30 == 0 ? 2 : 0;
        b.released = t%30 == 10 ? 2 : 0;
    }
    const auto path = "move-" + std::to_string(count);
    const auto first = record(c,start,inputs);
    const auto bytes = encode(first);
    if (count == 600)
        check(first.frames.back().state_digest == 7878579135950589274ull &&
              first.frames.back().event_digest == 5778507353741019321ull, "600 tick v1 baseline");
    else
        check(first.frames.back().state_digest == 4694117683883420707ull &&
              first.frames.back().event_digest == 17342430704607074306ull, "10000 tick v1 baseline");
    check(bytes == encode(record(c,start,inputs)), "repeat differs");
    save(path+".werp",bytes);
    const auto read = load(path+".werp");
    check(encode(read) == bytes, "roundtrip");
    const auto result = play(read, &first);
    check(result.difference.empty(),result.difference);
    check(result.state.tick == count && result.state.rng == start.rng, "tick/rng");
    std::cout << count << " ticks, repeat and playback OK, bytes=" << bytes.size()
              << " final S=" << first.frames.back().state_digest
              << " E=" << first.frames.back().event_digest << '\n';

    // Change only P1.x in a single serialized frame, retaining original hashes.
    auto bad = bytes;
    bad[279 + 317*36 + 4 + 8] = 0;
    save(path+"-changed.werp",bad);
    const auto changed = load(path+"-changed.werp");
    check(play(changed).difference.find("S[318]") != std::string::npos, "state digest missed edit");
    const auto report = play(changed,&read).difference;
    check(report.find("t=317 H=(1,1) input.x expected=64 actual=0") != std::string::npos &&
          report.find("t=315 ") != std::string::npos && report.find("t=316 ") != std::string::npos,
          "first difference: " + report);
    std::cout << "expected difference: " << report << '\n';
    bad = bytes;
    bad.back() ^= 1;
    check(play(decode(bad)).difference.find("E[") != std::string::npos, "event digest missed edit");
}
} // namespace

int main(int argc, char** argv) try {
    if (argc == 3) {
        const auto original = load(argv[1]);
        const auto result = play(load(argv[2]),&original);
        if (!result.difference.empty()) {
            std::cerr << result.difference << '\n';
            return 1;
        }
        std::cout << "verified ticks=" << result.state.tick << '\n';
    } else if (argc == 2 && (std::string(argv[1])=="600" || std::string(argv[1])=="10000")) {
        exercise(std::stoul(argv[1]));
    } else {
        throw std::invalid_argument("expected 600, 10000 or original.werp candidate.werp");
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 2;
}
