
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "waterengine/rendering/authored_sky.hpp"
#include <cassert>
#include <limits>
using namespace waterengine::rendering::authored_sky;
int main(){
 const auto near=[](double a,double b){return std::abs(a-b)<1e-7;};
 auto z=cube_ray(4,.5,.5), x=cube_ray(0,.5,.5), pole=cube_ray(2,.5,.5);
 assert(z&&x&&pole&&z->z==1&&x->x==1&&pole->y==1);
 assert(cube_ray(0,0,.5)==cube_ray(4,1,.5));
 assert(!cube_ray(7,.5,.5)&&!cube_ray(4,-.001,.5));
 auto u=panorama(*z,0), v=panorama(*x,90), p=panorama(*pole,0);
 assert(u&&v&&p&&near(u->u,v->u)&&near(u->u,.5)&&near(u->v,.5)&&near(p->v,0));
 assert(panorama({},0)==std::nullopt);
 for(unsigned face=0;face<6;++face){
   const auto uv=cube_face_uv(*cube_ray(face,.31,.64));
   assert(uv&&uv->face==face&&near(uv->u,.31)&&near(uv->v,.64));
 }
 const auto sample=unpack_radiance((15u<<6)|((16u<<6)<<11)|((14u<<5)<<22));
 constexpr Vec expected{1.,2.,.5};
 assert(sample&&*sample==expected&&!unpack_radiance(31u<<6));

 auto seam=panorama(direction(180,0),0);
 assert(seam&&(near(seam->u,0)||near(seam->u,1)));
 const auto sun=direction(30,9);
 assert(near(disc(sun,sun,.6,.08),1.0)&&disc(direction(32,9),sun,.6,.08)==0);
 auto loop=cache_window(119,120,37,true);
 assert(loop&&loop->a==111&&loop->b==0&&loop->span==9&&near(loop->blend,8.0/9.0));
 assert(cache_window(120,120,37,true)==cache_window(0,120,37,true));
 auto hold=cache_window(200,120,37,false);
 assert(hold&&hold->b==120&&near(hold->blend,1));
 assert(!cache_window(40,0,6,true)&&!cache_window(12,120,0,true));
 const auto snap=[](Vec a){return texel_anchor(a,{1,0,0},{0,1,0},{0,0,1},32,1024);};
 assert(snap({.001,-.001,10})==snap({.003,.002,10}));
 assert(snap({.019,.002,10})->x==.03125);
 assert(!texel_anchor({0,0,0},{1,0,0},{1,0,0},{0,0,1},32,1024));
}

