float4 Lighting:register(c91);
float4 SurfaceSettings:register(c92);
// Distances in km. A curved horizon, a sun-lit cumulus layer and higher
// cirrus share one atmosphere. All procedural textures are local.
sampler2D Panorama:register(s0);
sampler2D Noise:register(s1);
sampler2D PriorSky:register(s3);
float4 Size:register(c0);
float4 Frame:register(c1);
float4 Projection:register(c2);
float4 Sun:register(c6);
float4 Sky:register(c7);
float4 Right:register(c8);
float4 Up:register(c9);
float4 Forward:register(c10);
float4 Climate:register(c13);
row_major float4x4 PrevSkyProjection:register(c80);
float4 History:register(c84);

float sample3(float3 p) {
    float3 cell=floor(p), f=frac(p);f=f*f*(3-2*f);
    float2 q=(cell.xz+f.xz+float2(37,17)*cell.y+.5)/256.;
    float2 slices=tex2Dlod(Noise,float4(q,0,0)).rg;
    return lerp(slices.x,slices.y,f.y);
}
float profile(float3 p,float h) {
    float2 wind=Frame.x*Sky.x*float2(1,.327);
    p.xz+=wind;
    float field=sample3(p*.37);
    float shape=sample3(p*1.62+5.65);
    float vapour=.48*field+.37*shape+.15*sample3(p*4.6+27.);
    float heightMask=smoothstep(-.03,.16,h)*(1.-smoothstep(.37+.34*shape,1.,h));
    return saturate((vapour-.73+.46*Sun.w)*6.3)*heightMask;
}
float density(float3 p,float h) {
    float d=profile(p,h);
    if(d<.0001)return 0;
    float3 q=p*7.4;q.xz+=Frame.x*Sky.x*float2(5,2);
    float fractal=.62*sample3(q)+.26*sample3(q*2.43+4.7)+.12*sample3(q*5.32-12.);
    return saturate(d+(fractal-.53)*.69)*smoothstep(0,.1,d);
}
float phase(float c,float g) {
    return (1-g*g)/pow(max(.01,1+g*g-2*g*c),1.5);
}
float3 transmittance(float mu) {
    // Optical air mass varies rapidly close to the horizon.
    float inv=1./max(.023,mu+.024*exp(-12*mu));
    return exp(-float3(.056,.119,.268)*inv);
}
float3 atmosphere(float3 ray,float3 key,float night,float late) {
    float mu=max(.001,ray.y);
    float cosTheta=dot(ray,key);
    float storm=smoothstep(.66,1,Sun.w);
    float3 extinction=float3(.0058,.0135,.0331);
    float3 scatter=0;
    float2 optical=0;
    float path=min(450.,38./(mu+.042));
    [loop]for(int i=0;i<8;++i){
        float k=(i+.5)/8.;
        float distance=path*k*k;
        float height=distance*(mu+distance*.0000784);
        float2 column=exp(-height*float2(.125,.833))*(path*k*.25);
        float3 tau=extinction*(optical.x+column.x*.5)+.012*(optical.y+column.y*.5);
        float3 light=transmittance(saturate(key.y+height*.017));
        float3 scatterR=extinction*column.x*(.05968*(1+cosTheta*cosTheta));
        float3 scatterM=.00078*column.y*phase(cosTheta,.72);
        scatter+=(scatterR+scatterM)*exp(-tau)*light;
        optical+=column;
    }
    float3 background=scatter*lerp(12.4,9.35,late);
    float dust=exp(-mu*6.4);
    float3 haze=lerp(float3(.275,.447,.723),float3(.52,.15,.064),late);
    background+=haze*(.035+.245*dust);
    background=lerp(background,float3(.18,.247,.325)*(.79+.48*dust),storm*.83);
    float3 moonlight=float3(.0054,.0104,.035)+float3(.028,.057,.113)*dust;
    background=lerp(background,moonlight,night);
    float raw=saturate(cosTheta);
    float disc=smoothstep(.99970,.99982,raw);
    float corona=.082*pow(raw,12)+.28*pow(raw,130)+.46*pow(raw,900);
    float3 discRGB=lerp(float3(1,.96,.84),float3(1,.422,.145),late);
    discRGB=lerp(discRGB,float3(.45,.67,1),night);
    background+=discRGB*(disc*(3.4-2.1*night)+corona*(1.-night*.78))*(1.-storm*.86);
    float2 stars=ray.xz/(max(ray.y,0)+.49)*226;
    float2 seed=tex2Dlod(Noise,float4((floor(stars)+.5)/256,0,0)).rg;
    background+=smoothstep(.974,1,seed.x)*saturate(1-length(frac(stars)-(.18+.64*seed.y))*4)
        *night*smoothstep(.01,.18,ray.y)*.83;
    return background;
}
float4 main(float2 uv:TEXCOORD0):COLOR0 {
    float3 local=float3((uv.x*2-1)*Projection.z,(1-uv.y*2)*Projection.w,1);
    float3 ray=normalize(Right.xyz*local.x+Up.xyz*local.y+Forward.xyz);
    if(History.z>.5) {
        float2 p=(uv-.5)*2;
        float r2=dot(p,p);
        ray=float3(2*p.x,1-r2,2*p.y)/(1+r2);
    }
    if(Sky.z>.5){
        float2 st=float2(atan2(ray.z,ray.x)*.159154943+.5,acos(clamp(ray.y,-1,1))*.318309886);
        float3 panorama=tex2Dlod(Panorama,float4(st,0,0)).rgb*Sky.y;
        if(History.z>.5) panorama=pow(max(.0,panorama),2.2);
        return float4(panorama,1);
    }
    float night=step(3.5,Climate.x);
    float late=saturate(1-abs(Climate.x-1))+saturate(1-abs(Climate.x-3));
    float3 key=Sun.xyz;
    float3 air=atmosphere(ray,key,night,late);
    float storm=smoothstep(.56,1.,Sun.w);
    float mu=dot(ray,key);
    float2 uvWeather=ray.xz/(max(ray.y,.0)+.09)*2.96+Frame.x*Sky.x*.54;
    float cirrus=sample3(float3(uvWeather.x,.2,uvWeather.y*3.2))*.71
        +sample3(float3(uvWeather.x*3.8,.5,uvWeather.y*10.5))*.29;
    float3 incandescent=lerp(float3(1,.95,.895),float3(1.05,.373,.170),late);
    incandescent=lerp(incandescent,float3(.112,.178,.355),night);
    air=lerp(air,incandescent,smoothstep(.55,.85,cirrus)*.18*saturate(SurfaceSettings.w)*smoothstep(0,.3,ray.y));
    float jitter=tex2Dlod(Noise,float4(uv*Size.zw/256.,0,0)).b;
    float3 scattering=0;
    float transmission=1;
    if(ray.y>-.015 && SurfaceSettings.w>.001){
        float el=max(.04,ray.y);
        float start=1.34*Lighting.z/el, len=1.62/el;
        float stepLength=len/28.;
        float3 top=lerp(float3(.375,.508,.715),float3(.118,.102,.196),late);
        top=lerp(top,float3(.183,.227,.289),storm);
        top=lerp(top,float3(.016,.033,.092),night);
        float3 floorLight=top*lerp(.405,.31,storm);
        floorLight=lerp(floorLight,float3(.056,.044,.091),late*(1-.75*storm));
        float phaseSun=.67+min(6.,.105*phase(mu,.72))+.092*phase(mu,-.32);
        float3 sunlight=incandescent*phaseSun*(1-storm*.68);
        float seed=frac(jitter+Frame.y*.61803399);
        [loop] for(int i=0;i<28;i++){
            float h=(i+seed)/28.;
            float3 p=ray*(start+h*len);
            p.y=1.34+h*1.62;
            float mass=density(p,h);
            if(mass>.005){
                float optical=0;
                [loop] for(int j=1;j<=4;++j){
                    float advance=.075*j*j;
                    optical+=profile(p+key*advance,h+key.y*advance/1.62)*(.11*j);
                }
                float3 ambient=lerp(floorLight,top,h);
                ambient+=late*float3(.19,.036,.009)*exp(-5.*h)*saturate(.52+.48*mu)*(1.-storm*.65);
                float powder=.60+.40*(1-exp(-4.5*mass));
                float multi=.74*exp(-5.9*optical)+.26*exp(-1.9*optical);
                float3 source=ambient+sunlight*multi*powder;
                float attenuation=exp(-mass*stepLength*4.6);
                scattering+=transmission*(1-attenuation)*source;
                transmission*=attenuation;
                if(transmission<.012)break;
            }
        }
        float fade=smoothstep(.008,.165,ray.y);
        air=lerp(air,air*transmission+scattering,fade);
    }
    float3 horizon=lerp(float3(.326,.49,.723),float3(.455,.147,.058),late);
    horizon=lerp(horizon,float3(.029,.058,.115),night);
    air=lerp(horizon,air,smoothstep(-.11,.018,ray.y));
    float mist=lerp(Climate.w*.41,Climate.w,step(4.5,Climate.y));
    air=lerp(air,horizon,mist*(.17+.83*exp(-max(.0,ray.y)*8.)));
    // The horizon retains a warm scattering band at sunset. Overhead
    // compounds blue air and the cooler base of clouds.
    float zenith=smoothstep(.065,.6,ray.y);
    air*=lerp(float3(1,1,1),float3(.67,.78,1.04),late*zenith);
    float elevation=smoothstep(.02,.39,ray.y);
    // Warmth belongs along the horizon and the underside of the cloud
    // deck, not in a blanket of pink scatter across the geometry.
    air+=float3(.165,.046,.008)*late*exp(-max(0.,ray.y)*11.)*
        (.45+.55*saturate(mu))*(1.-storm*.9)*smoothstep(-.07,.015,ray.y);
    air*=lerp(float3(1,1,1),float3(.61,.70,.91),elevation*(1-night)*(1-storm));
    air*=1-.35*late*(.57+.43*elevation);
    if(History.z>.5)return float4(max(air*Sky.y,0),1);
    float4 prev=mul(float4(local,0),PrevSkyProjection);
    float2 last=.5+float2(.5,-.5)*prev.xy/max(.001,prev.w);
    float ok=prev.w>0 && all(last>.001) && all(last<.999) ? History.x : 0;
    float3 display=pow(saturate(air*Sky.y/(1+.25*air)),1./2.2);
    float3 old=tex2Dlod(PriorSky,float4(last,0,0)).rgb;
    float error=length(display-old);
    display=lerp(display,clamp(old,display-.14,display+.14),ok*lerp(.87,.16,smoothstep(.095,.45,error)));
    return float4(saturate(display+(jitter-.5)/255.),1);
}
float4 Composite(float2 uv:TEXCOORD0):COLOR0 {return tex2D(Panorama,uv);}
