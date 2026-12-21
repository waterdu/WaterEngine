#include "waterengine/config/json_ref_resolver.hpp"
#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace waterengine::config {
namespace {
namespace fs=std::filesystem;

bool inside(const fs::path& root,const fs::path& path) {
    const auto rel=path.lexically_relative(root);
    return !rel.empty() && !rel.has_root_path() && *rel.begin()!=".." && rel!=".";
}
std::string name(const fs::path& path) {
    const auto u8=path.generic_u8string();
    return {reinterpret_cast<const char*>(u8.data()),u8.size()};
}
std::string token(std::string_view s) {
    std::string out;
    for(char ch:s) {
        if(ch=='~') out+="~0";
        else if(ch=='/') out+="~1";
        else out+=ch;
    }
    return out;
}
bool safe_ref(std::string_view s) {
    if(s.empty() || s.size()>1024 || s.front()=='/' || !s.ends_with(".json")) return false;
    if(std::any_of(s.begin(),s.end(),[](unsigned char ch) {
        return ch<32 || ch==127 || ch=='\\' || ch==':' || ch=='#' ||
               ch=='*' || ch=='?' || ch=='<' || ch=='>' || ch=='|' || ch=='"';
    })) return false;
    while(!s.empty()) {
        const auto at=s.find('/');
        const auto part=s.substr(0,at);
        if(part.empty() || ((part!="." && part!="..") && (part.back()==' ' || part.back()=='.'))) return false;
        if(at==s.npos) break;
        s.remove_prefix(at+1);
    }
    return true;
}
struct Resolver {
    const fs::path root;
    const JsonRefOptions limits;
    std::vector<fs::path> stack;
    size_t refs{},bytes{},nodes{};
    bool changed=false;

    [[noreturn]] void reject(const fs::path& from,std::string_view key,std::string_view reason) const {
        throw std::runtime_error(name(from.lexically_relative(root))+"#"+std::string(key)+": "+std::string(reason));
    }
    void visit(JsonValue& v,const fs::path& from,const std::string& key,size_t nesting,size_t ref_depth) {
        if(++nodes>limits.max_nodes || nesting>60) reject(from,key,"expanded JSON is too large or deeply nested");
        if(auto obj=std::get_if<JsonObject>(&v.data)) {
            const auto it=obj->find("$ref");
            if(obj->size()==1 && it!=obj->end()) {
                if(!it->second.is_string() || !safe_ref(it->second.as_string()))
                    reject(from,key,"expected a relative .json $ref without URL or fragment");
                if(ref_depth>=limits.max_depth || ++refs>limits.max_files)
                    reject(from,key,"reference depth or file budget exceeded");
                const auto ref=it->second.as_string();
                const auto file=(from.parent_path()/fs::u8path(ref)).lexically_normal();
                if(!inside(root,file)) reject(from,key,"reference leaves project root");
                std::error_code ec;
                const auto actual=fs::canonical(file,ec);
                if(ec) reject(from,key,"missing or unreadable reference: "+ref);
                if(!inside(root,actual) || !fs::is_regular_file(actual,ec) || ec)
                    reject(from,key,"reference target is not an in-project file: "+ref);
                for(const auto& ancestor:stack)
                    if(ancestor==actual || fs::equivalent(ancestor,actual,ec))
                        reject(from,key,"cyclic reference: "+ref);
                std::ifstream handle(actual,std::ios::binary|std::ios::ate);
                const auto length=handle ? handle.tellg() : std::streampos(-1);
                if(length<0 || uintmax_t(length)>limits.max_file_bytes ||
                   uintmax_t(length)>limits.max_total_bytes-bytes)
                    reject(from,key,"reference exceeds byte budget: "+ref);
                std::string text(size_t(length),'\0');
                handle.seekg(0);
                if(!handle.read(text.data(),std::streamsize(text.size()))) reject(from,key,"could not read reference: "+ref);
                bytes+=text.size();
                std::string field,why;
                JsonValue child;
                if(std::string_view(text).starts_with("\xef\xbb\xbf")) text.erase(0,3);
                if(!parse_strict_json(text,child,field,why))
                    reject(from,key,"invalid reference "+ref+" at "+field+": "+why);
                if(child.is_object()) {
                    const auto& h=child.as_object();
                    if(h.size()==3 && h.contains("$type") && h.contains("$id") && h.contains("data") &&
                       h.at("$type").is_string() && h.at("$id").is_string()) {
                        auto payload=h.at("data");
                        child=std::move(payload);
                    }
                }
                stack.push_back(actual);
                visit(child,actual,"",nesting,ref_depth+1);
                stack.pop_back();
                v=std::move(child);
                changed=true;
                return;
            }
            for(auto& [k,child]:*obj) visit(child,from,key+"/"+token(k),nesting+1,ref_depth);
        } else if(auto a=std::get_if<JsonArray>(&v.data)) {
            for(size_t i=0;i<a->size();++i) visit((*a)[i],from,key+"/"+std::to_string(i),nesting+1,ref_depth);
        }
    }
};

void quote(std::string& out,std::string_view s) {
    constexpr char hex[]="0123456789abcdef";
    out+='"';
    for(unsigned char c:s) {
        if(c=='"' || c=='\\') { out+='\\'; out+=char(c); }
        else if(c<32) { out+="\\u00"; out+=hex[c>>4]; out+=hex[c&15]; }
        else out+=char(c);
    }
    out+='"';
}
void format(std::string& out,const JsonValue& v) {
    if(v.is_object()) {
        out+='{'; bool comma=false;
        for(const auto& [k,c]:v.as_object()) {
            if(comma) out+=',';
            comma=true; quote(out,k); out+=':'; format(out,c);
        }
        out+='}';
    } else if(v.is_array()) {
        out+='['; bool comma=false;
        for(const auto& c:v.as_array()) { if(comma) out+=','; comma=true; format(out,c); }
        out+=']';
    } else if(v.is_string()) quote(out,v.as_string());
    else if(v.is_int()) out+=std::to_string(v.as_int());
    else if(v.is_bool()) out+=v.as_bool()?"true":"false";
    else out+="null";
}
}
bool resolve_json_refs(const fs::path& root,const fs::path& file,JsonValue& value,std::string& error,
                       bool* changed,const JsonRefOptions& options) {
    if(changed) *changed=false;
    error.clear();
    try {
        Resolver r{fs::canonical(root),options,{}};
        const auto actual=fs::canonical(file.is_absolute()?file:r.root/file);
        if(!inside(r.root,actual)) throw std::runtime_error("JSON source leaves project root");
        r.stack.push_back(actual);
        auto next=value;
        r.visit(next,actual,"",0,0);
        if(r.changed) value=std::move(next);
        if(changed) *changed=r.changed;
        return true;
    } catch(const std::exception& e) {
        error=e.what();
        return false;
    }
}
std::string encode_json_tree(const JsonValue& value) {
    std::string out;
    format(out,value);
    return out;
}
}
