float4 Manual : register(c30);
sampler2D Scene : register(s1);
sampler2D Depth : register(s2);
float4 Frame : register(c1);
float4 SunScreen : register(c11);
float4 main(float2 uv:TEXCOORD0):COLOR0 {
    if(Frame.z<.5 || SunScreen.z<.5) return float4(0,0,0,1);
    float2 delta=(SunScreen.xy-uv)*(.65/16);
    float2 at=uv; float decay=1; float3 light=0;
    [unroll] for(int i=0;i<16;i++) {
        at+=delta;
        float sky=step(.999995,tex2Dlod(Depth,float4(at*Manual.yz,0,0)).r);
        float3 c=tex2Dlod(Scene,float4(at,0,0)).rgb;
        float luminance=dot(c,float3(.2126,.7152,.0722));
        light+=c*sky*saturate((luminance-.62)*2)*decay;
        decay*=.94;
    }
    float radial=saturate(1-length(uv-SunScreen.xy)*.8);
    return float4(light*(.018*radial),1);
}
