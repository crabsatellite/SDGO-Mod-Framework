float4 SurfaceSettings:register(c92); // reflection, waves, wetness, cloud cover
// Light and reflection are evaluated in linear space. Surface fragments are
// clipped to the actual water-plane silhouettes or upward-facing rain patches.
sampler2D Lit:register(s0);
sampler2D Scene:register(s1);
sampler2D Emission:register(s3);
float4 InputSize:register(c5);
sampler2D NormalZ:register(s5);
sampler2D WaterZ:register(s8);
sampler2D Noise:register(s9);
float4 Frame:register(c1);
float4 Projection:register(c2);
float4 Sun:register(c6);
float4 Right:register(c8);
float4 Up:register(c9);
float4 Forward:register(c10);
float4 Climate:register(c13);
float4 Camera:register(c31);
float4 Active:register(c36);
float4 Conditions:register(c37);
float4 Local[40]:register(c40);
sampler2D Mirror:register(s12);
float4 Plane:register(c38);
sampler2D Atmosphere:register(s14);
float4 SkyResponse:register(c39);
float4 Ground:register(c90);
sampler2D Material:register(s6);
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

float3 fromView(float3 v) {return Right.xyz*v.x+Up.xyz*v.y+Forward.xyz*v.z;}
float3 toView(float3 v) {return float3(dot(v,Right.xyz),dot(v,Up.xyz),dot(v,Forward.xyz));}
float2 noise(float2 p) {return tex2Dlod(Noise,float4(p/256.,0,0)).rg;}
float2 drops(float2 p,float t) {
    float2 f=floor(p),d=0;
    [unroll] for(int i=0;i<4;++i){
        float2 cell=f+float2(i%2,i/2)-step(frac(p),.5);
        float2 rnd=noise(cell+.5);
        float age=frac(t*1.42+rnd.y);
        float2 q=p-cell-.12-.76*rnd;
        float r=length(q);
        float x=r-age*.53;
        float ripple=sin(x*78)*exp(-abs(x)*22)*smoothstep(0,.08,age)*(1-age);
        d+=q/max(r,.01)*ripple;
    }
    return d;
}
float3 sky(float3 v) {
    if(SkyResponse.y>.5){
        float2 uv=.5+.5*v.xz/(1+max(0,v.y));
        return tex2Dlod(Atmosphere,float4(uv,0,0)).rgb;
    }
    float late=1-step(.5,abs(Climate.x-3));
    float dawn=1-step(.5,abs(Climate.x-1));
    float night=step(3.5,Climate.x);
    float3 top=lerp(float3(.024,.142,.467),float3(.032,.047,.18),late+dawn);
    float3 horizon=lerp(float3(.56,.73,.91),float3(1.1,.416,.175),late+dawn);
    float3 c=lerp(horizon,top,saturate(v.y*1.8));
    c=lerp(c,float3(.28,.359,.47),smoothstep(.6,1.,Sun.w));
    float mu=saturate(dot(v,Sun.xyz));
    c+=float3(1,.73,.39)*(pow(mu,18)*.37+pow(mu,430)*2.5)*(1.-Sun.w);
    return lerp(c,c*float3(.04,.062,.16),night);
}
// Pilot names and team markers are written into the scene in one pure
// primary colour. Puddles must mirror the world, not its labels.
float physical(float3 c) {
    float high=max(c.r,max(c.g,c.b));
    float rest=c.r+c.g+c.b-high;
    return 1-step(.12,high)*step(c.b,high*.5)*(1-smoothstep(.05,.13,rest/max(.001,high)));
}
// Integrate additive light over the ray footprint. The native scene has
// no particle depth. Resolving individual sprite texels at each step leaves
// a row of disconnected copies of the same thruster on wet surfaces.
float4 EmissionHorizontal(float2 uv:TEXCOORD0):COLOR0 {
    if(Climate.z>.5 || Conditions.w>.5 || (Active.w<.5 && Conditions.y<.01))return 0;
    float3 colour=0;float mass=0;
    [unroll] for(int j=-5;j<=5;++j) {
        float weight=exp(-.117*j*j);
        float3 rgb=tex2Dlod(Lit,float4(uv+float2(j*2.1*InputSize.x,0),0,0)).rgb;
        float high=max(rgb.r,max(rgb.g,rgb.b));
        float saturation=high-min(rgb.r,min(rgb.g,rgb.b));
        colour+=weight*rgb*smoothstep(.42,.93,high)*smoothstep(.07,.48,saturation)*physical(rgb);
        mass+=weight;
    }
    return float4(colour/mass,1);
}
float4 EmissionVertical(float2 uv:TEXCOORD0):COLOR0 {
    if(Climate.z>.5 || Conditions.w>.5 || (Active.w<.5 && Conditions.y<.01))return 0;
    float3 colour=0;float mass=0;
    [unroll] for(int j=-6;j<=6;++j) {
        float weight=exp(-.096*j*j);
        float3 rgb=tex2Dlod(Lit,float4(uv+float2(0,j*1.6*InputSize.y),0,0)).rgb;
        colour+=weight*rgb;
        mass+=weight;
    }
    return float4(colour/mass,1);
}
float3 reflectScene(float3 start,float3 direction,float3 backdrop,float roughness) {
    float3 q=start;
    float3 stepV=direction*clamp(start.z*.018,4,100);
    float3 color=backdrop;
    float3 radiant=0;
    float2 lastUV=.5+float2(.5,-.5)*start.xy/(max(.01,start.z)*Projection.zw);
    [loop] for(int j=0;j<24;j++) {
        q+=stepV;
        if(q.z<=.05)break;
        float2 uv=.5+float2(.5,-.5)*q.xy/(q.z*Projection.zw);
        float edge=min(min(uv.x,uv.y),min(1-uv.x,1-uv.y));
        if(edge<=0)break;
        float4 h=tex2Dlod(Lit,float4(uv,0,0));
        float dz=q.z-h.a;
        float width=max(4.,abs(stepV.z)*1.9+q.z*.023);
        // Bright alpha sprites have no depth. Pick up their colour near the
        // first opaque hit, keeping it out of occluded sections of the ray.
        float3 radiance=tex2Dlod(Emission,float4(uv,0,0)).rgb;
        float nearHit=h.a>.05?saturate(1+min(0,dz)/max(80.,h.a*.44)):0;
        // Perspective can spread two successive samples farther apart
        // than a narrow engine flare. Integrate the intervening screen
        // segment on long steps without extending the ray through walls.
        float2 distanceUV=abs(uv-lastUV);
        float extent=max(distanceUV.x*Frame.w,distanceUV.y);
        if(nearHit>.02 && extent>.012 && extent<.11) {
            float3 m=tex2Dlod(Emission,float4(lerp(lastUV,uv,.3333),0,0)).rgb;
            float3 n=tex2Dlod(Emission,float4(lerp(lastUV,uv,.6667),0,0)).rgb;
            radiance=max(radiance,max(m,n));
        }
        lastUV=uv;
        radiant=max(radiant,radiance*nearHit*smoothstep(.01,.12,edge));
        if (h.a>0 && dz>0 && dz<width && j>0) {
            float fade=smoothstep(.005,.09,edge)*(1-.38*j/24.);
            float3 matte=max(0,h.rgb-radiance*.85);
            color=lerp(color,matte,fade*(1-roughness*.7)*physical(h.rgb));
            break;
        }
        stepV*=1.16;
    }
    return color+radiant*.82;
}
float4 main(float2 uv:TEXCOORD0):COLOR0 {
    float4 surface=tex2D(Lit,uv);
    float4 mesh=tex2D(NormalZ,uv);
    float plane=tex2D(WaterZ,uv).r;
    float validWater=step(1.,plane)*step(.5,Active.w)*max(1-step(.1,surface.a),step(plane,surface.a+1));
    float z=lerp(surface.a,plane,validWater);
    float3 p=float3((uv.x*2-1)*Projection.z,(1.-uv.y*2)*Projection.w,1)*z;
    float3 dx=ddx(p),dy=ddy(p);
    if (Conditions.w>.5 || Climate.z>.5 || z<.1 || (validWater<.5 && Conditions.y<.01)) return surface;
    float3 pos=Camera.xyz+fromView(p);
    float3 g=cross(dx,dy);g*=rsqrt(max(dot(g,g),1e-7));
    g*=dot(g,p)>0?-1:1;
    float3 n=fromView(lerp(g,mesh.xyz,step(abs(mesh.a-z),max(2,z*.005))*Active.x));
    n*=dot(n,fromView(p))>0?-1:1;
    float outside=exposed(p);
    float level=1-smoothstep(3.,18.,abs(pos.y-Plane.x));
    float horizontal=max(n.y,level*saturate(-normalize(fromView(p)).y*32)*Plane.y);
    float flat=smoothstep(.78,.974,horizontal)*outside;
    float weather=Conditions.x*outside;
    float2 patch=noise(pos.xz*.006+.43);
    float puddle=smoothstep(.28,.77,.7*patch.x+.3*noise(pos.xz*.021).y);
    float damp=saturate(SurfaceSettings.z*Conditions.y*flat*(.43+.57*puddle));
    if(Ground.x>.5 && validWater<.5) {
        float3 raw=tex2Dlod(Scene,float4(uv,0,0)).rgb;
        float kind=tex2Dlod(Material,float4(uv,0,0)).a;
        kind-=4*floor((kind+1.1)/4);    // see-through layers in front add four
        float porous=max(step(kind,-.5),
                         smoothstep(.045,.16,raw.r-raw.b)*smoothstep(.42,.65,raw.g/max(.01,raw.r)));
        surface.rgb*=1-.32*Conditions.y*porous*saturate(n.y);
        damp*=1.-.987*porous;
    }
    float reflectivity=max(damp,validWater);
    if(reflectivity<.025)return surface;
    float t=Frame.x;
    float2 xz=pos.xz;
    float2 wave=noise(xz*float2(.032,.084)+t*float2(.7,-.53))+noise(xz*float2(.018,.031)-t*float2(.38,.64))-1;
    float2 ripple=noise(xz*float2(.127,.244)+float2(.62,-.84)*t)-.5;
    wave=(wave*(.034+.052*weather)+ripple*.012)*validWater;
    wave+=drops(xz/35.,t)*weather*.162;
    wave*=SurfaceSettings.y;
    float3 normal=normalize(toView(float3(wave.x,1,wave.y)));
    float3 incident=normalize(p);
    float3 bounce=reflect(incident,normal);
    float3 env=sky(fromView(bounce));
    float3 reflected=reflectScene(p+normal*2.6,bounce,env,1-reflectivity);
    if(Plane.y>.5 && validWater>.5) reflected=lerp(reflected,env,.36);
    float3 incidentLight=0;
    [loop]for(int k=0;k<20;k++){
        if(k>=Active.z)break;
        float4 origin=Local[k*2],flux=Local[k*2+1];
        float3 r=origin.xyz-p;
        float d2=max(.1,dot(r,r));
        float aligned=saturate(dot(bounce,r*rsqrt(d2)));
        float decay=1./(1.+d2*origin.w*origin.w);
        float lobe=pow(aligned,lerp(31.,104.,reflectivity));
        incidentLight+=flux.rgb*flux.a*lobe*decay;
    }
    if (Plane.y>.5 && abs(pos.y-Plane.x)<14 && (validWater>.5 || damp>.05)) {
        float2 st=uv+wave*float2(.14,-.16)*saturate(1850/z);
        float4 mirrored=tex2Dlod(Mirror,float4(saturate(st),0,0));
        float hot=smoothstep(.135,.40,max(reflected.r,max(reflected.g,reflected.b)));
        reflected=lerp(reflected,mirrored.rgb,(.84-.52*hot)*mirrored.a);
    }
    reflected+=incidentLight*1.7;
    float fresnel=pow(1-saturate(dot(-incident,normal)),5);
    float3 c=surface.rgb;
    if(validWater>.5){
        float thickness=surface.a>0?max(surface.a-plane,0):180;
        float3 transmission=exp(-float3(.0067,.0026,.0018)*min(480.,thickness));
        float3 waterBody=lerp(float3(.006,.078,.115),float3(.001,.011,.027),step(3.5,Climate.x));
        float foam=(1-smoothstep(0,46,thickness))*smoothstep(.54,.83,noise(xz*.065+t*.18).x);
        float3 original=tex2Dlod(Scene,float4(uv,0,0)).rgb;
        float3 through=pow(max(.001,original),2.2);
        float grazing=1-saturate(dot(-incident,normal));
        float faceOn=1-smoothstep(.03,.7,grazing);
        // Much more light escapes a pool when seen from above. Keep
        // submerged silhouettes, native texture detail and emissive effects.
        float2 bent=uv+wave*.036*saturate(thickness/75.);
        float4 bentSurface=tex2Dlod(Lit,float4(bent,0,0));
        float refractOK=step(plane,bentSurface.a)*smoothstep(0.,35.,bentSurface.a-plane);
        float3 transmitted=lerp(c,bentSurface.rgb,.58*refractOK);
        transmitted=lerp(transmitted,through,.62*faceOn);
        c=lerp(waterBody,transmitted,.28+transmission*.67);
        float reflectance=.052+.28*grazing*grazing+.66*fresnel;
        c=lerp(c,reflected,saturate(reflectance*SurfaceSettings.x))+foam*.12;
        float contrast=max(original.r,max(original.g,original.b))-min(original.r,min(original.g,original.b));
        c=lerp(c,through,smoothstep(.24,.46,contrast)*.88);
    } else {
        c*=1-.32*damp;
        c=lerp(c,reflected,saturate(damp*(.34+.59*fresnel)*SurfaceSettings.x));
        float rippleGlow=dot(wave,wave);
        c+=weather*float3(.33,.53,.69)*rippleGlow*flat;
        c+=SurfaceSettings.x*reflected*weather*damp*float3(.11,.13,.18);
    }
    float sparkle=pow(saturate(dot(fromView(bounce),Sun.xyz)),172);
    c+=float3(1,.84,.6)*sparkle*SurfaceSettings.x*reflectivity*(1-.9*Sun.w);
    return float4(c,z);
}
