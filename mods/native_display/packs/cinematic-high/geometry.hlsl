// All geometry is drawn with its original stream, index and primitive range.
row_major float4x4 objectWorld : register(c0);
row_major float4x4 normalWorld : register(c4);
row_major float4x4 camera : register(c8);
row_major float4x4 projection : register(c12);
row_major float4x4 lightProjection : register(c16);
struct VertexIn { float3 pos:POSITION0; float3 normal:NORMAL0; float2 uv:TEXCOORD0; };
struct Interpolated {
    float4 pos:POSITION0;
    float3 normal:TEXCOORD0;
    float2 uv:TEXCOORD1;
    float depth:TEXCOORD2;
};
Interpolated GeometryVS(VertexIn v) {
    Interpolated o;
    float4 p=mul(float4(v.pos,1),objectWorld);
    float4 view=mul(p,camera);
    o.normal=normalize(mul(mul(float4(v.normal,0),normalWorld),camera).xyz);
    o.pos=mul(view,projection);
    o.depth=view.z;
    o.uv=v.uv;
    return o;
}
Interpolated CasterVS(VertexIn v) {
    Interpolated o;
    float4 p=mul(float4(v.pos,1),objectWorld);
    o.pos=mul(p,lightProjection);
    o.depth=o.pos.z;
    o.uv=v.uv;
    o.normal=0;
    return o;
}
sampler2D Albedo : register(s0);
float4 material : register(c24);
float4 factors : register(c25);
struct Buffers {
    float4 normals:COLOR0;
    float4 surface:COLOR1;
};
Buffers GeometryPS(float3 n:TEXCOORD0,float2 uv:TEXCOORD1,float z:TEXCOORD2) {
    Buffers o;
    float4 base=tex2D(Albedo,uv);
    clip(base.a-material.w);
    n=normalize(n);
    o.normals=float4(n,z);
    o.surface=float4(base.rgb*material.rgb,factors.x);
    return o;
}
float4 CasterPS(float2 uv:TEXCOORD1,float z:TEXCOORD2):COLOR0 {
    clip(tex2D(Albedo,uv).a-material.w);
    return z;
}
struct WaterOut { float4 pos:POSITION0; float depth:TEXCOORD0; };
WaterOut WaterVS(float3 position:POSITION0) {
    WaterOut o; float4 v=mul(float4(position,1),camera);
    o.pos=mul(v,projection);
    o.depth=v.z;
    return o;
}
float4 WaterPS(float z:TEXCOORD0):COLOR0 { return z; }


float4 mirrorPlane:register(c20);
struct MirrorFragment {
    float4 pos:POSITION0;
    float3 normal:TEXCOORD0;
    float2 uv:TEXCOORD1;
    float height:TEXCOORD2;
};
MirrorFragment MirrorVS(VertexIn v) {
    MirrorFragment o;
    float4 p=mul(float4(v.pos,1),objectWorld);
    o.height=p.y-mirrorPlane.x;
    p.y=mirrorPlane.x-o.height;
    o.pos=mul(mul(p,camera),projection);
    o.normal=normalize(mul(float4(v.normal,0),normalWorld).xyz);
    o.uv=v.uv;
    return o;
}
float4 sunDir:register(c26);
float4 MirrorPS(float3 n:TEXCOORD0,float2 uv:TEXCOORD1,float h:TEXCOORD2):COLOR0 {
    float4 c=tex2D(Albedo,uv);
    clip(min(c.a-material.w,h));
    float light=.36+.65*saturate(dot(normalize(n),sunDir.xyz));
    return float4(pow(saturate(c.rgb*material.rgb),2.2)*light*sunDir.a,1);
}
