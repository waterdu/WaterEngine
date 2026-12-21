const float wePlateSkyPi=3.14159265359;
vec3 wePlateWorldRay(vec3 localRay) {
    return normalize(materialParams.relightRight*localRay.x+
        materialParams.relightUp*localRay.y+materialParams.relightBack*localRay.z);
}
float wePlateDirectionNoise(vec3 v) {
    return fract(sin(dot(v,vec3(93.989,67.345,19.734)))*41643.37);
}
vec3 wePlateOpticalSky(vec3 upRay) {
    vec3 d=normalize(upRay);
    vec4 o=materialParams.relightOptic;
    float az=atan(d.x,d.z);
    // A bounded authoring calibration for a down-tilted plate; panorama,
    // silhouette and reflected rays all use the same optical remap.
    float alt=clamp(asin(clamp(d.y,-1.,1.))-materialParams.relightHorizonShift,-1.56,1.56);
    float y=sin(alt);
    float skyU=fract(.5+(az-o.z)/(2.0*wePlateSkyPi));
    float v=.5-alt/wePlateSkyPi;
    vec3 haze=materialParams.relightHorizon.rgb;
    vec3 ground=materialParams.relightShade.rgb;
    vec3 hdr=textureLod(materialParams_relightSky,vec2(skyU,v),0.0).rgb;
    float lit=max(.11,o.x);
    vec3 c=mix(haze*clamp(lit*.72,.11,1.0),hdr*lit*o.w,smoothstep(-.22,.16,y)*.83+.15);
    c=mix(c,haze*clamp(lit,.16,1.43),exp(-max(0.,y)*8.5)*clamp(o.y*4.8,0.,.64));
    vec3 sun=materialParams.relightSun.xyz;
    float bead=max(0.0,dot(d,sun));
    float visible=smoothstep(-.052,.031,sun.y)*smoothstep(-.014,.060,d.y);
    float aureole=(pow(bead,22.)*.18+pow(bead,243.)*.83)*materialParams.relightSun.w*visible;
    float disk=smoothstep(.99924,.99965,bead)*visible*materialParams.relightSun.w;
    vec3 tint=mix(vec3(.92,.32,.12),vec3(1.0,.85,.61),smoothstep(.02,.36,sun.y));
    c+=tint*(aureole+disk*1.66);
    float night=materialParams.relightShade.w;
    if(night>.001&&y>.008){
        vec3 dome=vec3(sin(az)*cos(alt),y,cos(az)*cos(alt));
        vec3 coord=dome/max(abs(dome.x),max(abs(dome.y),abs(dome.z)))*154.0;
        vec3 cell=floor(coord),r=fract(coord)-.5;
        vec3 point=(vec3(wePlateDirectionNoise(cell+1.1),wePlateDirectionNoise(cell-2.9),
            wePlateDirectionNoise(cell+4.7))-.5)*.54;
        float stars=step(.989,wePlateDirectionNoise(cell))*(1.0-smoothstep(.045,.20,length(cross(r-point,dome))));
        c+=vec3(.70,.82,1.)*stars*night*.40*smoothstep(.01,.21,y);
        vec3 moon=normalize(vec3(-sun.x,max(.066,-sun.y)*.75+.08,-sun.z));
        float mDot=max(0.0,dot(d,moon));
        c+=vec3(.46,.64,.92)*(smoothstep(.99955,.99983,mDot)*.47+pow(mDot,196.)*.17)*night;
    }
    float ridgeV=(.292-alt)/.78;
    vec4 ridge=textureLod(materialParams_relightRidge,vec2(skyU,clamp(ridgeV,.0002,.9998)),0.0);
    float opacity=ridge.a*materialParams.relightHorizon.w*smoothstep(-.53,-.31,alt);
    float slopes=2.0*ridge.b-1.0;
    float backlight=.37+.63*max(0.0,slopes*.78-sun.x*.28+.35);
    vec3 rock=mix(ground*.43+haze*.035,ground*.99+haze*.17,ridge.r)*(.26+lit*.69);
    rock*=mix(.52,1.32,backlight);
    float depth=smoothstep(.14,.95,ridge.g);
    rock=mix(rock,haze*lit*(.73+.27*night),clamp(.10+depth*.53+o.y*1.25,0.,.91));
    return max(vec3(0.),mix(c,rock,opacity));
}
