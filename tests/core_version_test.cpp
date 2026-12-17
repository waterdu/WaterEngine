#include "waterengine/version.hpp"

#include <iostream>
#include <string_view>

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage: waterengine_core_tests <expected-version>\n"
                  << "Exit code: 2\n";
        return 2;
    }

    const auto actual = waterengine::version();
    const std::string_view expected = argv[1];
    std::cout << "WaterEngine " << actual << '\n';
    if (actual.empty() || actual != expected) {
        std::cerr << "Expected version " << expected << ", got " << actual
                  << "\nExit code: 1\n";
        return 1;
    }

    std::cout << "Exit code: 0\n";
    return 0;
}
