#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace inspector {
namespace fs = std::filesystem;

struct CharacterEntry { std::string id, label; };
struct AnimationSource { fs::path blend, profile, preview; std::string action, preview_clip; };
struct Candidate { fs::path model; std::string model_ref, clip; };
struct Project {
    fs::path manifest,root,presentation,source_index;
    std::string title;
    std::vector<CharacterEntry> characters;
    void open(const fs::path& game);
    std::vector<std::string> source_names(const std::string& id) const;
    Candidate candidate(const std::string& id,const fs::path& base) const;
    AnimationSource source(const std::string& id,const std::string& clip) const;
};
enum class FieldType { glb_clip };
struct Slot {
    FieldType type = FieldType::glb_clip;
    std::string key, saved, current;
};
struct Document {
    fs::path file, model;
    std::string character, bytes, base_model_ref, model_ref;
    std::vector<Slot> slots;
    void open(const fs::path& root, const fs::path& sandbox, std::string characterId);
    void open_project(const Project& project,std::string characterId);
    bool dirty() const;
    std::string diff() const;
    void save(const std::vector<std::string>& available);
};
std::wstring wide(const std::string& s);
}