#include "waterengine/runner/physical_bindings.hpp"

#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
using waterengine::input::Frame;
using waterengine::runner::PhysicalBindings;
using waterengine::runner::PhysicalButtons;

void check(bool ok, const char* expr, int line) {
    if (ok) return;
    std::cerr << "physical_bindings_test:" << line << ": " << expr << '\n';
    std::exit(EXIT_FAILURE);
}
#define CHECK(...) check((__VA_ARGS__), #__VA_ARGS__, __LINE__)
}

int main() {
    constexpr std::uint16_t attack = 1, special = 4, high = 0x8000;
    PhysicalBindings map;
    CHECK(!map.bind(0, attack));
    CHECK(!map.bind(517, attack));
    CHECK(!map.bind(std::numeric_limits<std::size_t>::max(), attack));
    CHECK(!map.bind(1, 0));
    CHECK(!map.bind(1, attack | special));
    CHECK(map.bind(1, attack));
    CHECK(!map.bind(1, attack));
    CHECK(!map.bind(1, special));
    CHECK(map.bind(512, attack));
    CHECK(map.bind(511, special));
    CHECK(map.bind(516, high));

    PhysicalButtons input(map);
    input.update(42, true);
    input.update(517, true);
    input.update(0, true);
    input.update(1, true, true); // Unobserved repeat must not arm.
    input.update(1, false);
    CHECK(input.consume(-127, 127) == Frame{-127, 127, 0, 0, 0});

    input.update(1, true);
    input.update(1, true, true);
    input.update(1, true); // A repeated down without a platform repeat flag is safe.
    input.update(512, true);
    CHECK(input.consume(2, -3) == Frame{2, -3, attack, attack, 0});
    input.update(1, false);
    input.update(1, false);
    CHECK(input.consume(0, 0) == Frame{0, 0, attack, 0, 0});
    input.update(512, false);
    CHECK(input.consume(0, 0) == Frame{0, 0, 0, 0, attack});

    input.update(511, true);
    input.update(511, false);
    input.update(516, true);
    CHECK(input.consume(0, 0) == Frame{0, 0, high, std::uint16_t(high | special), special});
    input.update(516, false);
    input.update(516, true);
    CHECK(input.consume(0, 0) == Frame{0, 0, high, high, high});
    input.update(516, false);
    CHECK(input.consume(0, 0) == Frame{0, 0, 0, 0, high});
    input.update(1, true);
    input.update(512, true);
    input.update(1, false);
    input.update(512, false);
    CHECK(input.consume(0, 0) == Frame{0, 0, 0, attack, attack});

    input.update(1, true);
    input.update(511, true);
    input.update(511, false);
    input.clear();
    input.clear();
    input.update(1, true, true);
    input.update(1, true);
    CHECK(input.consume(0, 0) == Frame{});
    input.update(512, true); // A fresh alias still works while the stale one is quarantined.
    CHECK(input.consume(0, 0) == Frame{0, 0, attack, attack, 0});
    input.update(1, false);
    CHECK(input.consume(0, 0) == Frame{0, 0, attack, 0, 0});
    input.update(512, false);
    CHECK(input.consume(0, 0) == Frame{0, 0, 0, 0, attack});
    input.update(1, true);
    CHECK(input.consume(0, 0) == Frame{0, 0, attack, attack, 0});
    input.suppress(512); // This down belonged to UI, not gameplay.
    input.suppress(512);
    input.update(512, true);
    input.update(1, false);
    CHECK(input.consume(0, 0) == Frame{0, 0, 0, 0, attack});
    input.update(512, false);
    input.update(512, true);
    input.update(1, true);
    CHECK(input.consume(0, 0) == Frame{0, 0, attack, attack, 0});
    input.suppress(1);
    CHECK(input.consume(0, 0) == Frame{0, 0, attack, 0, 0});
    input.suppress(512);
    CHECK(input.consume(0, 0) == Frame{0, 0, 0, 0, attack});

    // Stress the largest legal group: counts must not wrap at byte width.
    PhysicalBindings all_aliases;
    for (std::size_t i = 1; i <= PhysicalBindings::max_physical_id; ++i) CHECK(all_aliases.bind(i, attack));
    PhysicalButtons group(all_aliases);
    for (std::size_t i = 1; i <= PhysicalBindings::max_physical_id; ++i) group.update(i, true);
    CHECK(group.consume(0, 0) == Frame{0, 0, attack, attack, 0});
    for (std::size_t i = 1; i < PhysicalBindings::max_physical_id; ++i) group.update(i, false);
    CHECK(group.consume(0, 0) == Frame{0, 0, attack, 0, 0});
    group.update(PhysicalBindings::max_physical_id, false);
    CHECK(group.consume(0, 0) == Frame{0, 0, 0, 0, attack});

    std::cout << "PHYSICAL_BINDINGS_TEST_OK\n";
}
