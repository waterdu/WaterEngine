#include "model.hpp"
#include "waterengine/config/atomic_save.hpp"
#include "waterengine/config/strict_json.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace inspector {
using namespace waterengine::config;
namespace {
[[noreturn]] void fail(const std::string& s) { throw std::runtime_error(s); }
JsonValue parse(std::string_view src) {
    JsonValue v;
    std::string field, error;
    if (!parse_strict_json(src, v, field, error)) fail(field + ": " + error);
    return v;
}
const JsonValue& field(const JsonValue& v, const std::string& key) {
    if (!v.is_object()) fail("Expected object for " + key);
    const auto it = v.as_object().find(key);
    if (it == v.as_object().end()) fail("Missing " + key);
    return it->second;
}
std::string quote_json(std::string_view s) {
    std::string q = "\"";
    for (unsigned char c : s) {
        if (c < 32 || c == 127) fail("Control characters are not usable in clip names.");
        if (c == '\\' || c == '"') q += '\\';
        q += static_cast<char>(c);
    }
    return q + '"';
}
// Only locates source spans in an already-validated strict JSON document.
// No reserialization: indentation, order, unknown fields and unrelated bytes stay exact.
struct Spans {
    std::string_view src;
    std::vector<std::string> prefix;
    size_t i = 0;
    std::map<std::string, std::pair<size_t, size_t>> values;
    void ws() { while (i < src.size() && (src[i]==' ' || src[i]=='\n' || src[i]=='\r' || src[i]=='\t')) ++i; }
    std::string_view token() {
        const auto begin=i++;
        while(i < src.size() && src[i] != '"') {
            if(src[i]=='\\') ++i;
            ++i;
        }
        if (i >= src.size()) fail("Unterminated JSON string.");
        return src.substr(begin, ++i-begin);
    }
    void value(int depth = 0) {
        ws();
        if (i >= src.size()) fail("Unexpected end of JSON.");
        if (src[i]=='{') {
            ++i; ws();
            if (src[i]!='}') {
                while (true) {
                    ws();
                    const auto key=token();
                    ws(); ++i; ws();
                    const auto begin=i;
                    const std::string decoded = depth >= 0 ? parse(key).as_string() : std::string{};
                    const int next=(depth >= 0 && static_cast<size_t>(depth) < prefix.size() && decoded==prefix[depth]) ? depth+1 : -1;
                    value(next);
                    if(depth>=0 && static_cast<size_t>(depth)==prefix.size()) values[decoded]={begin,i-begin};
                    ws();
                    if(src[i]!=',') break;
                    ++i;
                }
            }
            ++i;
        } else if (src[i]=='[') {
            ++i; ws();
            if(src[i]!=']') while(true) {
                value(-1); ws();
                if(src[i]!=',') break;
                ++i;
            }
            ++i;
        } else if(src[i]=='"') {
            token();
        } else {
            while(i<src.size() && src[i]!='}' && src[i]!=']' && src[i]!=',' &&
                src[i]!=' ' && src[i]!='\n' && src[i]!='\r' && src[i]!='\t') ++i;
        }
    }
};
bool local_to(const fs::path& item, const fs::path& root) {
    const auto rel=item.lexically_relative(root);
    return !rel.empty() && !rel.is_absolute() && rel.begin()!=rel.end() && *rel.begin()!=L"..";
}
std::string load(const fs::path& p) {
    if (!fs::is_regular_file(p) || fs::file_size(p) > 4*1024*1024) fail("Cannot load sandbox JSON (4 MiB limit).");
    std::string s;
    if (!read_file_text(p,s)) fail("Cannot read sandbox JSON.");
    return s;
}
const JsonValue* opt(const JsonValue& v,const std::string& k) {
    if(!v.is_object())return nullptr;
    const auto it=v.as_object().find(k);
    return it==v.as_object().end()?nullptr:&it->second;
}
fs::path local_file(const fs::path& root,const std::string& name,const wchar_t* suffix) {
    const fs::path rel=wide(name);
    if(rel.has_root_path() || rel.empty() || rel.extension()!=suffix ||
        std::any_of(rel.begin(),rel.end(),[](const auto& p){return p==L"..";}))
        fail("Invalid local project file reference: "+name);
    const auto p=fs::canonical(root/rel);
    if(!local_to(p,root) || !fs::is_regular_file(p))fail("File is outside the local project.");
    return p;
}
const JsonValue& validate_presentation(const JsonValue& data) {
    const auto& v=field(data,"schema");
    if(!v.is_int() || v.as_int()!=1) fail("Only presentation schema 1 is supported.");
    const auto& c=field(data,"characters");
    if(!c.is_object() || c.as_object().empty()) fail("The presentation has no characters.");
    return c;
}
void read_role(Document& d,const fs::path& root,std::string id) {
    d.bytes=load(d.file);
    d.character=std::move(id);
    const auto data=parse(d.bytes);
    const auto& role=field(validate_presentation(data),d.character);
    const auto& ref=field(role,"model");
    if(!ref.is_string())fail("Model must be a project-relative GLB path.");
    const auto assets=fs::canonical(root/L"assets");
    if(!local_to(assets,root))fail("Assets directory must be local to the project.");
    d.base_model_ref=d.model_ref=ref.as_string();
    d.model=local_file(root,ref.as_string(),L".glb");
    if(!local_to(d.model,assets))fail("Model must be inside the project's assets directory.");
    const auto& slots=field(role,"animations");
    if(!slots.is_object())fail("Animations must be an object.");
    for(const auto& [key,v]:slots.as_object())
        if(v.is_string())d.slots.push_back({FieldType::glb_clip,key,v.as_string(),v.as_string()});
    if(d.slots.empty())fail("No string animation bindings to show.");
}
}
std::wstring wide(const std::string& s) {
    if(s.empty()) return {};
    const int n=MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),nullptr,0);
    if(n<=0) fail("Invalid UTF-8.");
    std::wstring w(n,L' ');
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),w.data(),n);
    return w;
}
void Project::open(const fs::path& game) {
    Project next;
    next.manifest=fs::canonical(game);
    if(next.manifest.filename()!=L"game.json")fail("Open the project's game.json.");
    next.root=next.manifest.parent_path();
    const auto data=parse(load(next.manifest));
    const auto& ref=field(data,"presentation");
    if(!ref.is_string())fail("game.json needs a local presentation path.");
    next.presentation=local_file(next.root,ref.as_string(),L".json");
    if(next.presentation==next.manifest || local_to(next.presentation,next.root/L"build"))
        fail("Select the real presentation, not a staging document.");
    next.title="Animation Workspace";
    if(const auto* t=opt(data,"title");t && t->is_string())next.title=t->as_string();
    JsonValue cfg;
    if(fs::exists(next.root/L"animation_workspace.json")) {
        next.source_index=local_file(next.root,"animation_workspace.json",L".json");
        cfg=parse(load(next.source_index));
        const auto& v=field(cfg,"schema");
        if(!v.is_int() || v.as_int()!=1)fail("Unsupported animation workspace index.");
    }
    auto data2=parse(load(next.presentation));
    for(const auto& [id,role]:validate_presentation(data2).as_object()) {
        if(!role.is_object())continue;
        std::string name="Character "+id;
        if(const auto* v=opt(role,"name");v && v->is_string())name=v->as_string();
        if(const auto* labels=opt(cfg,"characters"))if(const auto* row=opt(*labels,id))
            if(const auto* v=opt(*row,"label");v && v->is_string())name=v->as_string();
        next.characters.push_back({id,std::move(name)});
    }
    if(next.characters.empty())fail("No characters found in the presentation.");
    *this=std::move(next);
}
std::vector<std::string> Project::source_names(const std::string& id) const {
    if(source_index.empty())return {};
    const auto cfg=parse(load(source_index));
    const auto* chars=opt(cfg,"characters");
    const auto* role=chars?opt(*chars,id):nullptr;
    const auto* entries=role?opt(*role,"sources"):nullptr;
    std::vector<std::string> names;
    if(entries && entries->is_object())for(const auto& [key,row]:entries->as_object())
        if(row.is_object())names.push_back(key);
    return names;
}
Candidate Project::candidate(const std::string& id,const fs::path& base) const {
    const auto receipt=root/L"build"/L"animation-workspace"/L"latest.json";
    if(!fs::exists(receipt))return {};
    if(fs::canonical(receipt)!=receipt)fail("The candidate receipt must not be redirected.");
    const auto d=parse(load(receipt));
    const auto& version=field(d,"schema");
    if(!version.is_int() || version.as_int()!=1)fail("Unsupported candidate receipt.");
    const auto& role=field(d,"character");
    if(!role.is_string() || role.as_string()!=id) return {};
    const auto& from=field(d,"base");
    const auto& unto=field(d,"model");
    const auto& key=field(d,"clip");
    if(!from.is_string() || !unto.is_string() || !key.is_string())fail("Malformed candidate receipt.");
    if(local_file(root,from.as_string(),L".glb")!=base)
        fail("This candidate was built from an older model; re-export before applying.");
    const auto dst=local_file(root,unto.as_string(),L".glb");
    if(!local_to(dst,root/L"assets"/L"animation_versions") || dst==base)
        fail("Candidate must be a new versioned local asset.");
    return {dst,unto.as_string(),key.as_string()};
}
AnimationSource Project::source(const std::string& id,const std::string& clip) const {
    if(source_index.empty())return {};
    const auto cfg=parse(load(source_index));
    const auto* chars=opt(cfg,"characters");
    const auto* role=chars?opt(*chars,id):nullptr;
    const auto* sources=role?opt(*role,"sources"):nullptr;
    std::string key=clip,source_take;
    constexpr std::string_view prefix="Edited ";
    if(clip.starts_with(prefix) && clip.size()==prefix.size()+12 &&
        clip.find_first_not_of("0123456789abcdef",prefix.size())==std::string::npos) {
        const auto meta=root/L".waterengine"/L"animation-sources"/(wide(clip.substr(prefix.size()))+L".json");
        if(fs::exists(meta)) {
            if(fs::canonical(meta)!=meta)fail("Version source metadata redirected.");
            const auto v=parse(load(meta));
            const auto& who=field(v,"character");
            const auto& from=field(v,"source");
            const auto& take=field(v,"take");
            if(!who.is_string() || who.as_string()!=id || !from.is_string() || !take.is_string())
                fail("Version source does not match this character.");
            key=from.as_string();source_take=take.as_string();
        }
    }
    const auto* row=sources?opt(*sources,key):nullptr;
    if(!row)return {};
    const auto& f=field(*row,"blend");
    const auto& p=field(*row,"profile");
    const auto& a=field(*row,"action");
    if(!f.is_string() || !p.is_string() || !a.is_string() || a.as_string().empty())
        fail("Invalid source record for "+clip);
    AnimationSource result{local_file(root,f.as_string(),L".blend"),local_file(root,p.as_string(),L".json"),{},a.as_string(),{}};
    if(const auto* v=opt(*row,"preview");v && v->is_string()) {
        result.preview=local_file(root,v->as_string(),L".glb");
        const auto& pc=field(*row,"preview_clip");
        if(!pc.is_string() || pc.as_string().empty())fail("A source preview needs a clip name.");
        result.preview_clip=pc.as_string();
    }
    if(!source_take.empty()) {
        const auto t=local_file(root,source_take,L".blend");
        if(t.parent_path()!=result.blend.parent_path()/L"Animation Tool Saves")
            fail("A version must point to a save of its registered source.");
        result.blend=t;
    }
    return result;
}
void Document::open_project(const Project& project,std::string id) {
    Document draft;
    draft.file=fs::canonical(project.presentation);
    if(draft.file!=project.presentation || !local_to(draft.file,project.root))fail("Presentation path changed.");
    read_role(draft,project.root,std::move(id));
    *this=std::move(draft);
}
void Document::open(const fs::path& root, const fs::path& sandbox, std::string characterId) {
    Document draft;
    if (sandbox.filename() != L"presentation.sandbox.json" ||
        sandbox.parent_path().filename() != L"inspector-sandbox")
        fail("Only inspector-sandbox/presentation.sandbox.json can be edited.");
    draft.file=fs::canonical(sandbox);
    if (draft.file.filename() != L"presentation.sandbox.json" ||
        draft.file.parent_path().filename() != L"inspector-sandbox" ||
        !local_to(draft.file,fs::canonical(root)/L"build"))
        fail("The sandbox must be inside this game's build directory, not the source data.");
    read_role(draft,fs::canonical(root),std::move(characterId));
    *this=std::move(draft);
}
bool Document::dirty() const {
    return model_ref!=base_model_ref || std::any_of(slots.begin(),slots.end(),[](const Slot& s){return s.saved!=s.current;});
}
std::string Document::diff() const {
    std::string out;
    if(model_ref!=base_model_ref)out="characters."+character+".model\\r\\n- "+quote_json(base_model_ref)+"\\r\\n+ "+quote_json(model_ref)+"\\r\\n\\r\\n";
    for(const auto& s:slots) if(s.saved!=s.current) {
        out += "characters." + character + ".animations." + s.key + "\r\n";
        out += "- " + quote_json(s.saved) + "\r\n+ " + quote_json(s.current) + "\r\n\r\n";
    }
    if(out.empty()) out="No unsaved changes.";
    return out;
}
void Document::save(const std::vector<std::string>& available) {
    if(!dirty()) return;
    if(fs::canonical(file)!=file || load(file)!=bytes)
        fail("Presentation JSON changed on disk. Reopen it before applying.");
    Spans spans{bytes,{"characters",character,"animations"},0,{}};
    spans.value();
    struct Change {size_t pos,len;std::string value;};
    std::vector<Change> changes;
    for(auto& s:slots) if(s.saved!=s.current) {
        if(s.type!=FieldType::glb_clip || s.current.empty() || s.current.size()>128 ||
            std::count(available.begin(),available.end(),s.current)!=1)
            fail("The clip is missing, ambiguous, or not valid for this model.");
        auto [pos,len]=spans.values.at(s.key);
        if(!parse(std::string_view(bytes).substr(pos,len)).is_string()) fail("Target is not a string.");
        changes.push_back({pos,len,quote_json(s.current)});
    }
    if(model_ref!=base_model_ref) {
        if(changes.empty())fail("Bind the exported version to at least one slot before applying.");
        Spans role{bytes,{"characters",character},0,{}};
        role.value();
        auto [pos,len]=role.values.at("model");
        if(parse(std::string_view(bytes).substr(pos,len)).as_string()!=base_model_ref)fail("Model changed; reopen first.");
        changes.push_back({pos,len,quote_json(model_ref)});
    }
    std::sort(changes.begin(),changes.end(),[](const auto& a,const auto& b){return a.pos>b.pos;});
    std::string updated=bytes;
    for(const auto& c:changes) updated.replace(c.pos,c.len,c.value);
    const auto checked=parse(updated);
    const auto& values=field(field(field(checked,"characters"),character),"animations");
    for(const auto& s:slots) if(field(values,s.key).as_string()!=s.current) fail("Verification of staged JSON failed.");
    if(!write_file_atomic(file,updated)) fail("Atomic save failed. The previous file was retained.");
    if(load(file)!=updated) fail("Could not verify the saved presentation.");
    bytes=std::move(updated);
    for(auto& s:slots) s.saved=s.current;
    base_model_ref=model_ref;
}
}
