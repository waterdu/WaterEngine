local panel={{kind='rect',x=0,y=0,w=1,h=1,color='#00000000'}}
local a={{x=-1.24,y=0,z=3,width=.2,opacity=.8},{x=3,y=1,z=-2}}
local b={preset='relay',tick=90,points=a,tail=.1,head=.9,gain=.6,phase=.4}
local function set(q) return engine.set_ui_frame(panel,true,{preview_arena='lab',flow_ribbons=q}) end
local function no(q)
 local ok,err=set(q)
 assert(not ok and err=='invalid_flow_ribbons',err)
end
function on_runner_update()
 assert(engine.flow_ribbons_version()==1)
 assert(set({{preset='relay',tick=0,speed=-1.25}}))
 assert(set({}))
 assert(set({b}))
 no({{preset='missing',tick=0}})
 no({b,b})
 no({b,[3]=b})
 no({b,a=b})
 no({{preset='relay',tick=216001}})
 no({{preset='relay',tick=1.2}})
 no({{preset='relay'}})
 no({{preset='relay',tick=1,tail=.9,head=.8}})
 no({{preset='relay',tick=1,speed=0,phase=.3}})
 no({{preset='relay',tick=1,phase=0/0}})
 no({{preset='relay',tick=1,gain=5}})
 no({{preset='relay',tick=1,points={a[1]}}})
 no({{preset='relay',tick=1,points={a[1],a[1]}}})
 no({{preset='relay',tick=1,points={[1]=a[1],[3]=a[2]}}})
 no({{preset='relay',tick=1,points={a[1],{x=1,y=2,z=3,width=11}}}})
 no({{preset='relay',tick=1,points={a[1],{x=1,y=2,z=3,unknown=true}}}})
 local over={}
 for i=1,25 do over[i]={x=i,y=0,z=0} end
 no({{preset='relay',tick=1,points=over}})
 local many={}
 for i=1,9 do many[i]=b end
 no(many)
end