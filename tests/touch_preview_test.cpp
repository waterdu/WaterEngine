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
    auto authored=std::string(example);
    authored.insert(authored.find("\"modes\""),R"("floating_move":{"width":667,"height":602,"eight_way":true},)");
    const auto posMove=authored.find("\"action\":\"move\"");
    authored.insert(posMove,R"("anchor":"bottom_left","icon":"demo/move",)");
    const auto floating=parse(authored);
    Controller mobile(floating);
    mobile.place(Mode::practice,1920,720,{54,18,44,24});
    require(mobile.pads()[0].icon=="demo/move" && std::abs(mobile.pads()[0].center.x-(54.f+678.f*.158f))<.02f,"short-edge anchor/registered image id");
    const auto pad=mobile.pads()[0];
    const Point start{365,567};
    require(std::hypot(start.x-pad.center.x,start.y-pad.center.y)>pad.radius,"outside legacy circle");
    require(mobile.down(10,start,true) && mobile.stick_owned(10) && mobile.take().x==0,"off-base capture begins neutral");
    require(mobile.center(0).x==start.x && mobile.center(0).y==start.y,"bottom left region floats to press");
    mobile.move(10,{start.x+8,start.y-8});k=mobile.take();
    require(k.x==0&&k.z==0&&mobile.stick().x>0,"visual knob tracks inside dead zone but no movement");
    mobile.down(11,{230,620},true);mobile.move(11,{240,630});
    require(!mobile.stick_owned(11)&&mobile.take().dx==0,"second thumb in area is consumed, not an orbit");
    mobile.move(10,{810,202});mobile.down(12,mobile.pads()[2].center,true);
    k=mobile.take();
    require(k.x==90&&k.z==-90&&k.pressed==16&&k.held==16,"eight-way displacement and right-hand jump");
    require(std::abs(std::hypot(mobile.stick().x,mobile.stick().y)-pad.radius)<.01f,
            "clamp thumb only, retain initial press despite leaving region");
    require(mobile.center(0).x==start.x,"hand grip retains press origin");
    mobile.up(10);k=mobile.take();
    require(k.x==0&&k.z==0&&k.held==16&&mobile.center(0).x==pad.center.x,"release restores base, other pointer survives");
    mobile.up(11);mobile.up(12);
    require(!mobile.down(13,{20,640},true),"respect actual cutout before camera routing");
    require(mobile.down(14,{365,220},true)&&!mobile.stick_owned(14),"left upper screen free for camera");
    mobile.move(14,{380,230}); k=mobile.take();
    require(k.dx==15&&k.dy==10&&k.x==0,"off-area drag reserved for orbit");
    mobile.place(Mode::practice,1920,720,{55,19,44,24});
    require(!mobile.owns(14)&&mobile.take().dx==0,"insets update cancels pointer");
    auto malformed=authored;
    malformed.replace(malformed.find("demo/move"),9,"../move");
    bad=false;try{parse(malformed);}catch(const std::runtime_error&){bad=true;}
    require(bad,"icon path traversal rejected");
    malformed=authored;malformed.replace(malformed.find("\"height\":602"),12,"\"height\":9999");
    bad=false;try{parse(malformed);}catch(const std::runtime_error&){bad=true;}
    require(bad,"invalid floating extent rejected");
    std::cout<<"TOUCH_PREVIEW positive and negative cases passed\n";
    return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
