#include "waterengine/rendering/cloud_sea.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace waterengine::rendering::cloud_sea;
#define CHECK(x) do { if(!(x)) { std::cerr<<"cloud sea check failed "<<__LINE__<<": "<<#x<<"\n";return 1; } }while(false)
int main(){
    Layer l;
    const auto bv=budget(l,3);
    const auto near=grid(l,false), far=grid(l,true);
    CHECK(near.vertices.size()==bv.near_vertices&&far.vertices.size()==bv.far_vertices);
    CHECK(near.indices.size()==3u*bv.near_triangles&&far.indices.size()==3u*bv.far_triangles&&bv.fog_triangles==6);
    CHECK(*std::max_element(far.indices.begin(),far.indices.end())<far.vertices.size());
    const unsigned n=l.near_grid, sides=4u*n;
    for(unsigned i=0;i<sides;++i){
        const auto k=i%n;
        const auto j=i/n==0?k:i/n==1?k*(n+1)+n:i/n==2?n*(n+1)+n-k:(n-k)*(n+1);
        CHECK(far.vertices[i]==near.vertices[j]);
    }
    CHECK((budget(Layer{},4).near_vertices==0));
    auto bad=l;bad.outer_radius_m=l.near_radius_m;
    CHECK(!sample(bad,{0,0,0},10,{})&&grid(bad,false).vertices.empty());
    CHECK(!sample(l,{19000,0,0},0,{})&&!sample(l,{0,0,0},216001,{}));
    CHECK(!sample(l,{0,0,0},10,{},18,9)&&!sample(l,{0,0,0},10,{},17,0));
    Bump ring;ring.center={1050,0,-5000};ring.peak_tick=1027;
    auto initial=sample(l,{-.01,450,77},990,ring,700,1030);
    const auto middle=sample(l,{0.01,450,77},1027,ring,700,1030);
    sample(l,{500,150,-10009},1900,ring,700,1030);
    const auto repeated=sample(l,{-.01,450,77},990,ring,700,1030);
    CHECK(initial&&middle&&repeated&&initial->time==repeated->time&&initial->day_to_night==repeated->day_to_night
        &&initial->bump_weight==repeated->bump_weight&&middle->bump_weight==1&&middle->day_to_night<1&&middle->day_to_night>.9);
    CHECK(std::abs(middle->x-initial->x-.02)<1e-9);
    CHECK(displacement(ring,ring.center,1)<-1.&&std::abs(displacement(ring,{ring.center.x+ring.radius*ring.band_ratio,0,ring.center.z},1)-ring.amplitude)<1e-8);
    CHECK(displacement(ring,{ring.center.x+ring.radius+1,0,ring.center.z},1)==0);
    CHECK(displacement(ring,ring.center,std::numeric_limits<double>::quiet_NaN())==0);
    std::cout<<"CLOUD_SEA_GRID_TICK_BUDGET_OK "<<bv.near_triangles<<" "<<bv.far_triangles<<"\n";
}
