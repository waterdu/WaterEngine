#include "minimal/input.hpp"
#include "minimal/session.hpp"

#include <cstdint>
#include <iomanip>
#include <iostream>

int main() {
    minimal::DeviceInput device;
    minimal::Session session;

    // Fixed 60 Hz scripted device session: move, attack, move back.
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
            std::cerr << "MINIMAL_APP invalid input at tick " << tick << "\n";
            return 1;
        }
    }
    const auto report = session.verify_replay();
    if (!report.ok) {
        std::cerr << "MINIMAL_APP replay mismatch tick " << report.first_divergence << "\n";
        return 1;
    }
    std::cout << "MINIMAL_APP ticks=" << report.ticks
              << " x=" << session.state().x
              << " digest=0x" << std::hex << report.digest << std::dec << "\n";
    return 0;
}
