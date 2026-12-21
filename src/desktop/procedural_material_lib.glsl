// WaterEngine authored kernels. Reference studies are credited in the manifest;
// these compact continuous fields are not upstream GLSL ES scene files.
float wePmHash(vec2 p,float s){
    vec2 q=fract(vec2(p.x*0.1099,p.y*0.1213)+vec2(s*.003125,s*.0078125));
    q+=dot(q,q.yx+19.19);
    return fract((q.x+q.y)*q.x);
}
float wePmValue(vec2 p,float seed){
    vec2 i=floor(p),f=fract(p);
    vec2 u=f*f*(3.-2.*f);
    return mix(mix(wePmHash(i,seed),wePmHash(i+vec2(1.,0.),seed),u.x),
        mix(wePmHash(i+vec2(0.,1.),seed),wePmHash(i+vec2(1.),seed),u.x),u.y);
}
float wePmFbm(vec2 p,float seed){
    const mat2 turn=mat2(.80,.60,-.60,.80);
    float a=wePmValue(p,seed)*.59;
    p=turn*p*2.13+vec2(4.,9.);a+=wePmValue(p,seed+7.)*.27;
    p=turn*p*2.07+vec2(7.,2.);return a+wePmValue(p,seed+19.)*.14;
}
float wePmBand(float x,float width){
    // derivative-free analytic strip for predictable geometry across target sizes
    return 1.-smoothstep(.4*width,width,abs(x));
}
float wePmHump(float width,float r){return exp(-max(0.,r*r)*width);}
float wePmKernel(int id,vec2 uv,float sec,float aspect,float scale,float evolution,float seed,vec2 center){
    const float tau=6.28318530718;
    float phase=float(int(round(sec*240.))%1440)/1440.;
    float a=phase*tau,move=clamp(evolution*.64,0.,1.55);
    vec2 flow=vec2(cos(a),sin(a))*move;
    vec2 p=(uv-center)*vec2(aspect,1.0);
    float r=max(.001,length(p)),angle=atan(p.y,p.x),z=max(.25,scale);
    float field=0.;
    if(id==0){ // damped advancing capillary packet
        float d=r-(.19+.086*flow.y);
        field=sin(d*(79.+71.*z)+sin(a)*.63)*wePmHump(165.,d)*(1.-smoothstep(.59,1.5,r));
    } else if(id==1){ // three overlapping ring cells
        for(int i=0;i<3;++i){
            float j=float(i),k=seed+13.*j;
            vec2 ring=(vec2(wePmHash(vec2(j,2.),k),wePmHash(vec2(4.,j),k))-.5)*.62;
            float u=length(p-ring),v=u-(.11+.051*sin(a+j*1.9)*move);
            field+=sin(v*(84.+28.*z)+2.*cos(a+j))*wePmHump(270.,v)*.30;
        }
    } else if(id==2){ // shoreline foam along a height-like boundary
        float banks=p.y+.125*sin(p.x*7.*z)+.031*flow.y;
        float chips=wePmFbm(vec2(p.x*22.,banks*43.)*z+flow*.9,seed);
        field=wePmBand(banks-.06*chips,.096)*smoothstep(.26,.74,chips)*1.3-.24;
    } else if(id==3){ // simple shallow stream and caustic bed interferometry
        float bed=abs(p.x-.13*sin(p.y*6.*z));
        float wet=1.-smoothstep(.15,.31,bed);
        vec2 q=p*(17.+12.*z)+flow*.55;
        float wav=.47*sin(1.7*q.x+sin(1.1*q.y))+.53*sin(q.y*1.4+sin(q.x*.72));
        field=wet*(.48+wePmBand(wav,.41)*.53)-.25;
    } else if(id==4){ // crown lobes, not a simulated splash
        float height=max(.05,.21+flow.y*.065);
        float rim=r-(height+.03*cos(angle*12.+a)*z);
        float tip=.55+.45*cos(angle*12.+a);
        field=(wePmBand(rim,.065)*tip+.25*wePmBand(rim+.084,.027))-.18;
    } else if(id==5){ // vortex eye and three arm spiral
        float arms=sin(angle*3.+r*(31.+9.*z)+a*2.);
        float hollow=smoothstep(.045,.125,r)*(1.-smoothstep(.47,.94,r));
        field=arms*hollow;
    } else if(id==6){ // soft stratigraphy
        float n=wePmFbm(4.*p*z+flow*.18,seed);
        float strata=sin((p.y+.15*n)*z*36.+1.1*sin(p.x*5.5));
        field=.72*strata+.28*(n*2.-1.);
    } else if(id==7){ // veiled valley inversion bank
        float n=wePmFbm(vec2(p.x*8.,p.y*4.)*z+flow*.21,seed);
        float layer=wePmHump(27.,p.y+.08*flow.y+(n-.5)*.32);
        field=layer*(.4+.6*n)*1.42-.43;
    } else if(id==8){ // cloud-sea bands, orthographic author preview
        vec2 q=vec2(p.x*3.,p.y*7.)*z+flow*.51;
        float cloud=wePmFbm(q,seed),detail=wePmValue(q*2.7+vec2(9.,2.),seed+9.);
        field=(smoothstep(.15,.8,cloud)*.67+detail*.33)*1.45-.68;
    } else if(id==9){ // eroded hills shaped by ridge noise
        vec2 q=p*z*5.4;
        float g=wePmFbm(q+flow*.12,seed);
        float ridge=1.-abs(2.*wePmFbm(q*1.25+vec2(g*2.2,3.),seed+5.)-1.);
        field=(ridge*ridge+.35*g)*1.37-.68;
    } else if(id==10){ // curved warp/weft alternation
        vec2 q=p*(30.+15.*z);
        q+=vec2(.24*sin(q.y*.7),.23*sin(q.x*.73));
        float row=floor(q.y),col=floor(q.x),over=mod(row+col,2.);
        float u=1.-abs(2.*fract(q.x)-1.),v=1.-abs(2.*fract(q.y)-1.);
        field=mix(v,u,over)*(.66+.34*sin(p.x*13.+a))+.20*min(u,v)-.47;
    } else if(id==11){ // radial brushed metal under a local sheen
        float grain=wePmValue(vec2(r*330.*z,angle*2.),seed);
        float lay=wePmBand(sin(angle-p.x*.83+a*.23),.75);
        field=(grain-.43)*.64+lay*.36+(.10*flow.x);
    } else if(id==12){ // lacquer microstructure and changing grazing angle
        float noise=wePmFbm(p*7.3*z,seed)-.5;
        float light=wePmHump(18.,length(p-vec2(flow.x*.19,flow.y*.31)));
        field=.56*noise+light*.91-.43;
    } else if(id==13){ // soft lens halo with gently moving support
        float d=length(p-vec2(flow.x*.15,flow.y*.12));
        float halo=wePmHump(19.*z,d)*.68+wePmBand(d-.27,.11)*.23;
        field=halo-.28;
    } else { // granular edge patina, no temporally white random noise
        float n=wePmFbm(p*vec2(46.,25.)*z+flow*.3,seed);
        float border=smoothstep(.16,.55,r);
        field=(n-.45)*(.37+.63*border)+.15*cos(a)*border;
    }
    return clamp(field,-.91,.91);
}
