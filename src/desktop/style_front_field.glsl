// WaterEngine original world-space field. A single RGBA32F strip per frame.
highp vec4 weStyleTexel(int x){
    return texelFetch(materialParams_styleField,ivec2(x,0),0);
}
highp float weStyleHash(highp vec3 p){
    p=fract(p*0.1031); p+=dot(p,p.yzx+33.33);
    return fract((p.x+p.y)*p.z);
}
highp float weStyleNoise(highp vec3 p){
    highp vec3 i=floor(p), f=fract(p); f=f*f*(3.-2.*f);
    return mix(mix(mix(weStyleHash(i),weStyleHash(i+vec3(1,0,0)),f.x),
                   mix(weStyleHash(i+vec3(0,1,0)),weStyleHash(i+vec3(1,1,0)),f.x),f.y),
               mix(mix(weStyleHash(i+vec3(0,0,1)),weStyleHash(i+vec3(1,0,1)),f.x),
                   mix(weStyleHash(i+vec3(0,1,1)),weStyleHash(i+vec3(1,1,1)),f.x),f.y),f.z);
}
highp float weStyleFbm(highp vec3 p){
    return 0.588*weStyleNoise(p)+0.294*weStyleNoise(p*2.09+vec3(21,5,13))+
           0.118*weStyleNoise(p*4.17+vec3(7,17,8));
}
struct WeStyleWeight{highp vec4 w; highp float edge;};
WeStyleWeight weStyleAt(highp vec3 position){
    highp vec4 ctl=weStyleTexel(0);
    WeStyleWeight outW=WeStyleWeight(vec4(0.),0.);
    outW.w[int(ctl.y)]=1.;
    for(int i=0;i<3;++i){
        if(i>=int(ctl.x))break;
        highp vec4 geom=weStyleTexel(1+i*2), opt=weStyleTexel(2+i*2);
        int index=int(opt.w), from=index/4, to=index%4;
        if(outW.w[from]<.00001)continue;
        highp float dist=length(position-geom.xyz);
        highp float ext=opt.x+opt.y*.5;
        if(dist>=geom.w+ext)continue;
        highp float m=1.;
        if(dist>geom.w-ext){
            highp float j=opt.y>0.? (weStyleFbm(position/max(8.,opt.x*.94))-.5)*opt.y:0.;
            m=1.-smoothstep(geom.w-opt.x,geom.w+opt.x,dist+j);
        }
        m*=smoothstep(0.,max(1.,opt.x*.65),geom.w);
        if(geom.w<=0.)continue;
        outW.edge=max(outW.edge,4.*m*(1.-m)*outW.w[from]*opt.z);
        highp float flow=m*outW.w[from];outW.w[from]-=flow;outW.w[to]+=flow;
    }
    return outW;
}
highp vec3 weStyleRGB(highp float packedRgb){
    int p=int(packedRgb);highp vec3 v=vec3(float(p/65536),float((p/256)%256),float(p%256))/255.;
    return mix(pow((v+.055)/1.055,vec3(2.4)),v/12.92,lessThanEqual(v,vec3(.04045)));
}
highp vec3 weStylePalette(WeStyleWeight f,int kind){
    highp vec3 c=vec3(0.);
    for(int i=0;i<4;++i)if(f.w[i]>.00001)c+=f.w[i]*weStyleRGB(weStyleTexel(7+i)[kind]);
    return c;
}
highp vec3 weStyleInk(WeStyleWeight f,highp vec3 original,int kind,highp float strength){
    highp vec3 tint=weStylePalette(f,kind);
    return mix(original,tint*(.35+.9*dot(original,vec3(.2126,.7152,.0722))),strength)
           + f.edge*(.11+.29*tint);
}
