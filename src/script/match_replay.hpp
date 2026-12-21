#pragma once
#include "waterengine/runner/match_module.h"
#include "waterengine/move.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace waterengine::runner {

struct MatchReplayStep {
    bool restart = false;
    we_match_input_v1 p[2]{};
};

// Developer verification only. The path is supplied explicitly on the command
// line, never by a project or its script.
inline std::vector<MatchReplayStep> load_match_replay(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || std::filesystem::file_size(path, ec) > 1024 * 1024 || ec) {
        throw std::runtime_error("replay must be a regular file no larger than 1 MiB");
    }
    std::ifstream file(path, std::ios::binary);
    std::string line;
    const auto strip_cr = [](std::string& s) { if (!s.empty() && s.back() == '\r') s.pop_back(); };
    if (!std::getline(file, line)) throw std::runtime_error("cannot read replay");
    strip_cr(line);
    const unsigned mask=line=="WE_MATCH_REPLAY_1" ? 0x1ffu :
        line=="WE_MATCH_REPLAY_2" ? waterengine::move::button_mask : 0u;
    if (!mask) throw std::runtime_error("unsupported match replay header");
    std::vector<MatchReplayStep> out;
    while (std::getline(file, line)) {
        strip_cr(line);
        if (out.size() >= 10000 || line.size() > 120) throw std::runtime_error("match replay exceeds its limits");
        try {
            MatchReplayStep step{};
            if (line == "R") {
                step.restart = true;
            } else {
                std::istringstream row(line);
                char tag = 0;
                if (!(row >> tag) || tag != 'S') throw std::runtime_error("expected S or R");
                for (auto& p : step.p) {
                    if (!(row >> p.x >> p.z >> p.held >> p.pressed >> p.released) ||
                        p.x < -127 || p.x > 127 || p.z < -127 || p.z > 127 ||
                        ((p.held | p.pressed | p.released) & ~uint32_t(mask))) {
                        throw std::runtime_error("invalid input fields");
                    }
                }
                std::string extra;
                if (row >> extra) throw std::runtime_error("extra fields");
            }
            out.push_back(step);
        } catch (const std::runtime_error& e) {
            throw std::runtime_error("match replay line " + std::to_string(out.size() + 2) + ": " + e.what());
        }
    }
    if (file.bad() || out.empty()) throw std::runtime_error("empty or unreadable match replay");
    return out;
}
} // namespace waterengine::runner
