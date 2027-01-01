float4 Lighting:register(c91); // sun, ambient, cloud height, shadow quality
// Linear-light scene stage. Encoded material properties are captured from the
// original triangles. Fall back to depth normals where the mesh did not submit.
sampler2D Original:register(s0);
sampler2D Reference:register(s1); // unrefined colour and metalness
sampler2D Depth:register(s2);
sampler2D Contact:register(s3);
sampler2D NormalZ:register(s5);
sampler2D Albedo:register(s6);
sampler2D Shadow:register(s7);
sampler2D Noise:register(s9);
sampler2D SkyColor:register(s13);
sampler2D Hemisphere:register(s14);
sampler2D SkyEnergy:register(s4);
float4 SkyResponse:register(c39);
float4 Ground:register(c90);
float4 Size:register(c0);
float4 Frame:register(c1);
float4 Projection:register(c2);
float4 Effects:register(c3);
float4 Sun:register(c6);
float4 Right:register(c8);
float4 Up:register(c9);
float4 Forward:register(c10);
float4 Climate:register(c13);
float4 Fog:register(c14);
float4 Key:register(c15);
float4 Manual:register(c30);
float4 Camera:register(c31);
row_major float4x4 ViewToSun:register(c32);
float4 Active:register(c36);
float4 Surface:register(c92);
float4 Conditions:register(c37);
float4 Cascade:register(c94); // far map: scale, offset; near half width over depth range
float4 Local[40]:register(c40);

// Cosine-weighted hemispherical irradiance for the six faces of an
// ambient cube. Integrate the actual HDR atmosphere, including the cloud
// field. The sharp solar disc is already handled by the directional light.
float4 Irradiance(float2 uv:TEXCOORD0):COLOR0 {
    if(SkyResponse.w<.5)return 0;
    float3 normal=uv.x<.333?float3(1,0,0):uv.x<.667?float3(0,1,0):float3(0,0,1);
    normal*=uv.y>.5?-1:1;
    float3 sum=0;
    [loop]for(int i=0;i<96;++i){
        float y=(i+.5)/96.;
        float phi=2.39996323*i;
        float r=sqrt(1.-y*y);
        float3 ray=float3(cos(phi)*r,y,sin(phi)*r);
        float2 sampleUV=.5+.5*ray.xz/(1+y);
        float3 sky=tex2Dlod(Hemisphere,float4(sampleUV,0,0)).rgb;
        float cosine=max(dot(normal,ray),0);
        sum+=min(float3(1.6,1.4,1.3),sky)*cosine;
    }
    return float4(sum*(2./96.),1);
}
float3 diffuseSky(float3 n) {
    float3 wt=n*n;
    float3 x=tex2Dlod(SkyEnergy,float4(1./6.,n.x>0?.25:.75,0,0)).rgb;
    float3 y=tex2Dlod(SkyEnergy,float4(.5,n.y>0?.25:.75,0,0)).rgb;
    float3 z=tex2Dlod(SkyEnergy,float4(5./6.,n.z>0?.25:.75,0,0)).rgb;
    return x*wt.x+y*wt.y+z*wt.z;
}
float3 worldDir(float3 v) {return v.x*Right.xyz+v.y*Up.xyz+v.z*Forward.xyz;}
// Share of the sun that reaches a point, from one of the two shadow maps.
// The tent weights follow the point between texels, so edges neither step
// nor crawl, and the width grows with the distance to whatever casts it.
float solar(float3 pos,float3 slope,float half,float far) {
    float2 texel=(.5+.5*float2(pos.x,-pos.y))*2048.;
    float2 cell=floor(texel),inside=texel-cell;
    // Follow the receiving plane, or a wide kernel shades its own surface.
    float2 plane=slope.xy*float2(1,-1)*(half/1024.)/19000.;
    float2 sharp=0,soft=0;
    float gap=0,blocked=0;
    float rows=Lighting.w<1.5?4.:6.;
    float first=Lighting.w<1.5?1.:2.;
    [loop] for(int i=0;i<36;++i) {
        if(i>=rows*rows)break;
        float2 k=float2(i-rows*floor(i/rows),floor(i/rows))-first;
        float2 away=abs(k-inside);
        float2 at=(clamp(cell+k,0.,2047.)+.5)/2048.;
        float d=tex2Dlod(Shadow,float4(at.x*.5+far*.5,at.y,0,0)).r;
        float behind=pos.z+dot(plane,k-inside)-d;
        float lit=1-smoothstep(slope.z*.6,slope.z*1.4,behind*19000.);
        float2 w=saturate(2-away);
        sharp+=float2(w.x*w.y,w.x*w.y*lit);
        w=saturate(3-away);
        soft+=float2(w.x*w.y,w.x*w.y*lit);
        gap+=(1-lit)*w.x*w.y*behind;
        blocked+=(1-lit)*w.x*w.y;
    }
    float hard=sharp.y/max(.001,sharp.x);
    if(rows<5.)return hard;
    float reach=blocked>.001?saturate(gap/blocked*19000./260.):0;
    return lerp(hard,soft.y/max(.001,soft.x),reach);
}
float shadowTerm(float3 p,float3 normal,float nl) {
    if(Active.y<.5)return 1;
    float3 pos=mul(float4(p+normal*(2.2+5.5*(1-nl)),1),ViewToSun).xyz;
    if(pos.z<0 || pos.z>1)return 1;
    float nearHalf=Cascade.w*19000.,farHalf=nearHalf/Cascade.x;
    // The surface normal seen from the sun, as depth gained per unit sideways.
    float3 n=mul(float4(normal,0),ViewToSun).xyz*float3(nearHalf,nearHalf,19000.);
    float2 rise=clamp(-n.xy/min(n.z,-.25),-3.,3.);
    float bias=1.6+4.*(1-nl);
    float3 wide=float3(pos.xy*Cascade.x+Cascade.yz,pos.z);
    float edge=max(abs(pos.x),abs(pos.y)),rim=max(abs(wide.x),abs(wide.y));
    float blend=smoothstep(.86,.97,edge);
    float visible=1;
    [branch] if(blend<1)visible=solar(pos,float3(rise,bias),nearHalf,0);
    [branch] if(blend>0) {
        float distant=1;
        if(rim<.995)distant=lerp(solar(wide,float3(rise,bias*2.),farHalf,1),1,smoothstep(.86,.99,rim));
        visible=lerp(visible,distant,blend);
    }
    return visible;
}
float4 main(float2 uv:TEXCOORD0):COLOR0 {
    float3 original=tex2D(Original,uv).rgb;
    float4 captured=tex2D(NormalZ,uv);
    float4 props=tex2D(Albedo,uv);
    // Each see-through layer in front added four.
    float veil=step(2,props.a);
    props.a-=4*floor((props.a+1.1)/4);
    float3 native=pow(max(original,0),2.2);
    float d=tex2D(Depth,uv*Manual.yz).r;
    float z=Frame.z>.5?Projection.y/min(-.000001,d-Projection.x):captured.a;
    if(veil>.5) { z=captured.a>=1?captured.a:100000.; d=captured.a>=1?d:1.; }
    float3 p=float3((uv.x*2-1)*Projection.z,(1-uv.y*2)*Projection.w,1)*z;
    float3 tangent=ddx(p),bitangent=ddy(p);
    float3 gradient=cross(tangent,bitangent);
    float3 n=gradient*rsqrt(max(dot(gradient,gradient),1e-7));
    float valid=Active.x*step(1,captured.a)*(1-smoothstep(max(4.,z*.002),max(16.,z*.012),abs(captured.a-z)));
    float ground=Active.x*step(1,captured.a)*step(props.a,-.5);
    // The game draws distant terrain with another triangulation than the
    // full height grid that casts its shadow. Receive on the caster's own
    // surface, or its slightly higher cells leave dark diamonds on the dunes.
    float slip=captured.a-z;
    slip=sign(slip)*max(0,abs(slip)-z/600.);
    slip*=ground*(1-smoothstep(max(40.,z*.05),max(70.,z*.09),abs(slip)));
    // Depth gradients are meaningless across a ridge line.
    float ridge=ground*smoothstep(.02,.05,fwidth(z)/max(1,z));
    float3 raw=lerp(n,captured.rgb,max(valid,ridge));
    n=raw*rsqrt(max(1e-7,dot(raw,raw)));
    n*=dot(n,p)>0?-1:1;
    float3 nv=normalize(-p+float3(0,0,.0001));
    float3 xyz=worldDir(p)+Camera.xyz;
    float3 wn=worldDir(n);
    float3 contacts=lerp(tex2D(Contact,uv).rgb,1,veil);
    float3 base=pow(saturate(props.rgb),2.2);
    // The native frame was lit with the original picture, not the refined one.
    float4 stock=float4(props.rgb,0);
    if(Surface.x>.5)stock=tex2Dlod(Reference,float4(uv,0,0));
    float peak=max(original.r,max(original.g,original.b));
    float saturation=peak-min(original.r,min(original.g,original.b));
    float night=step(3.5,Climate.x);
    float dawn=1-step(.5,abs(Climate.x-1));
    float dusk=1-step(.5,abs(Climate.x-3));
    float low=saturate(dusk+dawn);
    float storm=smoothstep(.58,.98,Sun.w);
    float3 sunny=lerp(float3(1.0,.905,.755),float3(1.42,.79,.43),dusk);
    sunny=lerp(sunny,float3(1.43,.762,.494),dawn);
    sunny=lerp(sunny,float3(.32,.53,.90),night);
    float3 tint=lerp(float3(.43,.62,1),float3(.32,.374,.60),dusk+dawn);
    tint=lerp(tint,float3(.092,.163,.36),night);
    tint=lerp(tint,float3(.47,.56,.68),storm*.65*(1-.75*night));
    float sky=Frame.z>.5?step(.999999,d):1-step(1,captured.a);
    float sunFacing=saturate(dot(n,Key.xyz));
    float vis=shadowTerm(p*(1+slip/max(1,z)),n,sunFacing);
    float2 weatherUV=xyz.xz/18500.+Frame.x*float2(.001,.00019);
    float clouds=tex2Dlod(Noise,float4(weatherUV*.065,0,0)).r;
    vis*=1.-.29*storm*smoothstep(.18,.71,clouds);
    vis*=lerp(.45,1.,contacts.g);
    float hemi=wn.y*.5+.5;
    float occlusion=lerp(1,saturate(contacts.r),Effects.z);
    float3 ambient=lerp(float3(.255,.192,.171)*(.72-.5*night),tint*.72,hemi);
    if(SkyResponse.w>.5) {
        float3 ir=diffuseSky(wn);
        float3 ground=float3(.147,.117,.104)*(1-.76*night);
        float3 indirect=ir*lerp(.86,.76,dusk+dawn)+ground*(1-hemi);
        indirect+=float3(.092,.025,.010)*(dusk+dawn)*hemi*(1.-storm*.65);
        ambient=lerp(ambient,indirect,lerp(.65,.49,night));
    }
    ambient*=lerp(.72,1.05,storm)*(1.+.95*low)*(1.+1.15*night);
    float3 direct=sunny*(2.0-1.63*storm)*(1.+.55*low)*(1.-.20*night);
    ambient=lerp(ambient,float3(.17,.236,.342),Climate.z);
    direct=lerp(direct,float3(2.5,2.5,2.62),Climate.z);
    ambient*=Lighting.y;
    direct*=Lighting.x;
    float3 radiance=ambient*occlusion+direct*sunFacing*vis;
    // The captured texture is the reflectance. The native frame is that
    // texture times the game's own lighting, so their quotient separates
    // baked shade from paint. Relighting the native frame directly would
    // light every surface twice and wash the material out.
    float darkMap=1-smoothstep(.20,.56,dot(Fog.rgb,float3(.2126,.7152,.0722)));
    float3 response=native*lerp(1.22,1.54,Manual.x*darkMap*(1-night));
    float confidence=valid*step(-.5,props.a)*smoothstep(.002,.012,dot(pow(saturate(stock.rgb),2.2),float3(.24,.65,.11)));
    float shade=dot(original,stock.rgb)/max(.0012,dot(stock.rgb,stock.rgb));
    float3 residue=original-stock.rgb*shade;
    float mismatch=sqrt(dot(residue,residue)/max(.004,dot(original,original)));
    // Decals, muzzle flashes, translucent layers and second textures differ
    // in hue or exceed the texture. Distant pixels carry native fog.
    float paint=confidence*(1-smoothstep(.16,.36,mismatch))*(1-smoothstep(1.28,1.75,shade));
    paint*=1-smoothstep(2300.,7000.,z)*(1-Climate.z);
    if(Climate.z<.5 && Conditions.w>.5)paint*=.45;
    float3 albedo=lerp(response,base,paint);
    // Damage and finer paint also show where the native frame stays the source.
    if(Surface.x>.5) {
        float3 known=pow(saturate(stock.rgb),2.2);
        albedo=lerp(response*clamp((base+.012)/(known+.012),0,3),base,paint);
        albedo=lerp(response,albedo,saturate(valid*step(-.5,props.a)));
    }
    float heat=max(0,stock.a-1);
    float metal=stock.a>1?0:stock.a*paint;
    // Baked occlusion remains useful for sky light, less so for the sun.
    float baked=saturate(shade*1.12);
    baked=lerp(1,baked*baked,paint);
    radiance=ambient*occlusion*lerp(.42,1.,baked)+direct*sunFacing*vis*lerp(.80,1.,baked);
    // A nearby backlit suit still receives some ground bounce.
    float closeUp=(1.-smoothstep(400.,1530.,z))*(1.-sky)*(1.-Climate.z)*(1.-Conditions.w);
    radiance+=ambient*(1.-sunFacing*vis)*occlusion*closeUp*.22;
    float3 color=albedo*radiance*(1-.72*metal);
    // Saturated alpha particles and lamp masks also need to light nearby
    // receivers. Integrate a short-range diffuse bounce in camera space.
    float3 bounceLight=0,neighbourhood=0;
    float noisePhase=frac(Frame.y*.61803+tex2D(Noise,uv*Size.zw/256).r)*6.283185;
    [loop] for(int k=0;k<10;++k) {
        float phi=2.399963*k+noisePhase;
        float2 at=uv+float2(cos(phi),sin(phi))*min(.16,90/max(z,1))*float2(1/Frame.w,1)*sqrt((k+.5)/10.);
        float3 incoming=tex2Dlod(Original,float4(at,0,0)).rgb;
        neighbourhood+=incoming*.1;
        float dep=tex2Dlod(Depth,float4(at*Manual.yz,0,0)).r;
        float sampleZ=Projection.y/min(-.000001,dep-Projection.x);
        float3 q=float3((at.x*2-1)*Projection.z,(1-at.y*2)*Projection.w,1)*sampleZ;
        float3 diff=q-p;
        float facing=saturate(dot(n,diff)*rsqrt(max(.1,dot(diff,diff))));
        float weight=saturate(1-length(diff)/350);
        float bright=max(incoming.r,max(incoming.g,incoming.b));
        float lum=smoothstep(.70,1.,bright)*smoothstep(.12,.48,bright-min(incoming.r,min(incoming.g,incoming.b)));
        bounceLight+=incoming*incoming*(.13*facing+lum*(.24+facing*.62))*weight;
    }
    // A large, uniformly warm patch in a dust field is sunlit diffuse
    // terrain. Only a contrasting flare should light the surroundings.
    float soil=Ground.x*smoothstep(.036,.17,original.r-original.b)
        *smoothstep(.39,.72,original.g/max(.01,original.r))
        *(1-smoothstep(.19,.45,length(original-neighbourhood)))*Frame.z;
    float dust=saturate(soil+Ground.x*valid*step(props.a,-.5)*.42);
    color+=bounceLight*(albedo+.02)*.055*Frame.z*(1-.96*dust);
    color=lerp(color,lerp(color,dot(color,float3(.213,.715,.072)).xxx*float3(.54,.71,.99),.57),night*dust);
    float gloss=lerp(.22,saturate(props.a),valid);
    float spec=pow(saturate(dot(n,normalize(nv+Key.xyz))),lerp(15,92,gloss));
    color+=direct*vis*spec*(.030+.19*gloss*gloss)*sunFacing*lerp(1,.45,step(props.a,-.5));
    if(Surface.x>.5 && SkyResponse.w>.5 && props.a>-.5) {
        // Reflect the actual sky. Rough surfaces see its average instead.
        float3 ray=worldDir(reflect(-nv,n));
        float2 dome=.5+.5*ray.xz/(1+max(.02,ray.y));
        float3 sharp=min(tex2Dlod(Hemisphere,float4(dome,0,0)).rgb,2.4);
        float3 blurred=diffuseSky(ray);
        float3 seen=lerp(blurred,sharp,smoothstep(.45,.92,gloss));
        seen=lerp(float3(.147,.117,.104)*(1-.76*night)*(.4+direct*.3),seen,smoothstep(-.18,.10,ray.y));
        float graze=pow(1-saturate(dot(n,nv)),5);
        float3 mirror=lerp(.04,albedo,metal);
        mirror+=(1-mirror)*graze*gloss;
        color+=seen*mirror*(.25+.75*gloss)*occlusion*lerp(.35,1,baked)*valid;
        color+=direct*vis*spec*sunFacing*albedo*metal*(.6+2.2*gloss*gloss);
    }
    float rim=pow(1-saturate(dot(n,nv)),4);
    color+=ambient*rim*(.05+.20*gloss)*occlusion*valid*step(-.5,props.a);
    [loop] for(int i=0;i<20;i++){
        if(i>=Active.z)break;
        float4 center=Local[i*2], energy=Local[i*2+1];
        float3 v=center.xyz-p;
        float r2=max(dot(v,v),.0001);
        float facing=saturate(dot(n,v)*rsqrt(r2));
        float fall=saturate(1-r2*center.w*center.w);
        float3 lightColor=energy.rgb;
        if(energy.w<.99) {
            float2 at=.5+float2(.5,-.5)*center.xy/(max(1,center.z)*Projection.zw);
            float3 pixel=tex2Dlod(Original,float4(saturate(at),0,0)).rgb;
            float high=max(pixel.r,max(pixel.g,pixel.b));
            lightColor=lerp(lightColor,pixel/max(.02,high),smoothstep(.25,.8,high));
        }
        float3 source=lightColor*(energy.w*fall*fall/(1+4*r2*center.w*center.w));
        color+=albedo*source*(.02+.55*facing);
        color+=source*pow(saturate(dot(reflect(-nv,n),v*rsqrt(r2))),24)*(.05+.16*gloss);
    }
    // Hot metal: dull red, orange, then almost white.
    if(heat>0) {
        float3 glow=float3(1.35,.13,.012)*smoothstep(0,.35,heat)+float3(1.5,.78,.10)*smoothstep(.25,.75,heat)+float3(.9,1.1,1.0)*smoothstep(.65,1.,heat);
        color+=glow*heat*(2.2+2.4*heat)*valid;
    }
    // Bright additive particles retain their original radiance, even where
    // a translucent sprite lies in front of a dark surface.
    float emission=smoothstep(.55,.99,peak)*smoothstep(.13,.58,saturation);
    float hot=smoothstep(.91,1,peak)*smoothstep(.42,.84,saturation);
    emission*=1-dust;
    hot*=1-dust;
    float3 hdr=lerp(color,native,emission)+native*hot*.18;
    float uiChroma=saturate((peak-.87)*10)*step(.81,saturation);
    hdr=lerp(hdr,native,uiChroma*.74);
    float3 cleanSky=tex2D(SkyColor,uv).rgb;
    // Restore cloud detail lost to the game's pre-existing focus blur.
    float dome=SkyResponse.x*(1-smoothstep(.10,.44,length(original-cleanSky)));
    hdr=lerp(hdr,lerp(native,pow(max(cleanSky,0),2.2),dome*.94),sky);
    if(Conditions.w>.5){
        // Wavelength-dependent absorption plus refracted caustics attached to
        // world positions. Underwater segments terminate at the surface.
        float path=min(z,SkyResponse.z/max(.001,dot(worldDir(p/max(z,.001)),float3(0,1,0))));
        float2 at=(xyz.xz-Sun.xz*xyz.y*.43)*.029;
        float2 flow=tex2Dlod(Noise,float4(at*.004+Frame.x*float2(.002,-.001),0,0)).rg;
        float3 lens=sin(float3(at,at.x-at.y)*float3(2.2,1.5,1.1)+flow.xyx*6.+Frame.x*float3(.62,-.73,.89));
        float caustic=pow(saturate(1-abs(dot(lens,float3(.55,.63,.72)))),9);
        float subDepth=max(0,path-108.);
        hdr*=exp(-float3(.00089,.00029,.000145)*subDepth);
        hdr+=albedo*float3(.14,.39,.50)*caustic*(.26+.74*vis)*(.32+.68*sunFacing)*(1-night)*(1-.56*Sun.w)*(1-sky);
        hdr=lerp(hdr,float3(.028,.125,.152)*(1-.82*night),sky*.81);
    }
    return float4(max(hdr,0),sky>0?0:min(z,60000.));
}
