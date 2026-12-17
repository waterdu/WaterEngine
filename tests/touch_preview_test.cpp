#include "../src/desktop/touch_preview.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
using namespace waterengine::runner::touch_preview;
namespace {
void require(bool b,const char* label){if(!b)throw std::runtime_error(label);}
constexpr std::string_view example=R"({
 "schema":1, "orientation":"landscape", "dead_zone_permille":160, "gutter_permille":18,
 "modes":{"menu":"nav","versus":"fight","practice":"fight","online":"fight","paused":"nav","result":"nav"},
 "layouts":{"fight":["fighter"],"nav":["navigation"]},
 "groups":{"fighter":[{"id":"m","action":"move","x":150,"y":700,"radius":140},{"id":"b","action":"b","x":830,"y":700,"radius":75},
  {"id":"j","action":"jump","x":920,"y":820,"radius":60}],
  "navigation":[{"id":"ok","action":"confirm","x":900,"y":825,"radius":60}]}
})";
}
int main(){
 try{
    const auto l=parse(example);
    Controller c(l);
    c.place(Mode::practice,1280,720,{});
    require(c.pads().size()==3,"practice pads");
    const auto m=c.pads()[0],b=c.pads()[1],j=c.pads()[2];
    require(c.down(1,m.center,true) && c.take().x==0,"joystick neutral");
    require(c.move(1,{m.center.x+m.radius*2,m.center.y}),"stick retained outside");
    require(c.down(2,b.center,true),"second finger presses B");
    auto k=c.take();
    require(k.x==127 && k.z==0 && k.held==2 && k.pressed==2,"simultaneous analog and B");
    require(c.down(3,b.center,true), "same action with second owner");
    c.take();
    c.up(2);
    k=c.take();
    require(k.x==127 && k.held==2 && k.released==0,"release of an alias must not cancel live B");
    c.up(3);c.up(1);k=c.take();
    require(k.x==0 && k.held==0 && k.released==2,"B edge latched and joystick cleared");
    c.down(4,j.center,true);c.up(4);k=c.take();
    require(k.held==0 && k.pressed==16 && k.released==16,"jump tap survives one fixed tick");
    c.down(5,{600,330},true); c.down(6,{700,330},true);
    c.move(6,{600+100*std::exp2(1.f/6.f),330});k=c.take();
    require(std::abs(k.notches-1.f)<.00003f && k.dx==0 && k.held==0,"two contact pinch is not orbit or attack");
    c.up(5);c.up(6);
    require(std::abs(c.wheel(1.f)-k.notches)<.00003f && std::abs(c.take().notches-k.notches)<.00003f,"mouse wheel uses same pinch curve");
    c.down(1,m.center,true);c.move(1,{m.center.x,m.center.y-m.radius});c.down(2,b.center,true);
    c.place(Mode::paused,1280,720,{});
    k=c.take();
    require(!c.owns(1) && !c.owns(2) && k.x==0 && k.z==0 && k.pressed==0,"modal clears captured input");
    require(c.pads().size()==1,"pause navigation");
    c.down(8,c.pads()[0].center,false);
    require(c.take().nav==16,"menu touch confirm");
    c.place(Mode::practice,1920,720,{57,31,44,24});
    require(c.pads().front().center.x-c.pads().front().radius>57,"safe-area inset");
    c.place(Mode::practice,1280,720,{1000,700,280,20});
    require(c.pads().empty(),"too small safe rect does not place pads");
    bool bad=false;try{parse("{\"schema\":2}");}catch(const std::runtime_error&){bad=true;}
    require(bad,"invalid schema rejected");
    auto invalid=std::string(example);const auto pos=invalid.find("\"radius\":140");
    invalid.replace(pos,12,"\"radius\":999");
    bad=false;try{parse(invalid);}catch(const std::runtime_error&){bad=true;}
    require(bad,"invalid radius rejected");
    std::cout<<"TOUCH_PREVIEW positive and negative cases passed\n";
    return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
