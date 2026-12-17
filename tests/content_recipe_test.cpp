#include "waterengine/runner/content_recipe.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace waterengine;
void rejects(const config::JsonValue& input, std::string_view script, std::string_view reason) {
    try {
        (void)runner::compile_content_recipe("test.lua", script, input);
    } catch (const std::runtime_error& e) {
        if (std::string_view(e.what()).find(reason) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("bad recipe was accepted");
}
}

int main() {
    using namespace waterengine;
    try {
        config::JsonValue data;
        std::string field, error;
        if (!config::parse_strict_json(R"({"skills":[{"damage":500}]})", data, field, error)) return 1;
        const auto a = runner::compile_content_recipe("sample.lua",
            "function compile_match_recipe(data) return { z='lunge', damage=data.skills[1].damage } end", data);
        if (a != R"({"damage":500,"z":"lunge"})") return 2;
        rejects(data, "function compile_match_recipe(data) while true do end end", "instruction limit");
        rejects(data, "function compile_match_recipe(data) return { x=1.5 } end", "must be");
        rejects(data, "function compile_match_recipe(data) return { x=io.open('read') } end", "nil value");
        rejects(data, "function compile_match_recipe(data) return { x=math.random() } end", "nil value");
        rejects(data, "function compile_match_recipe(data) return { ['x y']=1 } end", "invalid field");
        std::cout << "CONTENT_RECIPE_PASS canonical scalars, sandbox, instruction budget\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "CONTENT_RECIPE_FAIL " << e.what() << '\n';
        return 1;
    }
}
