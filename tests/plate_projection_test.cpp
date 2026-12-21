
#include "waterengine/rendering/plate_projection.hpp"
#include <cmath>
#include <iostream>
#include <limits>
using namespace waterengine::rendering::plate;
#define CHECK(q) do{ if(!(q)){std::cerr<<"FAIL "<<__LINE__<<": " #q "\n"; return 1;} }while(0)
int main(){
    const Shot s{960,540,150,60000,57000,0};
    CHECK(valid(s)&&extent_matches(s,960,540,518400)&&!extent_matches(s,540,960,518400));
    CHECK(!valid({1,1,0,900,2048,0})&&decode_z_m(0,s)==0);
    CHECK(encode_optical_depth(.15,s)==1&&encode_optical_depth(60,s)==65535);
    CHECK(!encode_optical_depth(NAN,s)&&!encode_optical_depth(std::numeric_limits<double>::infinity(),s));
    const auto a=encode_optical_depth(2.0,s),b=encode_optical_depth(8.0,s);
    CHECK(a&&b&&*a<*b&&std::abs(decode_z_m(*a,s)-2)<.00047);
    const auto n=back_project({610.5,210.5},*a,s), f=back_project({610.5,210.5},*b,s);
    CHECK(n&&f&&!back_project({610.5,210.5},0,s));
    const auto neutral=project(*n,s,{});
    CHECK(neutral&&std::abs(neutral->x-610.5)<1e-9&&std::abs(neutral->y-210.5)<1e-9);
    const auto c=sample(Motion::truck,80,80,0,120);
    const auto c2=sample(Motion::truck,80,80,0,120);
    CHECK(c&&c2&&c->translation_mm.x==c2->translation_mm.x);
    const auto cn=project(*n,s,*c), cf=project(*f,s,*c);
    CHECK(cn&&cf&&610.5-cn->x>3.8*(610.5-cf->x));
    const auto dolly=project(*n,s,*sample(Motion::dolly,100,120,0,120));
    const auto zoom=project(*n,s,*sample(Motion::optical_zoom,100,120,0,120));
    CHECK(dolly&&zoom&&dolly->x>neutral->x&&zoom->x>neutral->x);
    CHECK(!sample(Motion::dolly,101,12,0,120)&&!sample(Motion::dolly,0,12,20,20));
    CHECK(!project(*n,s,Camera{.translation_mm={76,0,0}}));
    CHECK(span(0,0,120)==0&&span(60,0,120)==.5&&span(120,0,120)==1);
    CHECK(surface_triangle(s,*a,+1u+*a,+2u+*a));
    CHECK(!surface_triangle(s,*a,*b,*a)&&!surface_triangle(s,*a,0,*a));
    const auto w=leaf_wind(70,0,*n,.5);
    CHECK(w==leaf_wind(70,0,*n,.5)&&w!=leaf_wind(70,3,*n,.5)&&leaf_wind(70,3,*n,0)==0);
    CHECK(!project({0,0,.10},s,{}));
    std::cout<<"W20_PLATE_CORE_TEST_OK\n";
}
