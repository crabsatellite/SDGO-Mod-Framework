// Integrate the optical path up to the visible world surface, sampling
// transmittance from the same solar depth atlas as the opaque surfaces.
sampler2D Surface:register(s0);
sampler2D Atlas:register(s7);
sampler2D Noise:register(s9);
float4 Frame:register(c1);
float4 Projection:register(c2);
float4 Sun:register(c6);
float4 Right:register(c8);
float4 Up:register(c9);
float4 Forward:register(c10);
float4 Climate:register(c13);
float4 Fog:register(c14);
float4 Key:register(c15);
float4 Camera:register(c31);
row_major float4x4 ViewToSun:register(c32);
float4 World:register(c36);
float4 Conditions:register(c37);
float4 SkyResponse:register(c39);
float4 main(float2 uv:TEXCOORD0):COLOR0 {
    if(Climate.z>.5)return 0;
    float z=tex2D(Surface,uv).a;
    float3 direction=float3((uv.x*2-1)*Projection.z,(1-uv.y*2)*Projection.w,1);
    float farPoint=z>.01?min(7200,z):4580;
    float h=dot(direction,float3(Right.y,Up.y,Forward.y));
    if(Conditions.w>.5){
        float lengthInWater=min(farPoint,SkyResponse.z/max(.001,h));
        // Clear foreground leaves room for weapon trails and silhouettes.
        float optical=max(0.,lengthInWater-110)*.00058;
        float occlusion=(1-exp(-optical))*.85;
        float3 sea=lerp(float3(.009,.038,.081),float3(.043,.162,.201),saturate(h+.35));
        float3 scatter=sea*(1-.76*step(3.5,Climate.x));
        float light=pow(saturate(dot(normalize(direction),Key.xyz)),6);
        float visibility=0;
        float3 path=mul(float4(direction*lengthInWater,0),ViewToSun).xyz;
        [loop] for(int j=0;j<8;j++) {
            float3 pos=ViewToSun[3].xyz+path*((j+.5)/8.);
            float2 st=.5+.5*float2(pos.x,-pos.y);
            float open=step(pos.z-.0003,tex2Dlod(Atlas,float4(st,0,0)).r);
            visibility+=lerp(1.,open,World.y*(1-smoothstep(.87,.98,max(abs(pos.x),abs(pos.y)))));
        }
        scatter*=.52+.06*visibility;
        scatter+=light*float3(.021,.077,.105)*(1.-Sun.w)*visibility/8.;
        return float4(occlusion*scatter,occlusion);
    }
    float t=frac(tex2Dlod(Noise,float4(uv*float2(9,5),0,0)).g+frac(Frame.y*.618));
    float3 lightRay=mul(float4(direction*farPoint,0),ViewToSun).xyz;
    float3 start=ViewToSun[3].xyz;
    float total=0, sunlit=0;
    float sky=1-step(.1,z);
    float rain=Conditions.x;
    float night=step(3.5,Climate.x);
    float twilight=saturate(1-abs(Climate.x-3))+saturate(1-abs(Climate.x-1));
    float haze=Climate.w;
    [loop] for(int k=0;k<12;k++) {
        float l=(k+t)/12.;l=l*l;
        float3 q=start+lightRay*l;
        float2 st=.5+.5*float2(q.x,-q.y);
        float shade=step(q.z-.00022,tex2Dlod(Atlas,float4(st,0,0)).r);
        float border=smoothstep(.84,.99,max(abs(q.x),abs(q.y)));
        float altitude=Camera.y+h*farPoint*l;
        float thickness=exp(-max(0,altitude)*.00044)*(.54+1.36*l);
        total+=thickness;
        sunlit+=thickness*lerp(1,shade,(1-border)*World.y);
    }
    float mu=saturate(dot(normalize(direction),Key.xyz));
    float phase=.062/max(.044,pow(1.56-1.46*mu,1.38));
    float3 air=lerp(float3(.324,.504,.819),float3(.744,.426,.251),twilight);
    air=lerp(air,float3(.41,.502,.578),smoothstep(.42,.85,haze));
    air=lerp(air,float3(.018,.034,.079),night);
    float3 scatter=lerp(float3(1,.835,.62),float3(1.54,.517,.183),twilight);
    scatter=lerp(scatter,float3(.134,.239,.447),night);
    float extinction=lerp(.000036,.00028,saturate(haze*haze*1.75+rain*.028));
    float optical=extinction*max(0,farPoint-115)*total/12.;
    float alpha=(1-exp(-optical))*(1-.82*sky);
    float sun=sunlit/max(total,.001);
    float transmission=1-.84*smoothstep(.57,.95,Sun.w);
    float3 glow=air*(.44+.56*sun)+scatter*transmission*sun*(.13+phase*1.21);
    return float4(alpha*glow,alpha);
}
