sampler2D Input : register(s0);
sampler2D Auxiliary : register(s3);
float4 InputSize : register(c5);
float4 Climate : register(c13);
float3 threshold(float3 color,float3 local) {
    float brightness=max(color.r,max(color.g,color.b));
    float saturation=brightness-min(color.r,min(color.g,color.b));
    // Low threshold only for chromatic energy. White paint should not glow.
    float night=step(3.5,Climate.x);
    float chroma=smoothstep(.09,.40,saturation);
    float knee=smoothstep(.84-.29*chroma-.14*night,1.,brightness);
    // Broad warm sand and snow share a peak with effects. Only scatter
    // energy that rises above the surrounding surface.
    float3 delta=max(0,color-local);
    float contrast=max(delta.r,max(delta.g,delta.b));
    float emissive=knee*(.11+.80*chroma+.11*night)*smoothstep(.08,.46,contrast);
    return color*emissive;
}
float4 Extract(float2 uv:TEXCOORD0):COLOR0 {
    float2 d=InputSize.xy;
    float2 span=d*float2(14,10);
    float3 local=.25*(tex2D(Input,uv+span).rgb+tex2D(Input,uv-span).rgb+
        tex2D(Input,uv+float2(span.x,-span.y)).rgb+tex2D(Input,uv+float2(-span.x,span.y)).rgb);
    float3 c=threshold(tex2D(Input,uv+float2(-d.x,-d.y)).rgb,local)+threshold(tex2D(Input,uv+float2(d.x,-d.y)).rgb,local);
    c+=threshold(tex2D(Input,uv+float2(-d.x,d.y)).rgb,local)+threshold(tex2D(Input,uv+float2(d.x,d.y)).rgb,local);
    return float4(c*.25,1);
}
float4 blur(float2 uv,float2 direction) {
    float3 c=tex2D(Input,uv).rgb*.227027;
    c+=(tex2D(Input,uv+direction*1.384615).rgb+tex2D(Input,uv-direction*1.384615).rgb)*.316216;
    c+=(tex2D(Input,uv+direction*3.230769).rgb+tex2D(Input,uv-direction*3.230769).rgb)*.070270;
    return float4(c,1);
}
float4 Horizontal(float2 uv:TEXCOORD0):COLOR0 { return blur(uv,float2(InputSize.x,0)); }
float4 Vertical(float2 uv:TEXCOORD0):COLOR0 { return blur(uv,float2(0,InputSize.y)); }
float4 Combine(float2 uv:TEXCOORD0):COLOR0 {
    float3 glow=tex2D(Input,uv).rgb;
    float3 indirect=0;
    [unroll] for(int i=0;i<8;i++) {
        float angle=i*.785398;
        indirect+=tex2D(Input,uv+float2(cos(angle),sin(angle))*InputSize.xy*4).rgb;
    }
    return float4(glow*.84+indirect*.069+tex2D(Auxiliary,uv).rgb*(1-Climate.z),1);
}
