// View-dependent sky in world space. March a finite layer of condensate;
// the second density sample follows the key light for silver linings.
sampler2D Panorama : register(s0);
sampler2D Noise : register(s1);
float4 Frame : register(c1);
float4 Projection : register(c2);
float4 Grade : register(c4);
float4 Sun : register(c6);
float4 Sky : register(c7);
float4 Right : register(c8);
float4 Up : register(c9);
float4 Forward : register(c10);
float4 Climate : register(c13);
float4 Air : register(c14);

float volume(float3 p) {
    float3 base=floor(p), f=frac(p);
    f=f*f*(3-2*f);
    float2 at=(base.xy+f.xy+float2(37,17)*base.z+.5)/256.;
    float2 slices=tex2Dlod(Noise,float4(at,0,0)).rg;
    return lerp(slices.r,slices.g,f.z);
}
float cloud(float3 p) {
    float shape=volume(p*.69)*.59 + volume(p*1.67+17)*.27 + volume(p*4.1+39)*.14;
    return saturate((shape-.75+.46*Sun.w)*5.7);
}
float4 main(float2 uv:TEXCOORD0):COLOR0 {
    float3 ray=normalize(Right.xyz*((uv.x*2-1)*Projection.z)+Up.xyz*((1-uv.y*2)*Projection.w)+Forward.xyz);
    if(Sky.z>.5) {
        float2 pano=float2(atan2(ray.z,ray.x)*.159154943+.5,acos(clamp(ray.y,-1,1))*.318309886);
        return float4(tex2D(Panorama,pano).rgb*Sky.y,Grade.z);
    }
    float night=step(3.5,Climate.x), dawn=1-step(1.5,Climate.x);
    float dusk=1-step(.5,abs(Climate.x-3)), twilight=dawn+dusk;
    float sunDot=saturate(dot(ray,Sun.xyz));
    float low=exp(-max(0,ray.y)*4.8);
    float storm=smoothstep(.5,.96,Sun.w);
    float3 warm=lerp(float3(1,.49,.23),float3(1,.68,.49),dawn);
    float3 zenith=lerp(float3(.116,.36,.67),float3(.19,.22,.47),twilight);
    float3 horizon=lerp(float3(.77,.875,.96),warm,twilight*(.48+.5*sunDot));
    zenith=lerp(zenith,float3(.23,.32,.43),storm);
    horizon=lerp(horizon,float3(.66,.73,.79),storm);
    zenith=lerp(zenith,float3(.014,.026,.081),night);
    horizon=lerp(horizon,float3(.18,.242,.39),night);
    float3 light=lerp(lerp(float3(1,.94,.79),warm,twilight),float3(.57,.78,1),night);
    float3 color=lerp(zenith,horizon,low);
    float2 starUV=ray.xz/(max(ray.y,0)+.42)*213;
    float2 seed=tex2Dlod(Noise,float4((floor(starUV)+.5)/256,0,0)).rg;
    float star=smoothstep(.973,1,seed.x)*saturate(1-length(frac(starUV)-(.23+.52*seed.y))*4);
    color+=star*night*.83*smoothstep(0,.22,ray.y);
    float disk=smoothstep(.99954,.99962,sunDot);
    float glare=.3*pow(sunDot,10)+.56*pow(sunDot,94);
    color+=light*(disk+(1-night*.62)*glare)*(1-.85*storm);
    float elevation=max(ray.y+.065,.09);
    float3 wind=float3(Frame.x*Sky.x,0,Frame.x*Sky.x*.31);
    float3 cloudBase=lerp(float3(.46,.60,.75),float3(.37,.32,.46),twilight);
    cloudBase=lerp(cloudBase,float3(.2,.265,.35),storm);
    cloudBase=lerp(cloudBase,float3(.05,.072,.14),night);
    float3 bright=light*lerp(1.10,.43,night)*(1-storm*.47);
    float transmit=1;
    float3 scattering=0;
    float jitter=tex2Dlod(Noise,float4(uv*float2(7,4),0,0)).b;
    [loop] for(int i=0;i<9;i++) {
        float h=(i+.40+.2*jitter)/9;
        float3 p=ray*((2+h*1.35)/elevation)+wind;
        float density=cloud(p)*saturate(5*h)*saturate(4*(1-h));
        float shade=cloud(p+Sun.xyz*.48)*(1-h);
        float lit=saturate(.68+h*.48-shade*.91);
        float rim=pow(sunDot,8)*(1-density)*.38;
        float a=1-exp(-density*.38/elevation);
        scattering+=transmit*a*(lerp(cloudBase,bright,lit)+bright*rim);
        transmit*=1-a;
        if(transmit<.025) break;
    }
    float fade=smoothstep(-.065,.115,ray.y);
    color=lerp(color,scattering+transmit*color,fade);
    color=lerp(color,horizon,saturate(Climate.w*(low+.26)));
    color=lerp(horizon,color,smoothstep(-.19,.04,ray.y));
    return float4(saturate(color*Sky.y+(jitter-.5)/255),1);
}
