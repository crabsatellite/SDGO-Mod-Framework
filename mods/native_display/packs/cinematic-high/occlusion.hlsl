float4 Manual : register(c30);
sampler2D Depth : register(s2);
float4 Size : register(c0);
float4 Frame : register(c1);
float4 Projection : register(c2);
float4 Parameters : register(c12);
float4 Key : register(c15);
float3 position(float2 uv) {
    float d=tex2Dlod(Depth,float4(uv*Manual.yz,0,0)).r;
    float z=Projection.y/min(-.000001,d-Projection.x);
    return float3((uv.x*2-1)*Projection.z,(1-uv.y*2)*Projection.w,1)*z;
}
float4 main(float2 uv:TEXCOORD0):COLOR0 {
    if(Frame.z<.5) return float4(1,1,.5,1);
    float depth=tex2D(Depth,uv*Manual.yz).r;
    if(depth>.999999) return float4(1,1,.5,1);
    float3 p=position(uv);
    float3 dx=ddx(p),dy=ddy(p),n=normalize(cross(dx,dy));
    n*=n.z>0?-1:1;
    float radius=Parameters.x;
    float2 screenRadius=radius/max(p.z,1)*float2(1/Projection.z,1/Projection.w)*.5;
    screenRadius=clamp(screenRadius,Size.xy*1.5,Size.xy*28);
    float angle=frac(dot(floor(uv*Size.zw),float2(.06711056,.00583715)))*6.2831853;
    float occ=0;
    [unroll] for(int i=0;i<12;i++) {
        float a=angle+i*2.39996323;
        float2 offset=float2(cos(a),sin(a))*screenRadius*(.2+.8*(i+1)/12.);
        float2 sampleUV=uv+offset;
        float3 delta=position(saturate(sampleUV))-p;
        float distance=length(delta);
        float weight=saturate(1-distance/(radius*1.5));
        float facing=saturate(dot(n,delta/max(distance,.001))-.12);
        float valid=all(sampleUV>=0)&&all(sampleUV<=1)?1:0;
        occ+=facing*weight*valid;
    }
    float ao=saturate(1-occ*(2.7/12));
    // The shadow maps carry every real shadow. This ray only closes the last
    // gap where things touch. The picture does not tell how thick a shape is,
    // so a longer ray would throw the unit in front of the camera on to the
    // ground far behind it, and that shadow would change with every turn.
    float visibility=1;
    float ndl=dot(n,Key.xyz);
    float bias=max(.8,p.z*.0018);
    float reach=24*(1-smoothstep(900.,2200.,p.z));
    [branch] if(reach>1 && ndl>0) {
        [loop] for(int j=1;j<=12;j++) {
            float3 q=p+Key.xyz*(reach*j/12.)+n*bias;
            float2 at=.5+.5*float2(q.x/Projection.z,-q.y/Projection.w)/max(q.z,.001);
            if (any(at<0)||any(at>1)||q.z<=.01) break;
            float delta=q.z-position(at).z;
            if(delta>bias && delta<bias+12) {
                visibility=min(visibility,1-.85*(1-j/13.)*(reach/24.)*smoothstep(0,1.5,delta-bias)*(1-smoothstep(6,12,delta-bias)));
            }
        }
    }
    return float4(ao,visibility,saturate(ndl*.5+.5),1);
}
