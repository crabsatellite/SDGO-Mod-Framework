float4 Precip:register(c93); // rain, snow, dust, wind
sampler2D Scene : register(s1);
sampler2D Input : register(s0);
sampler2D Depth : register(s2);
sampler2D Glow : register(s3);
sampler2D Occlusion : register(s4);
float4 Size : register(c0);
float4 Frame : register(c1);
float4 Projection : register(c2);
float4 Effects : register(c3);
float4 Grade : register(c4);
float4 Right : register(c8);
float4 Up : register(c9);
float4 Forward : register(c10);
float4 Parameters : register(c12);
float4 Climate : register(c13); // hour, weather, orbital, air density
float4 Fog : register(c14);
float4 Key : register(c15);
float4 Manual : register(c30);
float4 Lamps[14] : register(c16); // alternating view centre / inverse radius and linear RGB

sampler2D Shelter:register(s15);
row_major float4x4 ViewToRoof:register(c85);
float4 Precipitation:register(c89);
float exposed(float3 eyePosition) {
    if(Precipitation.x<.5)return 1;
    float3 q=mul(float4(eyePosition,1),ViewToRoof).xyz;
    float2 st=.5+.5*float2(q.x,-q.y);
    float r=tex2Dlod(Shelter,float4(st,0,0)).r;
    float fade=smoothstep(.86,.98,max(abs(q.x),abs(q.y)));
    return lerp(1-smoothstep(.00046,.00125,q.z-r),1,fade);
}
float4 Camera:register(c31);
// Intersect the sightline with a moving lattice of vertical or horizontal
// planes. Dominant-axis selection gives world parallax even looking down.
float precip(float2 uv, float z, float snow) {
    float3 local=float3((uv.x*2-1)*Projection.z,(1-uv.y*2)*Projection.w,1);
    float3 ray=Forward.xyz+Right.xyz*local.x+Up.xyz*local.y;
    float3 axis=abs(ray);
    float3 a=axis.x>axis.z ? float3(1,0,0) : float3(0,0,1);
    if(axis.y>max(axis.x,axis.z))a=float3(0,1,0);
    float3 velocity=lerp(float3(77,-688,34),float3(19,-65,9),snow);
    float3 eye=Camera.xyz-velocity*Frame.x;
    float stepD=111;
    float side=dot(a,ray);
    float first=frac(-sign(side)*dot(a,eye)/stepD);
    float sum=0;
    [loop] for(int i=0;i<7;i++) {
        float dist=(first+i)*stepD/abs(side);
        if(dist>=z)break;
        float3 dropPos=eye+ray*dist;
        float2 q=float2(a.x>.5?dropPos.z:dropPos.x,a.y>.5?dropPos.z:dropPos.y)/float2(27,lerp(57,27,snow));
        if(snow>.5) q.x+=sin(q.y*.19+Frame.x*1.12)*.3;
        float2 cell=floor(q);
        float2 seed=frac(sin(float2(dot(cell,float2(73.7,311.1)),dot(cell,float2(107.4,53.6))))*9342.2);
        float2 delta=frac(q)-.18-.64*seed;
        delta.y*=lerp(.143,1,max(a.y,snow));
        float size=lerp(.021,.057,snow)+.000013*dist;
        float value=saturate(1-length(delta)/size);
        float fade=smoothstep(44,133,dist)*(1-smoothstep(475,737,dist));
        sum+=value*step(.59,seed.y)*fade*exposed(local*dist);
    }
    return sum;
}
float4 Conditions:register(c37);
sampler2D Exposure:register(s10);
sampler2D History:register(s11);
row_major float4x4 PrevClip:register(c80);
float4 Temporal:register(c84);

float luminance(float3 c){return dot(c,float3(.2126,.7152,.0722));}
float4 Meter(float2 uv:TEXCOORD0):COLOR0 {
    // Weighted log average. A muzzle flash should not black out the world.
    float sum=0,weight=0;
    [loop] for(int i=0;i<80;i++) {
        float2 st=(float2(i%10,i/10)+.5)/float2(10,8);
        float4 x=tex2Dlod(Input,float4(st,0,0));
        float w=(.32+.68*step(.01,x.a))*(1-.96*length(st-.5));
        sum+=w*log2(clamp(luminance(x.rgb),.004,1.5));weight+=w;
    }
    float night=step(3.5,Climate.x);
    // Snow and sand should look bright. Adapt to dark scenes more than to these.
    float need=.122/exp2(sum/weight);
    float target=clamp(pow(need,need<1?.27:.44),.72,lerp(1.38,1.24,night));
    float twilight=1-step(.5,min(abs(Climate.x-1),abs(Climate.x-3)));
    target*=1-.105*twilight;
    target=lerp(target,1.18,Climate.z*.72);
    float old=tex2Dlod(Exposure,float4(.5,.5,0,0)).r;
    float t=Temporal.x>.5 ? 1-exp(-Temporal.y*(target>old?1.48:3.75)) : 1.;
    return lerp(old,target,t);
}

float4 Accumulate(float2 uv:TEXCOORD0):COLOR0 {
    float4 surface=tex2D(Input,uv);
    float4 air=tex2D(Occlusion,uv);
    float3 glow=tex2D(Glow,uv).rgb;
    if(Conditions.w<.5) {
        // The native colour already contains distance fog. Limit the extra
        // atmosphere to the distance beyond the player and aim reticle.
        float fog=smoothstep(.56,.78,Climate.w);
        float haze=saturate((Climate.w-.12)/.36);
        float density=lerp(.000008,.000061,haze*haze);
        density=lerp(density,.000224,fog);
        float range=max(0,min(8500.,surface.a)-lerp(570.,210.,fog));
        float optical=range*smoothstep(0,lerp(1360.,540.,fog),range)*density;
        float opacity=1-exp(-optical*air.a*Grade.w/.18);
        air=float4(air.rgb*opacity,opacity);
    }
    float3 now=surface.rgb*(1-air.a)+air.rgb;
    now+=glow*Effects.y*.45;
    float3 eyeRay=float3((uv.x*2-1)*Projection.z,(1-uv.y*2)*Projection.w,1);
    float4 prev=mul(float4(eyeRay*max(surface.a,1.),step(.1,surface.a)),PrevClip);
    float2 at=.5+float2(.5,-.5)*prev.xy/max(.001,prev.w);
    float4 old=tex2D(History,saturate(at));
    float delta=abs(old.a-prev.w);
    float valid=(1-smoothstep(.015,.048,delta/max(1.,prev.w)));
    valid=lerp(1-step(.1,old.a),valid,step(.1,surface.a));
    valid*=all(at>.001) && all(at<.999) && prev.w>.01 ? Temporal.x : 0.;
    float3 lo=now,hi=now;
    [unroll]for(int j=0;j<4;j++){
        float2 off=j<2?float2(j*2-1,0):float2(0,(j-2)*2-1);
        float3 q=tex2D(Input,uv+off*Size.xy).rgb*(1-air.a)+air.rgb+glow*Effects.y*.45;
        lo=min(lo,q);hi=max(hi,q);
    }
    float diff=abs(luminance(old.rgb)-luminance(now))/(.05+luminance(now));
    float blend=lerp(.70,.06,smoothstep(.12,.46,diff))*valid;
    return float4(lerp(now,clamp(old.rgb,lo-.003,hi+.003),blend),surface.a);
}

// A continuous shoulder and soft toe. Preserve hue as coloured highlights
// approach display white instead of clipping individual channels.
float3 film(float3 c){
    float y=max(.0001,luminance(c));
    // Gradual toe below middle grey, followed by a wider highlight rolloff.
    float mapped=y*(1.84*y+.083)/(y*(1.78*y+.620)+.145);
    float3 result=c*mapped/y;
    float peak=max(result.r,max(result.g,result.b));
    float desat=saturate((peak-1)/max(.01,peak-mapped))*.27;
    return lerp(result,mapped.xxx,desat)/max(1.,lerp(peak,mapped,desat));
}
float4 main(float2 uv:TEXCOORD0):COLOR0 {
    float4 hdr=tex2D(Input,uv);
    float4 raw=tex2D(Scene,uv);
    float gain=tex2D(Exposure,.5).r;
    float3 c=max(hdr.rgb*(gain*Effects.x),0);
    float night=step(3.5,Climate.x);
    float3 image=film(c);
    image=lerp(luminance(image).xxx,image,Grade.x);
    image=pow(saturate(image),1./2.2);
    image=(image-.5)*Grade.y+.5;
    image+=(1-smoothstep(.02,.32,luminance(image)))*float3(.002,.005,.011);
    if(Conditions.w<.5 && Key.w>.5 && Climate.z<.5) {
        float distance=hdr.a>.05?hdr.a:1450;
        float amount=0;
        if(Precip.x>.001)amount+=precip(uv,distance,0)*Precip.x*.285;
        if(Precip.y>.001)amount+=precip(uv,distance,1)*Precip.y*.91;
        image=lerp(image,float3(.84,.93,1)*lerp(1,.58,night),saturate(amount));
        if(Precip.z>.001){
            float2 q=uv*float2(11,7)+Frame.x*float2(-.65,.047);
            float field=sin(q.x*.9+sin(q.y*2))*sin(q.y*1.7+sin(q.x*1.4));
            float dust=Precip.z*smoothstep(325.,2400.,distance)*(.39+.12*field);
            image=lerp(image,float3(.75,.48,.239)*(1-.65*night),dust);
        }
    }
    // Saturated team indicators and emissive sprites may be part of the
    // scene colour despite drawing no depth. Keep their contrast underwater.
    if(Conditions.w>.5){
        float peak=max(raw.r,max(raw.g,raw.b));
        float chroma=peak-min(raw.r,min(raw.g,raw.b));
        float emission=smoothstep(.23,.51,chroma)*smoothstep(.40,.81,peak);
        image=lerp(image,raw.rgb,emission*.85);
    }
    return float4(lerp(raw.rgb,saturate(image),Grade.z),raw.a);
}
