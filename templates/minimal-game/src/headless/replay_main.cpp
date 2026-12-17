#include "minimal/input.hpp"
#include "minimal/session.hpp"

#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    minimal::DeviceInput device;
    minimal::Session session;
    for (uint32_t tick = 0; tick < 120; ++tick) {
        if (tick == 5) device.set_button(minimal::kActionRight, true);
        if (tick == 35) {
            device.set_button(minimal::kActionRight, false);
            device.set_button(minimal::kActionAttack, true);
        }
        if (tick == 36) device.set_button(minimal::kActionAttack, false);
        if (tick == 60) device.set_button(minimal::kActionLeft, true);
        if (tick == 90) device.set_button(minimal::kActionLeft, false);
        if (!session.submit(device.sample())) {
            std::cerr << "MINIMAL_REPLAY_FAIL invalid input at tick " << tick << "\n";
            return 1;
        }
    }

    if (argc > 1 && std::string(argv[1]) == "--tamper") {
        auto history = session.history();
        if (history.size() > 10) history[10].held ^= minimal::kActionAttack;
        const auto bad = minimal::Session::replay(session.config(), session.initial_state(), history);
        if (bad.ok) {
            std::cerr << "MINIMAL_REPLAY_FAIL tamper not detected\n";
            return 2;
        }
        std::cout << "MINIMAL_REPLAY_FIRST_DIFF tick=" << bad.first_divergence << "\n";
        return 0;
    }

    const auto report = session.verify_replay();
    if (!report.ok) {
        std::cerr << "MINIMAL_REPLAY_FAIL tick=" << report.first_divergence << "\n";
        return 1;
    }
    std::cout << "MINIMAL_REPLAY_OK ticks=" << report.ticks
              << " x=" << session.state().x
              << " digest=0x" << std::hex << report.digest << std::dec << "\n";
    return 0;
}
