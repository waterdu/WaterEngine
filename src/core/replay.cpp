#include "waterengine/move.hpp"

#include <stdexcept>
#include <sstream>
#include <utility>
#include <string_view>

namespace waterengine::move {
uint64_t digest(std::span<const uint8_t> bytes) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (auto byte : bytes) h = (h ^ byte) * 0x100000001b3ull;
    return h;
}

namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::invalid_argument(message);
}

// SIM v1. Constants are emitted on write and checked on read.
struct Writer {
    Bytes bytes;
    template<class T> void field(T value) {
        for (unsigned i = 0; i < sizeof(T); ++i)
            bytes.push_back(uint8_t(uint64_t(value) >> (8*i)));
    }
    template<class T> void fixed(T value) { field(value); }
};
struct Reader {
    std::span<const uint8_t> bytes;
    template<class T> void field(T& value) {
        require(bytes.size() >= sizeof(T), "truncated replay");
        uint64_t raw{};
        for (unsigned i = 0; i < sizeof(T); ++i) raw |= uint64_t(bytes[i]) << (8*i);
        value = static_cast<T>(raw);
        bytes = bytes.subspan(sizeof(T));
    }
    template<class T> void fixed(T expected) {
        T value;
        field(value);
        require(value == expected, "invalid magic, version or Move invariant");
    }
};

void header(auto& a, std::string_view magic, unsigned versions) {
    for (char c : magic) a.fixed(uint8_t(c));
    for (unsigned i = 0; i < versions; ++i) a.fixed(uint16_t{1});
}

void input(auto& a, Input& in) {
    a.field(in.x); a.field(in.z);
    a.field(in.held); a.field(in.pressed); a.field(in.released);
}

void config(auto& a, Config& c) {
    header(a, "WECF", 3);
    a.fixed(hz); a.fixed(uint8_t{1});
    a.field(c.stage); a.fixed(uint16_t{2});
    a.field(c.min_x); a.field(c.max_x); a.field(c.min_z); a.field(c.max_z);
    a.field(c.speed); a.field(c.body_radius); a.field(c.melee_radius); a.field(c.shot_radius);
}

uint64_t config_hash(Config c) {
    Writer w;
    config(w, c);
    return digest(w.bytes);
}

void state(auto& a, uint64_t hash, State& s) {
    header(a, "WESS", 4);
    a.fixed(hash); a.field(s.match); a.field(s.tick); a.field(s.rng);
    a.fixed(uint16_t{2});
    for (auto& p : s.players) {
        a.fixed(uint32_t{1}); a.fixed(uint8_t{1}); // generation, kind
        a.field(p.x); a.field(p.y); a.field(p.z);
        a.field(p.vx); a.fixed(int32_t{0}); a.field(p.vz);
        a.field(p.facing);
        a.field(p.hp); a.field(p.max_hp); a.field(p.mana); a.field(p.max_mana);
        a.field(p.rate); a.field(p.limit);
        a.fixed(uint16_t{0}); a.fixed(uint16_t{0}); // stop, stun
        a.fixed(uint32_t{0}); a.fixed(uint8_t{0}); a.fixed(uint16_t{0}); // seq, action, F
        a.fixed(uint8_t{0}); a.fixed(uint8_t{0}); // issued, confirmed
        input(a, p.previous);
        uint8_t present = p.buffer.has_value();
        a.field(present);
        require(present <= 1, "invalid buffer tag");
        if (present) {
            if (!p.buffer) p.buffer.emplace();
            auto& b = *p.buffer;
            a.field(b.bit); a.field(b.x); a.field(b.z); a.field(b.age);
        }
    }
    a.fixed(uint16_t{0}); // pendingCount
}

void validate_start(const Config& c, const State& s) {
    require(s.tick == 0, "expected S[0]");
    for (const auto& p : s.players) {
        require(p.previous == Input{} && p.vx == 0 && p.vz == 0 && !p.buffer,
                "expected resting Move start");
    }
    // Reuse the same input-independent bounds as step, without committing a tick.
    (void)step(c, s, {});
}

void prefix(auto& a, Config& c, State& s) {
    header(a, "WERP", 6);
    a.fixed(hz);
    auto stage = c.stage;
    auto hash = config_hash(c);
    auto match = s.match;
    auto seed = s.rng;
    a.field(stage); a.field(hash); a.field(match); a.field(seed);
    config(a, c);
    require(stage == c.stage && hash == config_hash(c), "configuration mismatch");
    state(a, hash, s);
    require(match == s.match && seed == s.rng, "match or seed mismatch");
    validate_start(c, s);
}

void frame(auto& a, uint32_t t, Frame& f) {
    a.fixed(t);
    for (auto& in : f.inputs) input(a, in);
    a.field(f.state_digest); a.field(f.event_digest);
}
} // namespace

Bytes snapshot(const Config& c, const State& s) {
    Writer w;
    State copy = s;
    state(w, config_hash(c), copy);
    return std::move(w.bytes);
}

Bytes events(uint64_t match, uint32_t tick) {
    Writer w;
    header(w, "WEEV", 2);
    w.field(match); w.field(tick); w.fixed(uint32_t{0});
    return std::move(w.bytes);
}

Replay record(const Config& c, const State& initial, std::span<const Inputs> inputs) {
    validate_start(c, initial);
    Replay r{c, initial, {}};
    auto s = initial;
    for (const auto& in : inputs) {
        const auto t = s.tick;
        s = step(c, s, in);
        r.frames.push_back({in, digest(snapshot(c, s)), digest(events(s.match, t))});
    }
    return r;
}

Bytes encode(const Replay& replay) {
    Writer w;
    auto c = replay.config;
    auto s = replay.initial;
    prefix(w, c, s);
    require(replay.frames.size() <= last_tick, "too many frames");
    w.field(uint32_t(replay.frames.size()));
    uint32_t t = 0;
    for (auto f : replay.frames) frame(w, t++, f);
    return std::move(w.bytes);
}

Replay decode(std::span<const uint8_t> bytes) {
    Reader reader{bytes};
    Replay r;
    prefix(reader, r.config, r.initial);
    uint32_t count{};
    reader.field(count);
    require(count <= last_tick && reader.bytes.size() == uint64_t(count)*36, "invalid replay length");
    r.frames.resize(count);
    Inputs previous{};
    for (uint32_t t = 0; t < count; ++t) {
        frame(reader, t, r.frames[t]);
        validate_inputs(t, previous, r.frames[t].inputs);
        previous = r.frames[t].inputs;
    }
    return r;
}

Playback play(const Replay& r, const Replay* original) {
    validate_start(r.config, r.initial);
    auto s = r.initial;
    if (original && (snapshot(r.config, s) != snapshot(original->config, original->initial) ||
                     r.frames.size() != original->frames.size()))
        return {s, "initial state, configuration or length mismatch"};

    for (const auto& f : r.frames) {
        const auto t = s.tick;
        const auto& ref = original ? original->frames[t] : f;
        std::ostringstream out;
        auto failure = [&]() {
            auto print = [&](const Inputs& inputs) {
                for (const auto& in : inputs)
                    out << " (" << int(in.x) << ',' << int(in.z) << ',' << in.held
                        << ',' << in.pressed << ',' << in.released << ')';
            };
            for (auto k = t > 2 ? t - 2 : 0u; k <= t; ++k) {
                out << "\nt=" << k << " P0 P1";
                print(r.frames[k].inputs);
                if (original && k == t) {
                    out << " expected";
                    print(ref.inputs);
                }
            }
            return Playback{s, "match=" + std::to_string(s.match) + " t=" +
                             std::to_string(t) + " " + out.str()};
        };
        for (unsigned i = 0; i < 2; ++i) {
            const auto& a = ref.inputs[i];
            const auto& b = f.inputs[i];
            if (a == b) continue;
            out << "H=(" << i << ",1) input.";
            auto diff = [&](const char* field, int expected, int actual) {
                if (expected == actual) return false;
                out << field << " expected=" << expected << " actual=" << actual;
                return true;
            };
            if (!diff("x", a.x, b.x) && !diff("z", a.z, b.z) &&
                !diff("held", a.held, b.held) && !diff("pressed", a.pressed, b.pressed))
                diff("released", a.released, b.released);
            return failure();
        }
        auto next = step(r.config, s, f.inputs);
        const auto state_hash = digest(snapshot(r.config, next));
        const auto event_hash = digest(events(s.match, t));
        if (state_hash != f.state_digest || state_hash != ref.state_digest) {
            out << "S[" << t+1 << "] digest stored=" << f.state_digest
                << " computed=" << state_hash << " reference=" << ref.state_digest;
            return failure();
        }
        if (event_hash != f.event_digest || event_hash != ref.event_digest) {
            out << "E[" << t << "] digest stored=" << f.event_digest
                << " computed=" << event_hash << " reference=" << ref.event_digest;
            return failure();
        }
        s = next;
    }
    return {s, {}};
}
} // namespace waterengine::move
