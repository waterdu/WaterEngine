#include "waterengine/version.hpp"

#include <iostream>

int main() {
    std::cout << "WaterEngine " << waterengine::version() << '\n';
    return 0;
}
