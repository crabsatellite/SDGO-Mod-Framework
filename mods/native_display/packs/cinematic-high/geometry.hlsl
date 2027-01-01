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
    float3 eye:TEXCOORD3;
    float3 local:TEXCOORD4;
};
Interpolated GeometryVS(VertexIn v) {
    Interpolated o;
    float4 p=mul(float4(v.pos,1),objectWorld);
    float4 view=mul(p,camera);
    // Leave the length alone. Many map props carry an empty or constant normal.
    o.normal=mul(mul(float4(v.normal,0),normalWorld),camera).xyz;
    o.eye=view.xyz;
    o.pos=mul(view,projection);
    o.depth=view.z;
    o.uv=v.uv;
    // Model position in world units. It moves with a limb, so relief stays put.
    o.local=v.pos*length(objectWorld[0].xyz);
    return o;
}
Interpolated CasterVS(VertexIn v) {
    Interpolated o;
    float4 p=mul(float4(v.pos,1),objectWorld);
    o.pos=mul(p,lightProjection);
    o.depth=o.pos.z;
    o.uv=v.uv;
    o.normal=0;
    o.eye=0;
    o.local=0;
    return o;
}
sampler2D Albedo : register(s0);
float4 material : register(c24);
float4 factors : register(c25);
struct Buffers {
    float4 normals:COLOR0;
    float4 surface:COLOR1;
};
Buffers GeometryPS(float3 n:TEXCOORD0,float2 uv:TEXCOORD1,float z:TEXCOORD2,float3 eye:TEXCOORD3) {
    Buffers o;
    float4 base=tex2D(Albedo,uv);
    clip(base.a-material.w);
    // Map models store lightmaps instead of usable normals: whole streets
    // share one direction. Keep a vertex normal only where it agrees with
    // the triangle it belongs to, otherwise light the true face.
    float3 face=cross(ddx(eye),ddy(eye));
    face*=rsqrt(max(dot(face,face),1e-12));
    face*=dot(face,eye)>0?-1:1;
    n*=rsqrt(max(dot(n,n),1e-12));
    n*=dot(n,eye)>0?-1:1;
    n=dot(n,face)<.5?face:n;
    o.normals=float4(n,z);
    o.surface=float4(base.rgb*material.rgb,factors.x);
    return o;
}

// Refined surfaces. The mesh keeps its own texture and coordinates.
sampler2D Relief : register(s1);  // A/G normal, R roughness, B metal
sampler2D Fine : register(s2);    // sharper version of the same picture
sampler2D Grain : register(s3);   // R/G slope, B height, A wear
float4 detail : register(c27);    // texel size, has relief, has fine colour
float4 kind : register(c28);      // unit, strength
float4 armour : register(c100);   // wound count, wear by lost health, unit, seed
float4 wounds[18] : register(c101); // point + radius, end + kind, direction + heat
// Shape one wound. Distances are measured across the blow, so a cut follows
// the armour it runs over. Accumulates depth, burnt paint, bare metal, heat.
void wound(float3 at,float3 noise,float4 a,float4 b,float4 d,inout float depth,inout float burnt,inout float bare,inout float heat) {
    float3 p=at-a.xyz,span=b.xyz-a.xyz;
    float deep=dot(p,d.xyz);
    p-=d.xyz*deep;
    float type=floor(b.w),seed=frac(b.w)*17.;
    float t=saturate(dot(p,span)/max(1e-5,dot(span,span)));
    float3 off=p-span*t;
    float r=length(off)/a.w;
    float ragged=noise.x-.5,broken=noise.y-.5;
    // Which way around the centre, for star-shaped cracks and splashes.
    float3 side=normalize(cross(d.xyz,abs(d.y)<.9?float3(0,1,0):float3(1,0,0)));
    float angle=atan2(dot(off,side),dot(off,cross(d.xyz,side)))+seed;
    if(type<.5) { // beam sabre: a narrow molten groove, tapering at the ends
        float taper=1-.75*pow(abs(2*t-1),3);
        r=r/taper+ragged*.55;
        float inside=1-smoothstep(.30,.85,r);
        float reach=1-smoothstep(8.*a.w,14.*a.w,abs(deep));
        depth-=inside*a.w*.55*reach;
        depth+=(smoothstep(.55,.95,r)-smoothstep(.95,1.45,r))*a.w*.20*reach;
        burnt=max(burnt,(1-smoothstep(1.0,2.6+broken*1.4,r))*reach);
        bare=max(bare,(smoothstep(.6,.9,r)-smoothstep(1.0,1.35,r))*.55*reach);
        heat=max(heat,(1-smoothstep(.10,1.05,r+(1-d.w)*.55))*d.w*reach);
    } else if(type<1.5) { // beam rifle: a melted pit with a splashed rim
        float reach=1-smoothstep(1.6*a.w,3.*a.w,abs(deep));
        r+=ragged*.75+sin(angle*3.)*.05;
        float inside=1-smoothstep(.25,.95,r);
        depth-=inside*a.w*.60*reach;
        depth+=(smoothstep(.65,.95,r)-smoothstep(.95,1.4,r))*a.w*.22*reach;
        burnt=max(burnt,(1-smoothstep(.95,2.1+sin(angle*2.+seed)*.35+broken*1.5,r+ragged))*reach);
        bare=max(bare,(smoothstep(.8,1.,r)-smoothstep(1.,1.3,r))*.45*reach);
        heat=max(heat,(1-smoothstep(.2,1.1,r+(1-d.w)*.5))*d.w*reach);
    } else if(type<2.5) { // machine gun: small chips down to bare metal
        float reach=1-smoothstep(3.*a.w,5.*a.w,abs(deep));
        float2 grid=float2(dot(off,side),dot(off,cross(d.xyz,side)))/a.w;
        float best=9;
        [unroll] for(int i=0;i<4;++i) {
            float g=seed+i*2.4;
            float2 centre=float2(sin(g*3.1),cos(g*4.7))*(i*.55);
            best=min(best,length(grid-centre)*(1.5+i*.35));
        }
        best+=ragged*.6;
        depth-=(1-smoothstep(.2,1.,best))*a.w*.38*reach;
        bare=max(bare,(1-smoothstep(.55,.95,best))*.95*reach);
        burnt=max(burnt,(smoothstep(.6,.95,best)-smoothstep(1.,1.8,best))*.45*reach);
        heat=max(heat,(1-smoothstep(.2,.9,best))*d.w*reach);
    } else if(type<3.5) { // explosion or heavy hit: dent, cracks and soot
        float reach=1-smoothstep(1.4*a.w,2.6*a.w,abs(deep));
        float dent=1-smoothstep(0,1.05,r+ragged*.22);
        depth-=dent*dent*a.w*.62*reach;
        depth+=(smoothstep(.75,1.05,r)-smoothstep(1.05,1.45,r))*a.w*.07*reach;
        float bend=angle*(6./6.2831853)+sin(angle*2.+seed)*.55+ragged*(.25+r*.45);
        float ray=abs(frac(bend)-.5)*2;
        float crack=smoothstep(.90+.05*r,1.,ray)*(1-smoothstep(.30,1.0+sin(floor(bend)*2.7+seed)*.45,r));
        depth-=crack*a.w*.10*reach;
        burnt=max(burnt,max(crack*.9,(1-smoothstep(.45,1.65+broken*.9,r))*(.62+.5*ragged))*reach);
        bare=max(bare,(1-smoothstep(.18,.62,r+ragged*.9))*.7*reach);
        heat=max(heat,max(crack*.9,1-smoothstep(.05,.75,r))*d.w*reach);
    } else { // guarded: shallow scuffs, no hole
        float reach=1-smoothstep(2.*a.w,3.5*a.w,abs(deep));
        float along=dot(off,side*cos(seed)+cross(d.xyz,side)*sin(seed))/a.w;
        float lines=smoothstep(.45,.85,abs(sin(along*9.+ragged*5.)));
        float area=1-smoothstep(.6,1.35,r+ragged*.5);
        bare=max(bare,lines*area*.6*reach);
        burnt=max(burnt,area*.16*reach);
        depth-=lines*area*a.w*.05*reach;
        heat=max(heat,area*d.w*reach);
    }
}
struct RefinedBuffers {
    float4 normals:COLOR0;
    float4 surface:COLOR1;
    float4 reference:COLOR2;      // colour the game itself lit, metalness
};
// Tilt a view normal along the directions in which a coordinate grows.
float3 tilt(float3 n,float3 dx,float3 dy,float2 cx,float2 cy,float2 slope) {
    float3 a=cross(dy,n),b=cross(n,dx);
    float side=dot(dx,a)<0?-1:1;
    float3 u=(a*cx.x+b*cy.x)*side,v=(a*cx.y+b*cy.y)*side;
    u*=rsqrt(max(dot(u,u),1e-20));
    v*=rsqrt(max(dot(v,v),1e-20));
    n+=u*slope.x+v*slope.y;
    return n*rsqrt(dot(n,n));
}
RefinedBuffers SurfacePS(float3 n:TEXCOORD0,float2 uv:TEXCOORD1,float z:TEXCOORD2,float3 eye:TEXCOORD3,float3 local:TEXCOORD4) {
    RefinedBuffers o;
    float4 base=tex2D(Albedo,uv);
    clip(base.a-material.w);
    float3 dx=ddx(eye),dy=ddy(eye);
    float2 ux=ddx(uv),uy=ddy(uv);
    float3 lx=ddx(local),ly=ddy(local);
    float3 face=cross(dx,dy);
    face*=rsqrt(max(dot(face,face),1e-12));
    face*=dot(face,eye)>0?-1:1;
    n*=rsqrt(max(dot(n,n),1e-12));
    n*=dot(n,eye)>0?-1:1;
    n=dot(n,face)<.5?face:n;
    float3 smooth=n;
    float4 fine=tex2D(Fine,uv);
    float4 relief=tex2D(Relief,uv);
    float3 paint=lerp(base.rgb,fine.rgb,detail.w);
    float gloss=factors.x,metal=0;
    // The picture itself carries panel lines, bolts and brick joints. Dark
    // lines sit deeper than their surroundings.
    float3 weight=float3(.30,.59,.11);
    float here=dot(base.rgb,weight);
    float2 drawn=here-float2(dot(tex2D(Albedo,uv+float2(detail.x,0)).rgb,weight),
                             dot(tex2D(Albedo,uv+float2(0,detail.y)).rgb,weight));
    float2 mapped=(relief.ag*2-1);
    mapped*=1/max(.25,sqrt(saturate(1-dot(mapped,mapped))));
    float2 slope=lerp(clamp(drawn*.9,-.3,.3),mapped,detail.z)*kind.y;
    n=tilt(n,dx,dy,ux,uy,slope);
    gloss=lerp(gloss,1-relief.r,detail.z);
    metal=relief.b*detail.z;
    // Close views run out of texels. Tile a fine surface over the model by
    // its dominant axis and let it disappear with distance.
    float3 side=abs(cross(lx,ly));
    float2 at,ax,ay;
    if(side.x>side.y && side.x>side.z){at=local.zy;ax=lx.zy;ay=ly.zy;}
    else if(side.y>side.z){at=local.xz;ax=lx.xz;ay=ly.xz;}
    else {at=local.xy;ax=lx.xy;ay=ly.xy;}
    float scale=1./(kind.x>.5?18.:44.);
    float4 grain=tex2Dgrad(Grain,at*scale,ax*scale,ay*scale);
    float near=(1-smoothstep(260,1300,z))*kind.y;
    n=tilt(n,dx,dy,ax,ay,(grain.rg*2-1)*lerp(.20,.07,kind.x)*near);
    gloss=saturate(gloss+((grain.b-.5)*.10-grain.a*.07)*near);
    paint*=1+((grain.b-.5)*lerp(.10,.03,kind.x)-grain.a*.03)*near;
    float heat=0;
    if(armour.z>.5) {
        float4 coarse=tex2Dgrad(Grain,at/63.,ax/63.,ay/63.);
        float depth=0,burnt=0,bare=0;
        float3 noise=float3(coarse.b*.55+grain.b*.45,coarse.a*.6+grain.b*.4,grain.a);
        [unroll] for(int i=0;i<6;++i)
            if(i<armour.x)wound(local,noise,wounds[i*3],wounds[i*3+1],wounds[i*3+2],depth,burnt,bare,heat);
        // Lost health: chipped edges first, then soot and exposed frame.
        float wear=armour.y;
        // Paint fails in patches that spread with lost health. Each patch has
        // a ragged edge with loose flakes around it.
        float4 broad=tex2Dgrad(Grain,at.yx/171.+.37,ax.yx/171.,ay.yx/171.);
        float4 flake=tex2Dgrad(Grain,at/11.,ax/11.,ay/11.);
        float field=broad.b*.55+coarse.b*.30+broad.a*.15+(armour.w-.5)*.12;
        float worn=field+(flake.b-.5)*.34+(grain.b-.5)*.10;
        float edge=lerp(.98,.56,wear);
        float chips=smoothstep(edge,edge+.035,worn)*smoothstep(.12,.30,wear);
        float rim=smoothstep(edge-.10,edge,worn)*(1-chips)*smoothstep(.12,.30,wear);
        float soot=smoothstep(1.02-wear*.62,1.30-wear*.55,field+(coarse.a-.5)*.3+(flake.a-.5)*.12)*smoothstep(.30,.80,wear);
        bare=max(bare,chips*.8);
        burnt=max(burnt,max(rim*.35,soot*.85));
        depth-=chips*.05;
        // Tilt by the relief that was just carved.
        float3 r1=cross(dy,n),r2=cross(n,dx);
        float det=dot(dx,r1);
        float3 dent=(ddx(depth)*r1+ddy(depth)*r2)*(det<0?-1:1);
        float limit=length(dent)/max(1e-6,abs(det)*1.4);
        n=abs(det)*n-dent/max(1,limit);
        n*=rsqrt(max(dot(n,n),1e-12));
        float3 steel=lerp(float3(.30,.31,.33),float3(.46,.46,.47),noise.x)/max(.05,material.rgb);
        paint=lerp(paint,steel,bare*(1-burnt*.6));
        paint=lerp(paint,paint*.10+float3(.012,.010,.009),saturate(burnt*(.62+.55*noise.x)));
        metal=lerp(metal,.8,bare*(1-burnt));
        metal*=1-burnt*.8;
        gloss=lerp(gloss,.52,bare);
        gloss=lerp(gloss,.16,burnt);
    }
    // Never turn a visible triangle away from the camera.
    n=dot(n,eye)>0?smooth:n;
    o.normals=float4(n,z);
    // The ground is marked by a negative gloss and keeps its native colour.
    o.surface=float4(paint*material.rgb,factors.x<0?factors.x:gloss);
    // Glowing metal shares the channel: above one it is heat.
    o.reference=float4(base.rgb*material.rgb,heat>.004?1+heat:saturate(metal));
    return o;
}
// A shape that fades in or out casts a shadow as faint as itself: part of its
// texels are left out and the shadow filter blends the rest.
static const float4x4 Screen={1,9,3,11, 13,5,15,7, 4,12,2,10, 16,8,14,6};
float4 CasterPS(float2 uv:TEXCOORD1,float z:TEXCOORD2,float2 pixel:VPOS):COLOR0 {
    clip(tex2D(Albedo,uv).a-material.w);
    float2 cell=fmod(floor(pixel),4);
    clip(Screen[cell.y][cell.x]/16.5-factors.w);
    return z;
}
// Marks the pixels where something see-through stands in front of the surface.
// It writes depth in the game, but the light falls on what lies behind it.
float4 VeilPS(float2 uv:TEXCOORD1):COLOR0 {
    clip(tex2D(Albedo,uv).a-material.w);
    return float4(0,0,0,4);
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
