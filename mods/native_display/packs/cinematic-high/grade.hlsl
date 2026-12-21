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

// Only forced precipitation uses this extra field. Maps with their own ZFX
// keep the game's particles. Slice depths allow nearby armor to mask flakes.
float precip(float2 uv, float z, float snow) {
    float2 xy=(uv-.5)*float2(Frame.w,1);
    float2 wind=float2(.15+snow*.3,1);
    float sum=0;
    float3 ray=normalize(Forward.xyz+Right.xyz*(2*xy.x*Projection.z/Frame.w)-Up.xyz*(2*xy.y*Projection.w));
    float2 at=float2(atan2(ray.x,ray.z),-asin(clamp(ray.y,-1.,1.)));
    [loop] for(int i=0;i<4;i++) {
        float dist=92.+i*145.;
        float2 q=at*(24.+i*15.)-wind*Frame.x*(snow>.5?1.1+i*.49:19.+i*3.);
        q.x-=q.y*wind.x;
        if(snow>.5) q.x+=sin(q.y*.13+Frame.x*.8)*.34;
        float2 cell=floor(q);
        float2 seed=frac(sin(float2(dot(cell,float2(73.7,311.1)),dot(cell,float2(107.4,53.6))))*9342.2);
        float2 delta=frac(q)-.15-.70*seed;
        delta.y*=lerp(.12,1,snow);
        float size=lerp(.037,.072,snow)*(1-.09*i);
        float value=saturate(1-length(delta)/size);
        sum+=value*step(.71,seed.y)*smoothstep(dist*.73,dist,z);
    }
    return sum;
}
float4 main(float2 uv:TEXCOORD0):COLOR0 {
    float4 original=tex2D(Input,uv);
    float3 color=pow(max(original.rgb,0),2.2);
    float night=step(3.5,Climate.x)*(1-Climate.z);
    float dawn=1-step(1.5,Climate.x);
    float dusk=1-step(.5,abs(Climate.x-3));
    float storm=saturate((Climate.w-.12)*1.8);
    float3 skyLight=lerp(float3(.84,.96,1.14),float3(.63,.88,1.43),night);
    float3 direct=lerp(float3(1.08,1,.91),float3(1.62,.83,.47),dusk);
    direct=lerp(direct,float3(1.39,.93,.79),dawn);
    direct=lerp(direct,float3(.83,1,1.39),night);
    float3 glow=tex2D(Glow,uv).rgb;
    float brightest=max(original.r,max(original.g,original.b));
    float chroma=brightest-min(original.r,min(original.g,original.b));
    float emissive=smoothstep(.5,.96,brightest)*smoothstep(.1,.55,chroma)
        *saturate(4*max(glow.r,max(glow.g,glow.b)));
    float outdoor=dot(Fog.rgb,float3(.21,.72,.07));
    float dayBoost=Manual.x*(1-smoothstep(.20,.48,outdoor))*(1-night)*(1-Climate.z);
    float toNight=night*smoothstep(.28,.72,outdoor);
    float3 adaptation=lerp(float3(1,1,1),float3(.185,.25,.43),toNight);
    adaptation*=lerp(1,2.05,dayBoost);
    float d=tex2D(Depth,uv*Manual.yz).r;
    float z=Projection.y/min(-.000001,d-Projection.x);
    float3 p=float3((uv.x*2-1)*Projection.z,(1-uv.y*2)*Projection.w,1)*z;
    float3 tangent=ddx(p),bitangent=ddy(p);
    float3 n=cross(tangent,bitangent);
    n*=rsqrt(max(dot(n,n),1e-8))*(n.z>0?-1:1);
    float3 albedo=color;
    if(Frame.z>.5 && d<.999999) {
        float3 mask=0;
        float weight=0;
        [unroll] for(int y=0;y<2;y++) [unroll] for(int x=0;x<2;x++) {
            float2 q=uv+(float2(x,y)-.5)*Size.xy*2;
            float qd=tex2D(Depth,q*Manual.yz).r;
            float qz=Projection.y/min(-.000001,qd-Projection.x);
            float w=1/(1+abs(z-qz)*.25);
            mask+=tex2D(Occlusion,q).rgb*w; weight+=w;
        }
        mask/=max(weight,.001);
        float ambient=lerp(1,saturate(mask.r),Effects.z);
        float facing=saturate(mask.b*2-1);
        float energy=(1-.7*storm)*(1-.58*night);
        float3 diffuse=skyLight*(.79+.08*storm)+direct*energy*(.16+.47*facing)*mask.g;
        float aoShadow=lerp(1,mask.g,.26*energy);
        color*=ambient*aoShadow*diffuse*adaptation;
        float rim=pow(1-saturate(dot(n,normalize(-p))),3)*facing;
        color+=rim*.065*direct*energy*mask.g;
        // Read only enabled native point lights, including imported TRN lamps.
        [unroll] for(int i=0;i<7;i++) {
            float3 delta=Lamps[2*i].xyz-p;
            float d2=max(dot(delta,delta),.001);
            float fall=saturate(1-d2*Lamps[2*i].w*Lamps[2*i].w);
            float intensity=saturate(dot(n,delta)*rsqrt(d2))*fall*fall;
            color+=(albedo+.08)*Lamps[2*i+1].rgb*intensity;
        }
        // A broader return on wet upward-facing surfaces.
        float ground=saturate(n.x*Right.y+n.y*Up.y+n.z*Forward.y);
        float wet=1-step(.5,abs(Climate.y-3));
        float fresnel=pow(1-saturate(dot(n,normalize(-p))),3);
        color+=wet*ground*(.025+.21*fresnel)*skyLight;
        float3 air=lerp(float3(.42,.62,.87),float3(.65,.76,.83),storm);
        air=lerp(air,float3(.94,.54,.27),(dawn+dusk)*.65);
        air=lerp(air,float3(.026,.057,.13),night);
        float haze=(1-exp(-max(0,z-170)*(.00011+Climate.w*.00035)))*Climate.w;
        color=lerp(color,air,haze);
    } else if(Frame.z<.5) {
        color*=lerp(skyLight,direct,.42)*adaptation;
    }
    color=lerp(color,albedo,emissive);
    // Scatter and reflect visible particle, beam, engine and lamp energy.
    color+=glow*(.055+.36*night+.18*Climate.z)*Effects.y + glow*glow*Effects.y*.42;
    color*=Effects.x;
    float luminance=dot(color,float3(.2126,.7152,.0722));
    color=lerp(luminance.xxx,color,Grade.x);
    // Compress highlights without turning a large lit surface into a white patch.
    float peak=max(color.r,max(color.g,color.b));
    float roll=max(0,peak-.62);
    color*=min(1,(.62+roll/(1+roll*2.15))/max(peak,.001));
    color=pow(max(color,0),1/2.2);
    color=(color-.5)*Grade.y+.5;
    if(Key.w>.5 && Climate.z<.5 && Climate.y>=3 && Climate.y<=4) {
        float snow=step(3.5,Climate.y);
        float drops=precip(uv,Frame.z>.5?z:1400,snow);
        color=lerp(color,float3(.84,.93,1),saturate(drops*lerp(.31,.86,snow)));
    }
    return float4(lerp(original.rgb,saturate(color),Grade.z),original.a);
}
