#include "waterengine/rendering/flat_plate_math.hpp"
#include <iostream>
#include <limits>
namespace f=waterengine::rendering::flat_plate;
int main(){
 unsigned fails=0;
 const auto require=[&](bool x,const char* why){if(!x){++fails;std::cerr<<why<<'\n';}};
 const auto close=[](double a,double b){return std::abs(a-b)<1e-12;};
 f::Lane fixed{};
 const auto id=f::sample(fixed,0,0,1800);
 require(id&&f::uv(*id,{0.,1.},.5625)==f::XY{0.,1.},"identity at portrait bounds");
 f::Lane a{{-30,20,1100,2000},{70,-80,1190,-4000},160};
 const auto start=f::sample(a,0,0,1800),mid=f::sample(a,900,0,1800),end=f::sample(a,1800,0,1800);
 require(start&&mid&&end&&close(mid->offset.x,.032)&&close(end->offset.y,-.128),"independent eased bounded motion");
 require(end&&close(end->zoom,1.304)&&close(end->angle,-6.4*f::rad),"bounded parallax rotation/scale");
 require(end&&f::uv(*end,{.4,.7},.5625)==f::uv(*f::sample(a,1800,0,1800),{.4,.7},.5625),"seek exact");
 require(!f::sample(a,1800,1801,100)&&!f::sample(a,216001,0,1800),"time domain guard");
 require(!f::sample({{0,0,600,0},{},100},1,0,1800),"unbounded zoom rejected");
 require(f::sub_tick(120,4,3)==483&&f::sub_tick(120,2,1)==482&&!f::sub_tick(120,3,1),"canonical shutter grid");
 for(size_t j=0;j<f::names.size();++j){
  f::Effect fx;fx.kind=f::Fx(j);fx.subsamples=4;
  const auto x=f::sample(fx,{.48,.53},321,2),y=f::sample(fx,{.48,.53},321,2);
  require(x&&y&&x->add==y->add&&x->drift==y->drift&&x->coverage==y->coverage&&x->add>=0,"all template seek reproducible");
  fx.intensity=0;const auto z=f::sample(fx,{.4,.8},321,2);
  require(z&&z->add==0&&z->drift==0&&z->coverage==0,"zero intensity identity");
  fx.subsamples=3;require(!f::sample(fx,{.4,.8},321,2),"invalid shutter samples");
 }
 require(!f::sample({}, {std::numeric_limits<double>::quiet_NaN(),.2},10,0),"nonfinite rejection");
 if(fails)return 1;
 std::cout<<"FLAT_PLATE_CORE_OK seven_effects=7 seek=1\n";
}
