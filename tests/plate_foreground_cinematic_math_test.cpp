#include "waterengine/rendering/plate_foreground_math.hpp"
#include "waterengine/rendering/plate_cinematic_transition_math.hpp"
#include <iostream>
#include <limits>
#include <set>
#define CHECK(x) do{if(!(x)){std::cerr<<"W23/24 core failure "<<__LINE__<<": " #x "\n";return 1;}}while(0)
using namespace waterengine::rendering;
int main(){
 const plate::Shot lens{64,36,150,60000,57500,50};
 std::array<uint8_t,64*36> m{};
 std::array<uint16_t,64*36> depth{};
 const auto real=plate::encode_optical_depth(3.,lens);CHECK(real);
 for(unsigned y=1;y<35;++y)for(unsigned x=1;x<63;++x){
  if(x<24||x>31)m[y*64+x]=255;
  depth[y*64+x]=x==12?0:*real;
 }
 const plate_foreground::Patch crop{2,2,62,34,.4,6.,.16,71,145};
 std::array<plate_foreground::Root,200> roots_a,roots_b;
 const auto n=plate_foreground::plant_roots(lens,crop,m,depth,roots_a);CHECK(n>55&&n<=145);
 CHECK(n==plate_foreground::plant_roots(lens,crop,m,depth,roots_b));
 std::set<unsigned> once;
 for(size_t i=0;i<n;i++){
  CHECK(roots_a[i].pixel_x!=12 && roots_a[i].pixel_x!=13 && roots_a[i].pixel_x!=11);
  CHECK(roots_a[i].pixel_x==roots_b[i].pixel_x && roots_a[i].source.z==roots_b[i].source.z && roots_a[i].yaw==roots_b[i].yaw);
  CHECK(once.insert(64*roots_a[i].pixel_y+roots_a[i].pixel_x).second);
 }
 CHECK(plate_foreground::focus_blur(.5,5.,9.)>8&&plate_foreground::focus_blur(5.,5.,9.)==0);
 for(int t=0;t<4;t++){
  const auto x=static_cast<plate_foreground::Weather>(t);
  const auto a=plate_foreground::particle(x,plate_foreground::Tier::high,1,87,251,2.,1.,.5,12.,.9,.4);
  const auto b=plate_foreground::particle(x,plate_foreground::Tier::high,1,87,251,2.,1.,.5,12.,.9,.4);
  CHECK(a&&b&&a->source.x==b->source.x&&a->source.z>=.5&&a->source.z<=12.);
  CHECK(!plate_foreground::particle(x,plate_foreground::Tier::low,32,87,251,2.,1.,.5,12.,.9,.4));
 }
 std::set<double> mid;
 for(int i=0;i<8;i++){
  const plate_cinematic::Record q{static_cast<plate_cinematic::Mode>(i),100,38,121,68};
  const auto a=plate_cinematic::sample(q,.191,.536,.43,991);
  const auto b=plate_cinematic::sample(q,.191,.536,.43,991);
  CHECK(a&&b&&a->mix==b->mix&&a->grain==b->grain&&a->mix>=0&&a->mix<=1&&a->grain!=0);
  mid.insert(a->mix+a->blur_px*.003+a->warm*.9+a->streak*.13+a->offset_u*.03);
  const auto start=plate_cinematic::sample(q,.14,.44,0,992),end=plate_cinematic::sample(q,.14,.44,1,993);
  CHECK(start&&end&&start->mix==0&&end->mix==1&&start->warm==0&&end->warm==0&&end->blur_px==0);
 }
 CHECK(mid.size()==8);
 CHECK(plate_cinematic::film_frame(60)==24&&plate_cinematic::film_frame(63)==25);
 CHECK(plate_cinematic::beat_ticks(120,2)==60u&&!plate_cinematic::beat_ticks(20,2));
 std::cout<<"W23_W24_PURE_ROOTS_WEATHER_AND_8_MODES_OK roots="<<n<<'\n';
}
