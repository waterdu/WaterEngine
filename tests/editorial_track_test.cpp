#include "waterengine/ui/editorial_track.hpp"
#include <iostream>
#define REQUIRE(x) do{if(!(x)){std::cerr<<"editorial check "<<__LINE__<<" "<<#x<<"\n";return 1;}}while(0)
int main(){
    using namespace waterengine::ui::editorial;
    constexpr Card c{{3,110},{"一隅小园","照水庭","松影入庭"},5,15,18,5};
    REQUIRE(valid(c));
    REQUIRE(!title(c,2)&&!title(c,110));
    REQUIRE(title(c,3)->visible==1&&title(c,3)->opacity==0.f);
    REQUIRE(title(c,18)->prefix[0]=="一隅小园"&&title(c,18)->visible==4);
    REQUIRE(title(c,21)->visible==4&&title(c,23)->prefix[1]=="照");
    REQUIRE(title(c,90)->visible==11&&title(c,108)->opacity<title(c,90)->opacity);
    REQUIRE(title(c,31)->prefix==title(c,31)->prefix);
    REQUIRE(prefix("e\xcc\x81" "原",1)=="e\xcc\x81");
    REQUIRE(!measure("\xE0\x80\xAC")&&!measure("\xED\xA0\x80")&&!measure("\xF4\x90\x80\x80")&&!measure("Hello\n"));
    auto bad=c;bad.ticks.end=35;REQUIRE(!valid(bad));bad=c;bad.safe_percent=0;REQUIRE(!valid(bad));
    REQUIRE(fits({64,36,1152,648},1280,720,5));
    REQUIRE(fits({96,54,1728,972},1920,1080,5));
    REQUIRE(fits({192,108,3456,1944},3840,2160,5));
    REQUIRE(!fits({63,35,1152,648},1280,720,5)&&!fits({95,54,1728,972},1920,1080,5));
    constexpr std::array ch{Chapter{101,0,68},Chapter{102,120,188},Chapter{103,240,311}};
    REQUIRE(valid_chapters(ch,480));
    REQUIRE(chapter_seek(ch,102,false)==120u&&chapter_seek(ch,102,true)==188u&&!chapter_seek(ch,88,true));
    auto repeat=ch;repeat[2].id=repeat[1].id;REQUIRE(!valid_chapters(repeat,480));
    const std::array verses{Verse{{0,20},"往里走","Into the gallery"},Verse{{28,80},"停一停","Pause here"}};
    REQUIRE(valid_verses(verses,480));
    REQUIRE(subtitle(verses,20,Locale::both)[0].empty());
    REQUIRE(subtitle(verses,29,Locale::both)[0]=="停一停"&&subtitle(verses,29,Locale::both)[1]=="Pause here");
    REQUIRE(subtitle(verses,29,Locale::chinese)[1].empty()&&subtitle(verses,29,Locale::off)[0].empty());
    REQUIRE(subtitle(verses,29,Locale::english)[1]=="Pause here"&&subtitle(verses,29,Locale::english)[0].empty());
    auto overlap=verses;overlap[1].ticks.begin=18;REQUIRE(!valid_verses(overlap,480));
    std::cout<<"W25_PURE_EDITORIAL_TICK_UTF8_SAFEAREA_AND_CHAPTERS_OK\n";
}
