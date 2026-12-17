#pragma once
#include "waterengine/config/strict_json.hpp"
#include <string>
#include <string_view>

namespace waterengine::runner {

// One bounded, file-free content compile before creating a match. The text
// chunk defines compile_match_recipe(data) and returns a flat scalar table.
// Result keys are canonicalized. No Lua state or callback enters simulation.
std::string compile_content_recipe(std::string_view name, std::string_view source,
                                   const config::JsonValue& data);

} // namespace waterengine::runner
