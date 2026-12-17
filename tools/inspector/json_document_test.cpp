#include "json_document.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
namespace fs=std::filesystem;
using inspector::author::Document;
void need(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
void put(const fs::path& path,std::string_view bytes){
    std::ofstream f(path,std::ios::binary);f<<bytes;need(bool(f),"fixture write failed");
}
const inspector::author::Row& row(const Document& d,std::string_view path){
    auto i=std::find_if(d.rows.begin(),d.rows.end(),[&](const auto& a){return a.path==path;});
    if(i==d.rows.end())throw std::runtime_error("Fixture field missing.");return *i;
}
template<class Callback>void reject(Callback&& callback){
    try{callback();}catch(const std::runtime_error&){return;}
    throw std::runtime_error("Expected rejection.");
}
int wmain(int argc,wchar_t** argv){
    if(argc!=2)return 2;
    try{
        const auto p=fs::canonical(argv[1]);
        fs::create_directories(p/"assets");
        const auto data=p/"data.json";
        const auto cfg=p/"json_authoring.json";
        const std::string original="{\n  \"amount\": 5, \"reference\": \"x\", \"timing\": {\"start\": 2, \"end\": 4},\n  \"unknown\": [1.25e-3, {\"weird/key\":true}], \"misc\": {\"untouched\": null}\n}\n";
        put(data,original);
        put(p/"catalog.json",R"({"entries":{"x":"assets/one.wav","z":"assets/two.wav","wrong":"assets/bad.png"}})");
        put(p/"assets/one.wav","a");put(p/"assets/two.wav","b");put(p/"assets/bad.png","c");
        put(cfg,R"({"schema":1,"documents":{"data.json":{"fields":[
            {"path":"/amount","type":"integer","label":"HP","min":1,"max":20,"warn_above":16},
            {"path":"/timing/start","type":"integer","min":1,"max":10},
            {"path":"/timing/end","type":"integer","min":1,"max":10},
            {"path":"/misc/play/rate","type":"integer","min":10,"max":400,"default":100},
            {"path":"/reference","type":"reference","file":"catalog.json","keys":"/entries","asset_suffix":".wav"}
        ],"ordered":[["/timing/start","/timing/end"]]}}})");
        Document d;d.open(p,data);
        need(row(d,"/unknown/0").text=="1.25e-3","decimal did not browse unchanged");
        need(row(d,"/unknown/1/weird~1key").kind=="bool","pointer escaped incorrectly");
        need(row(d,"/misc/play/rate").implicit,"missing default not shown");
        reject([&]{d.set(row(d,"/unknown/0"),"999");});
        reject([&]{d.set(row(d,"/amount"),"21");});
        reject([&]{d.set(row(d,"/reference"),"wrong");});
        d.set(row(d,"/timing/start"),"4");reject([&]{d.apply();});need(d.undo(),"undo failed");
        need(d.check_input(row(d,"/amount"),"21").size()==1 &&
             !d.check_input(row(d,"/amount"),"21").front().warning,"out-of-range issue not hard");
        need(d.check_input(row(d,"/amount"),"17").size()==1 &&
             d.check_input(row(d,"/amount"),"17").front().warning,"soft advice marked hard");
        put(data,R"({"amount":"5","reference":"x","timing":{"start":2,"end":4},"misc":{}})");
        d.open(p,data);
        auto existing=d.audit();
        need(std::any_of(existing.begin(),existing.end(),[](const auto& i){return i.field=="/amount"&&!i.warning;}),
            "wrong type written by hand not audited");
        d.set(row(d,"/amount"),"5");d.apply();
        need(row(d,"/amount").kind=="integer","wrong type was not repaired as an integer");
        put(data,original);d.open(p,data);
        d.set(row(d,"/amount"),"17");d.validate();need(d.undo(),"soft value did not stage");
        d.set(row(d,"/amount"),"9");
        d.set(row(d,"/reference"),"z");
        d.set(row(d,"/misc/play/rate"),"120");
        need(d.bytes==original,"staging changed source bytes");
        put(data,original+" ");reject([&]{d.apply();});
        put(data,original);d.apply();
        need(row(d,"/amount").text=="9"&&row(d,"/reference").text=="z"&&
             row(d,"/misc/play/rate").text=="120","Apply readback failed");
        need(d.bytes.find("\"unknown\": [1.25e-3, {\"weird/key\":true}]")!=d.bytes.npos,"unknown bytes changed");
        put(p/"invalid.json",R"({"dup":1,"dup":2})");
        reject([&]{d.open(p,p/"invalid.json");});
        std::cout<<"JSON_AUTHOR_DOCUMENT_POSITIVE_NEGATIVE_OK\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
