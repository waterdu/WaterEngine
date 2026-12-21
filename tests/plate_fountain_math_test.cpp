#include "waterengine/rendering/plate_fountain_math.hpp"
#include <iostream>
using namespace waterengine::rendering::plate_fountain;
#define CHECK(x) do {if(!(x)){std::cerr<<"W22 pure line "<<__LINE__<<": " #x "\n";return 1;}}while(0)
int main(){
 Jet j{{1,2,1.2},{2,0,0},.82,.12,36,177,8,28,32,84,2,{{{10,32},{36,99}}}};
 CHECK(valid(j));std::array<Flight,max_windows> s{};
 CHECK(visible_spans(j,10,s)==0);
 CHECK(visible_spans(j,12,s)==1&&s[0].tail==0&&s[0].head>0);
 CHECK(visible_spans(j,42,s)==2&&s[0].head>s[1].head&&s[0].tail>s[1].head);
 CHECK(visible_spans(j,135,s)==0);
 CHECK(std::abs(arc(j,0).z-1.2)<1e-10&&std::abs(arc(j,1).z)<1e-10&&arc(j,.5).z>arc(j,0).z);
 const auto q=surface(j,.52,48),same=surface(j,.52,48),next=surface(j,.52,49);
 CHECK(q.position.x==same.position.x&&q.radius==same.radius&&q.radius!=next.radius);
 CHECK(length(ring_vertex(q,0,8)-ring_vertex(q,8,8))==0);
 CHECK(!impact_ripple(j,45)&&impact_ripple(j,46)&&impact_ripple(j,50));
 CHECK(impact_ripple(j,46)->radius<impact_ripple(j,50)->radius);
 unsigned types[3]{};
 for(unsigned t=0;t<200;++t)for(unsigned i=0;i<max_drops_per_jet;++i)if(auto x=sample_drop(j,i,t)){
  const auto repeat=sample_drop(j,i,t);
  CHECK(x->radius>0&&repeat&&x->center.z==repeat->center.z&&x->center.z>=j.impact.z-.0141);++types[x->kind];
 }
 CHECK(types[0]>0&&types[1]>0&&types[2]>0);
 CHECK(!sample_drop(j,max_drops_per_jet,64)&&!sample_drop(j,1,999)&&!impact_ripple(j,999));
 j.windows[1].begin=28;CHECK(!valid(j));j.windows[1].begin=36;j.droplets=33;CHECK(!valid(j));
 std::cout<<"W22_PURE_JET_SEEK_SPRAY_IMPACT_OK "<<types[0]<<','<<types[1]<<','<<types[2]<<'\n';
}
