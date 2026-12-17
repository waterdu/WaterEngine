#include "waterengine/lua_host.hpp"
#include "waterengine/version.hpp"

#include <chrono>
#include <iostream>

int main() {
    using namespace waterengine::script;
    using Clock = std::chrono::steady_clock;

    constexpr const char* kInlineSample =
        "function on_sim_summary(s)\n"
        "  if s.rules_version >= 3 and s.p1_hp * 100 <= 50 * s.p1_max_hp then\n"
        "    return string.format('LOW_HP tick=%d hp=%d/%d', s.tick, s.p1_hp, s.p1_max_hp)\n"
        "  end\n"
        "  return nil\n"
        "end\n";

    const auto t0 = Clock::now();
    LuaHost host;
    const auto t1 = Clock::now();
    const auto loaded = host.load_chunk("inline_readonly_sample.lua", kInlineSample);
    const auto t2 = Clock::now();
    if (!host.valid() || !loaded.ok) {
        std::cerr << "Script sample init failed: " << loaded.error << '\n';
        return 1;
    }

    waterengine::config::SimSummary summary{3, 120, 4000, 10000, 10000, 10000, 600};
    const auto res = host.eval_summary(summary);
    const auto t3 = Clock::now();
    if (!res.ok || !res.prompt) {
        std::cerr << "Script sample eval failed: " << res.error << '\n';
        return 1;
    }

    const auto us = [](auto d) {
        return std::chrono::duration_cast<std::chrono::microseconds>(d).count();
    };
    std::cout << "WaterEngine " << waterengine::version()
              << " Lua " << host.lua_runtime_version()
              << " init_us=" << us(t1 - t0)
              << " load_us=" << us(t2 - t1)
              << " eval_us=" << us(t3 - t2)
              << " mem_bytes=" << host.memory_used_bytes()
              << " prompt=" << *res.prompt << '\n';
    return 0;
}
