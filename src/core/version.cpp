#include "waterengine/version.hpp"

namespace waterengine {

std::string_view version() noexcept {
    return WATERENGINE_VERSION;
}

}  // namespace waterengine
