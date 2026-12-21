sampler2D Input : register(s0);
float4 Size : register(c0);
float4 Effects : register(c3);
float4 Grade : register(c4);
float luma(float3 c) { return dot(c,float3(.299,.587,.114)); }
float4 main(float2 uv:TEXCOORD0):COLOR0 {
    float4 center=tex2D(Input,uv);
    float3 nw=tex2D(Input,uv+float2(-1,-1)*Size.xy).rgb;
    float3 ne=tex2D(Input,uv+float2(1,-1)*Size.xy).rgb;
    float3 sw=tex2D(Input,uv+float2(-1,1)*Size.xy).rgb;
    float3 se=tex2D(Input,uv+float2(1,1)*Size.xy).rgb;
    float lnw=luma(nw),lne=luma(ne),lsw=luma(sw),lse=luma(se),lc=luma(center.rgb);
    float low=min(lc,min(min(lnw,lne),min(lsw,lse))),high=max(lc,max(max(lnw,lne),max(lsw,lse)));
    float2 direction=float2(-(lnw+lne-lsw-lse),lnw+lsw-lne-lse);
    float reduce=max((lnw+lne+lsw+lse)*(.25/8),1/128.);
    direction=clamp(direction/(min(abs(direction.x),abs(direction.y))+reduce),-8,8)*Size.xy;
    float3 a=.5*(tex2D(Input,uv+direction*(1/3.-.5)).rgb+tex2D(Input,uv+direction*(2/3.-.5)).rgb);
    float3 b=a*.5+.25*(tex2D(Input,uv-direction*.5).rgb+tex2D(Input,uv+direction*.5).rgb);
    float lb=luma(b);
    float3 antialiased=(lb<low||lb>high)?a:b;
    float edge=smoothstep(.035,.12,high-low);
    float3 c=lerp(center.rgb,antialiased,edge*.85*saturate(Grade.z));
    float3 average=(nw+ne+sw+se)*.25;
    float3 detail=clamp(center.rgb-average,-.045,.045)*Effects.w*(1-edge*.65);
    return float4(saturate(c+detail*Grade.z),center.a);
}
