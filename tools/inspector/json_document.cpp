#include "json_document.hpp"
#include "waterengine/config/atomic_save.hpp"
#include "waterengine/config/strict_json.hpp"
#include <algorithm>
#include <charconv>
#include <cctype>
#include <functional>
#include <set>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>
namespace inspector::author {
using namespace waterengine::config;
namespace {
[[noreturn]] void bad(const std::string& s){throw std::runtime_error(s);}
bool local(const fs::path& p,const fs::path& root){
    auto rel=p.lexically_relative(root);
    return !rel.empty()&&!rel.is_absolute()&&rel.begin()!=rel.end()&&*rel.begin()!="..";
}
std::string load(const fs::path& p){
    if(!fs::is_regular_file(p)||fs::file_size(p)>4*1024*1024)bad("A local JSON file of at most 4 MiB is required.");
    std::string b;if(!read_file_text(p,b))bad("Could not read JSON.");return b;
}
fs::path resolve(const fs::path& root,const std::string& name){
    const auto rel=fs::path(std::u8string(name.begin(),name.end()));
    if(rel.empty() || rel.has_root_path() || std::any_of(rel.begin(),rel.end(),[](auto& s){return s=="..";}))
        bad("Expected an in-project relative path.");
    const auto f=fs::canonical(root/rel);
    if(!local(f,root))bad("A path leaves this project.");
    return f;
}
JsonValue strict(std::string_view s){
    JsonValue v;std::string key,error;
    if(!parse_strict_json(s,v,key,error))bad(key+": "+error);
    return v;
}
const JsonValue* get(const JsonValue& v,const char* key){
    if(!v.is_object())return nullptr;
    auto it=v.as_object().find(key);return it==v.as_object().end()?nullptr:&it->second;
}
std::string str(const JsonValue& v,const char* key){
    const auto* x=get(v,key);return x&&x->is_string()?x->as_string():std::string();
}
int64_t integer(const JsonValue& v,const char* key){
    const auto* x=get(v,key);if(!x || !x->is_int())bad(std::string("Missing integer rule ")+key);return x->as_int();
}
std::string pointer(std::string_view name){
    std::string out;for(char c:name)if(c=='~')out+="~0";else if(c=='/')out+="~1";else out+=c;
    return out;
}
std::string quote(std::string_view t){
    std::string q="\"";
    for(unsigned char c:t){if(c<32)bad("Control characters are not allowed in identifiers.");
        if(c=='\\'||c=='"')q+='\\';q+=static_cast<char>(c);}
    return q+'"';
}
int64_t number(std::string_view s){
    int64_t i{};
    const auto result=std::from_chars(s.data(),s.data()+s.size(),i);
    if(result.ec!=std::errc{}||result.ptr!=s.data()+s.size())bad("Enter a whole number.");
    return i;
}
struct Parse {
    std::string_view text;size_t i=0;std::vector<Row> result;
    void ws(){while(i<text.size()&&(text[i]==' '||text[i]=='\t'||text[i]=='\r'||text[i]=='\n'))++i;}
    char peek(){return i<text.size()?text[i]:'\0';}
    void take(char c){if(peek()!=c)bad("Invalid JSON at byte "+std::to_string(i));++i;}
    std::string string(){
        const size_t a=i;take('"');
        while(peek()!='"'){
            if(!peek())bad("Truncated JSON string.");
            if(peek()=='\\'){++i;if(!peek())bad("Truncated escape.");}
            ++i;
        }
        ++i;return strict(text.substr(a,i-a)).as_string();
    }
    bool digit(){return peek()>='0'&&peek()<='9';}
    void digits(){if(!digit())bad("Malformed JSON number.");while(digit())++i;}
    void value(const std::string& path,const std::string& key,int depth){
        if(depth>60||result.size()>18000)bad("JSON document nesting or row limit exceeded.");
        ws();const size_t a=i,r=result.size();
        result.push_back(Row{path,key,{}, {},a,0});
        if(peek()=='{'||peek()=='['){
            const bool object=peek()=='{';++i;ws();
            const char closing=object?'}':']';
            result[r].kind=object?"object":"array";std::set<std::string> keys;int index=0;
            if(peek()!=closing)while(true) {
                const auto name=object?string():std::to_string(index++);
                if(object){if(!keys.insert(name).second)bad("Duplicate JSON key: "+name);ws();take(':');}
                value(path+"/"+pointer(name),name,depth+1);ws();
                if(peek()!=',')break;
                ++i;ws();
            }
            take(closing);
        }else if(peek()=='"'){
            result[r].kind="string";result[r].text=string();
        }else if(peek()=='t'||peek()=='f'||peek()=='n'){
            const std::string_view literal=peek()=='t'?"true":peek()=='f'?"false":"null";
            if(text.substr(i,literal.size())!=literal)bad("Invalid JSON literal.");
            i+=literal.size();result[r].kind=literal=="null"?"null":"bool";result[r].text=literal;
        }else{
            if(peek()=='-')++i;
            if(peek()=='0')++i;else digits();
            bool fraction=false;
            if(peek()=='.'){++i;digits();fraction=true;}
            if(peek()=='e'||peek()=='E'){++i;if(peek()=='-'||peek()=='+')++i;digits();fraction=true;}
            result[r].kind=fraction?"number":"integer";result[r].text=text.substr(a,i-a);
        }
        result[r].end=i;
    }
    std::vector<Row> parse(){
        if(text.substr(0,3)=="\xef\xbb\xbf")i=3;
        value("","Root",0);ws();if(i!=text.size())bad("Unexpected data after JSON end.");
        return std::move(result);
    }
};
std::vector<std::string_view> segments(std::string_view path){
    std::vector<std::string_view> result;
    if(path.empty())return result;
    if(path.front()!='/')bad("A rule needs a JSON pointer.");
    do{path.remove_prefix(1);auto i=path.find('/');result.push_back(path.substr(0,i));
        if(i==path.npos)break;path.remove_prefix(i);
    }while(!path.empty());
    return result;
}
bool matches(std::string_view glob,std::string_view name){
    const auto a=segments(glob),b=segments(name);
    if(a.size()!=b.size())return false;
    for(size_t i=0;i<a.size();++i)if(a[i]!="*"&&a[i]!=b[i])return false;
    return true;
}
std::string parent(const std::string& s){return s.substr(0,s.rfind('/'));}
const Row* at(const auto& rs,const std::string& key){
    auto i=std::find_if(rs.begin(),rs.end(),[&](const Row& r){return r.path==key;});
    return i==rs.end()?nullptr:&*i;
}
std::string utf8(const fs::path& name){
    auto s=name.generic_u8string();return {reinterpret_cast<const char*>(s.data()),s.size()};
}
}
void Document::open(const fs::path& project,const fs::path& path){
    Document d;
    d.root=fs::canonical(project);d.file=fs::canonical(path);
    if(!local(d.file,d.root)||d.file.extension()!=".json")bad("Select a JSON file inside the open project.");
    d.bytes=load(d.file);d.rows=Parse{d.bytes}.parse();
    auto f=d.root/"json_authoring.json";
    if(fs::exists(f)){
        d.schema=fs::canonical(f);if(d.schema!=f)bad("The author schema must not be redirected.");
        d.loaded_schema=load(d.schema);
        const auto src=strict(d.loaded_schema);
        if(integer(src,"schema")!=1)bad("Unsupported authoring schema.");
        auto* docs=get(src,"documents");
        if(docs&&docs->is_object()){
            auto it=docs->as_object().find(utf8(d.file.lexically_relative(d.root)));
            if(it!=docs->as_object().end()){
                const auto& v=it->second;
                if(const auto* nr=get(v,"fields");nr&&nr->is_array())for(const auto& x:nr->as_array()){
                    Rule rule;
                    rule.field=str(x,"path");if(rule.field.empty())bad("Missing rule path.");
                    rule.kind=str(x,"type");rule.label=str(x,"label");rule.unit=str(x,"unit");
                    rule.guard=str(x,"guard");rule.equals=str(x,"equals");
                    if(const auto* q=get(x,"required")){if(!q->is_bool())bad("required must be boolean.");rule.required=q->as_bool();}
                    if(rule.kind=="integer"){
                        rule.min=integer(x,"min");rule.max=integer(x,"max");
                        if(rule.min>rule.max)bad("Invalid number rule range.");
                        if(get(x,"warn_below"))rule.warn_below=integer(x,"warn_below");
                        if(get(x,"warn_above"))rule.warn_above=integer(x,"warn_above");
                        rule.warning_message=str(x,"warning");
                        if(get(x,"default")){
                            rule.seed=integer(x,"default");rule.has_default=true;
                            if(rule.seed<rule.min||rule.seed>rule.max||rule.field.find('*')!=std::string::npos||
                               std::any_of(rule.field.begin(),rule.field.end(),[](unsigned char c){
                                   return !(std::isalnum(c)||c=='/'||c=='_'||c=='-');}))
                                bad("Defaults require an exact create-safe field path and valid range.");
                        }
                    }
                    else if(rule.kind=="reference"){
                        rule.ref_file=str(x,"file");rule.ref_path=str(x,"keys");rule.ref_asset_suffix=str(x,"asset_suffix");rule.require_file=str(x,"require_file");
                        if(const auto* ids=get(x,"allow");ids&&ids->is_array())for(const auto& id:ids->as_array())
                            rule.allowed.push_back(id.as_string());
                    }else bad("Unsupported editable type.");
                    d.rules.push_back(std::move(rule));
                }
                if(const auto* order=get(v,"ordered");order&&order->is_array())for(const auto& group:order->as_array()){
                    std::vector<std::string> names;
                    for(const auto& n:group.as_array())names.push_back(n.as_string());
                    if(names.size()>1)d.ordered.push_back(std::move(names));
                }
            }
        }
    }
    for(const auto& rule:d.rules)if(rule.has_default&&!at(d.rows,rule.field)){
        const auto pos=rule.field.rfind('/');
        d.rows.push_back({rule.field,rule.field.substr(pos+1),"integer",std::to_string(rule.seed),0,0,true});
    }
    *this=std::move(d);
}
const Rule* Document::declared_rule(const Row& row)const{
    for(const auto& r:rules){
        if(!matches(r.field,row.path))continue;
        if(!r.guard.empty()){
            const auto* g=at(rows,parent(row.path)+"/"+pointer(r.guard));
            if(!g || g->kind!="string" || g->text!=r.equals)continue;
        }
        return &r;
    }
    return nullptr;
}
const Rule* Document::rule(const Row& row)const{
    if(row.kind=="object"||row.kind=="array")return nullptr;
    return declared_rule(row);
}
std::vector<Ref> Document::references(const Rule& rule)const{
    const auto path=resolve(root,rule.ref_file);
    auto read=load(path);const auto rs=Parse{read}.parse();
    const auto collection=at(rs,rule.ref_path);
    if(!collection||collection->kind!="object")bad("Referenced collection must be an object.");
    std::vector<Ref> result;
    for(const auto& row:rs){
        if(row.path.empty()||parent(row.path)!=rule.ref_path)continue;
        if(!rule.allowed.empty()&&std::find(rule.allowed.begin(),rule.allowed.end(),row.key)==rule.allowed.end())continue;
        if(!rule.ref_asset_suffix.empty()){
            if(row.kind!="string")continue;
            try{if(resolve(root,row.text).extension()!=fs::path(std::u8string(rule.ref_asset_suffix.begin(),rule.ref_asset_suffix.end())))continue;}
            catch(const std::exception&){continue;}
        }
        if(!rule.require_file.empty()){
            const auto mark=rule.require_file.find("{id}");
            if(mark==std::string::npos||row.key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)continue;
            auto probe=rule.require_file;probe.replace(mark,4,row.key);
            try{if(!fs::is_regular_file(resolve(root,probe)))continue;}
            catch(const std::exception&){continue;}
        }
        result.push_back({row.key,row.key});
    }
    return result;
}
std::vector<Issue> Document::check_input(const Row& row,const std::string& input)const{
    std::vector<Issue> found;
    auto report=[&](std::string m,bool warning=false){found.push_back({row.path,std::move(m),warning});};
    const auto* r=rule(row);
    if(!r){report("This field cannot be changed with the authoring rules.");return found;}
    try {
        if(r->kind=="integer"){
            const auto n=number(input);
            if(n<r->min||n>r->max)
                report("Allowed: "+std::to_string(r->min)+" to "+std::to_string(r->max)+
                       (r->unit.empty()?std::string():" "+r->unit)+".");
            else if((r->warn_below&&n<*r->warn_below)||(r->warn_above&&n>*r->warn_above))
                report(r->warning_message.empty()?"Outside the recommended range.":r->warning_message,true);
        }else{
            const auto refs=references(*r);
            if(std::none_of(refs.begin(),refs.end(),[&](const Ref& f){return f.id==input;}))
                report("The reference is missing or is not a compatible type.");
        }
    }catch(const std::exception& e){report(e.what());}
    return found;
}
std::vector<Issue> Document::audit()const{
    std::vector<Issue> issues;
    for(const auto& row:rows)if(const auto* r=declared_rule(row)){
        const auto edit=staged.find(row.path);
        const auto expected=r->kind=="reference"?"string":"integer";
        if(edit==staged.end()&&row.kind!=expected){
            issues.push_back({row.path,std::string("Expected JSON ")+expected+"; found "+row.kind+".",false});
            continue;
        }
        auto u=check_input(row,edit==staged.end()?row.text:edit->second);
        issues.insert(issues.end(),u.begin(),u.end());
    }
    for(const auto& r:rules)if(r.required){
        const auto prefix=parent(r.field);
        const auto leaf=r.field.substr(r.field.rfind('/')+1);
        for(const auto& row:rows)if(row.kind=="object"&&matches(prefix,row.path)){
            if(!r.guard.empty()){
                const auto* g=at(rows,row.path+"/"+pointer(r.guard));
                if(!g||g->kind!="string"||g->text!=r.equals)continue;
            }
            const auto key=row.path+"/"+leaf;
            if(!at(rows,key))issues.push_back({key,"Required field is absent.",false});
        }
    }
    for(const auto& order:ordered)for(const auto& row:rows){
        if(!matches(order.front(),row.path)||!declared_rule(row))continue;
        const auto base=parent(row.path);std::vector<int64_t> values;bool can_check=true;
        for(const auto& glob:order){
            const auto inner=base+glob.substr(glob.rfind('/'));const auto* q=at(rows,inner);
            if(!q){issues.push_back({inner,"Related timing field is missing.",false});can_check=false;break;}
            const auto edit=staged.find(inner);
            if(edit==staged.end()&&q->kind!="integer"){can_check=false;break;}
            try{values.push_back(number(edit==staged.end()?q->text:edit->second));}
            catch(const std::exception&){can_check=false;break;}
        }
        if(can_check)for(size_t k=1;k<values.size();++k)if(values[k-1]>=values[k]){
            const auto& lo=order[k-1];const auto& hi=order[k];
            issues.push_back({base+hi.substr(hi.rfind('/')),
              lo.substr(lo.rfind('/')+1)+" ("+std::to_string(values[k-1])+") must be less than "+
              hi.substr(hi.rfind('/')+1)+" ("+std::to_string(values[k])+").",false});
        }
    }
    return issues;
}
void Document::set(const Row& row,const std::string& input){
    const auto* r=rule(row);if(!r)bad("This field is read-only; there is no author rule for it.");
    for(const auto& issue:check_input(row,input))if(!issue.warning)bad(issue.message);
    undo_stack.push_back(staged);
    const auto expected=r->kind=="reference"?"string":"integer";
    if(row.kind==expected&&row.text==input)staged.erase(row.path);else staged[row.path]=input;
}
std::string Document::diff()const{
    std::string s;
    for(const auto& [key,value]:staged){
        const auto* r=at(rows,key);if(!r)bad("Lost staged field.");
        s+=key+"\r\n- "+r->text+"\r\n+ "+value+"\r\n\r\n";
    }
    return s.empty()?"No staged edits.":s;
}
bool Document::undo(){if(undo_stack.empty())return false;staged=std::move(undo_stack.back());undo_stack.pop_back();return true;}
void Document::validate()const{
    for(const auto& issue:audit())if(!issue.warning)bad(issue.field+": "+issue.message);
}
void Document::apply(){
    if(staged.empty())return;
    if(fs::canonical(file)!=file||load(file)!=bytes)bad("File changed on disk. Reopen and review first.");
    if(schema.empty()||load(schema)!=loaded_schema)bad("Authoring schema changed. Reopen before applying.");
    validate();
    std::vector<std::tuple<size_t,size_t,std::string>> edit;
    std::vector<std::pair<std::string,std::string>> missing;
    for(const auto& [key,val]:staged){
        const Row& r=*at(rows,key);
        if(r.implicit)missing.emplace_back(key,std::to_string(number(val)));
        else edit.emplace_back(r.begin,r.end-r.begin,rule(r)->kind=="reference"?quote(val):std::to_string(number(val)));
    }
    std::sort(edit.rbegin(),edit.rend());std::string next=bytes;
    for(const auto& [begin,length,value]:edit)next.replace(begin,length,value);
    for(const auto& [key,value]:missing) {
        const auto rs=Parse{next}.parse();
        std::string p=parent(key),v;
        while(!at(rs,p)){
            const auto last=p.rfind('/');
            if(last==p.npos)bad("Cannot create field under a missing root.");
            p=p.substr(0,last);
        }
        // Construct the missing branch once under its deepest existing object.
        const auto parts=segments(key);
        const auto depth=segments(p).size();
        v=value;
        for(size_t i=parts.size()-1;i>depth;--i)v="{"+quote(parts[i])+": "+v+"}";
        const Row& object=*at(rs,p);
        if(object.kind!="object")bad("Cannot create a field under a non-object.");
        const auto found=std::any_of(rs.begin(),rs.end(),[&](const Row& r){return !r.path.empty()&&parent(r.path)==p;});
        next.insert(object.end-1,(found?", ":" ")+quote(parts.at(depth))+": "+v+" ");
    }
    const auto reviewed=Parse{next}.parse();
    for(const auto& [key,value]:staged){
        auto actual=at(reviewed,key);
        if(!actual||actual->text!=(actual->kind=="integer"?std::to_string(number(value)):value))
            bad("Could not verify the staged JSON value.");
    }
    if(load(file)!=bytes)bad("The file changed during Apply.");
    if(!write_file_atomic(file,next)||load(file)!=next)bad("Atomic Apply could not be verified.");
    open(root,file);
}
}
