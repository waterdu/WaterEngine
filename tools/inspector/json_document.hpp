#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include <stdint.h>
#include <optional>

namespace inspector::author {
namespace fs=std::filesystem;
struct Row {
    std::string path,key,kind,text;
    size_t begin{},end{};
    bool implicit=false;
};
struct Issue { std::string field, message; bool warning=false; };
struct Ref { std::string id, label; };
struct Rule {
    std::string field,kind,label,unit, guard, equals, ref_file, ref_path, ref_asset_suffix, require_file;
    std::vector<std::string> allowed;
    int64_t min{},max{};
    bool has_default=false,required=false;
    std::optional<int64_t> warn_below,warn_above;
    std::string warning_message;
    int64_t seed{};
};
struct Document {
    fs::path file,root,schema;
    std::string bytes,loaded_schema;
    std::vector<Row> rows;
    std::vector<Rule> rules;
    std::map<std::string,std::string> staged;
    std::vector<decltype(staged)> undo_stack;
    std::vector<std::vector<std::string>> ordered;
    void open(const fs::path&,const fs::path&);
    const Rule* declared_rule(const Row&) const;
    const Rule* rule(const Row&) const;
    std::vector<Ref> references(const Rule&) const;
    std::vector<Issue> check_input(const Row&,const std::string&) const;
    std::vector<Issue> audit() const;
    void set(const Row&,const std::string&);
    std::string diff() const;
    bool undo();
    void validate() const;
    void apply();
};
}
