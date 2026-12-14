// Lightweight scene-only post-processing. UI is rendered after this pass.
struct Vertex { float2 position; }
struct VOut { float4 position : SV_Position; }
struct PostSettings {
    float4 viewport; // inverse width, inverse height, AA enabled, AO strength
    float4 projection; // A, B, C, D of projection z/w
    float4 atmosphere; // haze amount, haze distance, grade, highlight glow
    float4 environment; // sky type, wide AO, HDR, exposure EV
    float4 worldY; // inverse view row 1
    float4 coast; // projection X/Y, coastal protection enabled, water visible
    float4 shadowInfo; // strength, inverse shadow size, reversed depth bias, softness
    float4 look; // contrast, high-quality PCF, max receiver gradient, fallback bias
    float4 viewCol0,viewCol1,viewCol2,viewCol3;
    float4 lightCol0,lightCol1,lightCol2,lightCol3;
    float4 shadowTuning; // depth transition, diagnostic mask, terrain caster mode, subtexel filter
    float4 finish; // saturation, temperature, vignette, spare
    float4 dof; // strength, start distance, fade distance, spare
    float4 lowFog; // strength, height above base, base, distance
    float4 cloudShadow; // strength, coverage, altitude, scale
    float4 weatherFlow; // UV offset, lightning, spare
}
[[vk::binding(0, 2)]] Sampler2D sceneColor;
[[vk::binding(1, 2)]] Sampler2D sceneDepth;
[[vk::binding(2, 2)]] Sampler2D shadowDepth;
[[vk::binding(3, 2)]] Sampler2D cloudNoise;
[[vk::binding(0, 3)]] ConstantBuffer<PostSettings> settings;

[shader("vertex")]
VOut vertexMain(Vertex input)
{
    VOut output;
    output.position=float4(input.position,0,1);
    return output;
}

float luminance(float3 c) { return dot(c,float3(0.299,0.587,0.114)); }
float3 colorAt(float2 uv)
{
    float3 c=sceneColor.SampleLevel(saturate(uv),0).rgb;
    if(settings.environment.z>0.5)
    {
        c=max(0.0,c)*exp2(settings.environment.w);
        // Extended Reinhard on scene luminance, preserves colour ratios.
        float l=luminance(c);
        const float white=1.75;
        c*= (1.0+l/(white*white))/(1.0+l);
    }
    return saturate(c);
}
float viewDepth(float raw)
{
    float denom=raw*settings.projection.z-settings.projection.x;
    return abs((settings.projection.y-raw*settings.projection.w)/(abs(denom)<0.000001?0.000001:denom));
}
float coastalWeight(float2 uv,float z)
{
    if(settings.coast.z<0.5||settings.coast.w<0.5) return 1.0;
    float2 ndc=float2(uv.x*2.0-1.0,1.0-uv.y*2.0);
    float3 p=float3(ndc.x*z/settings.coast.x,ndc.y*z/settings.coast.y,z);
    float y=dot(settings.worldY.xyz,p)+settings.worldY.w;
    // Ocean is at y=0. Suppress the mixed transparent shoreline and submerged surfaces.
    return smoothstep(0.7,5.0,y);
}
// Receiver-plane depth bias: the shadow map stores depths at texel
// centres, not at the receiver's sub-texel position. On slopes every
// PCF tap needs its own plane-corrected receiver depth.
float3 shadowPosition(float2 uv,float z)
{
    float2 ndc=float2(uv.x*2.0-1.0,1.0-uv.y*2.0);
    float3 p=float3(ndc.x*z/settings.coast.x,ndc.y*z/settings.coast.y,z);
    float4 world=settings.viewCol0*p.x+settings.viewCol1*p.y+settings.viewCol2*p.z+settings.viewCol3;
    float4 clip=settings.lightCol0*world.x+settings.lightCol1*world.y+settings.lightCol2*world.z+settings.lightCol3*world.w;
    float3 light=clip.xyz/max(clip.w,0.00001);
    return float3(light.x*0.5+0.5,0.5-light.y*0.5,light.z);
}
// At a silhouette the hardware derivatives can span a foreground object
// and a distant background. Recover one-sided derivatives from the closer
// depth on each axis, instead of dropping the shadow at the silhouette.
float3 sameSurfaceShadowDerivative(float2 uv,float z,float3 receiver,float2 stepUV,float limit,out bool valid)
{
    float2 before=uv-stepUV,after=uv+stepUV;
    float rawA=sceneDepth.SampleLevel(saturate(before),0).r;
    float rawB=sceneDepth.SampleLevel(saturate(after),0).r;
    float za=viewDepth(rawA),zb=viewDepth(rawB);
    float da=(rawA>0.000001&&all(before>=0.0)&&all(before<=1.0)&&za<5000.0)?abs(za-z):1e8;
    float db=(rawB>0.000001&&all(after>=0.0)&&all(after<=1.0)&&zb<5000.0)?abs(zb-z):1e8;
    valid=min(da,db)<limit;
    if(!valid)return float3(0,0,0);
    return da<db?receiver-shadowPosition(before,za):shadowPosition(after,zb)-receiver;
}
float shadowCompareTexel(float2 uv,float3 receiver,float2 slope,float bias)
{
    // The depth sampler is nearest/clamped. Compare at the actual texel centre.
    float texel=settings.shadowInfo.y;
    float2 tap=(floor(uv/texel)+0.5)*texel;
    if(any(tap<0.0)||any(tap>1.0)) return 0.0;
    float planeDepth=receiver.z+dot(slope,tap-receiver.xy);
    float caster=shadowDepth.SampleLevel(tap,0).r;
    // A short continuous depth transition reduces quantization noise rather
    // than turning a single inaccurate comparison into a fully dark texel.
    return smoothstep(bias,bias+max(settings.shadowTuning.x,0.000001),caster-planeDepth);
}
float shadowCompare(float2 uv,float3 receiver,float2 slope,float bias)
{
    if(settings.shadowTuning.w<0.5) return shadowCompareTexel(uv,receiver,slope,bias);
    // Interpolate four depth *comparisons*, not four raw depths, for fractional-texel PCF.
    float stepUV=settings.shadowInfo.y;
    float2 grid=uv/stepUV-0.5;
    float2 fraction=frac(grid);
    float2 base=(floor(grid)+0.5)*stepUV;
    float a=shadowCompareTexel(base,receiver,slope,bias);
    float b=shadowCompareTexel(base+float2(stepUV,0),receiver,slope,bias);
    float c=shadowCompareTexel(base+float2(0,stepUV),receiver,slope,bias);
    float d=shadowCompareTexel(base+stepUV,receiver,slope,bias);
    return lerp(lerp(a,b,fraction.x),lerp(c,d,fraction.x),fraction.y);
}
float directionalShadow(float3 receiver,float2 slope,float bias)
{
    float2 at=receiver.xy;
    float edge=min(min(at.x,at.y),min(1.0-at.x,1.0-at.y));
    if(edge<=0.0||receiver.z<=0.0||receiver.z>=1.0) return 0.0;
    float radius=settings.shadowInfo.y*settings.shadowInfo.w;
    // Gaussian-weighted visibility comparisons, never blur raw shadow depth.
    float sum=4.0*shadowCompare(at,receiver,slope,bias);
    sum+=2.0*shadowCompare(at+float2(radius,0),receiver,slope,bias);
    sum+=2.0*shadowCompare(at-float2(radius,0),receiver,slope,bias);
    sum+=2.0*shadowCompare(at+float2(0,radius),receiver,slope,bias);
    sum+=2.0*shadowCompare(at-float2(0,radius),receiver,slope,bias);
    float count=12.0;
    if(settings.look.y>0.5)
    {
        sum+=shadowCompare(at+float2(radius,radius),receiver,slope,bias);
        sum+=shadowCompare(at+float2(-radius,radius),receiver,slope,bias);
        sum+=shadowCompare(at+float2(radius,-radius),receiver,slope,bias);
        sum+=shadowCompare(at-float2(radius,radius),receiver,slope,bias);
        count=16.0;
    }
    return (sum/count)*smoothstep(max(radius*2.0,0.005),0.13,edge);
}
float depthAt(float2 uv)
{
    return viewDepth(sceneDepth.SampleLevel(saturate(uv),0).r);
}
// Choose the smoother side of a depth discontinuity when estimating the surface.
float surfaceSlope(float before,float center,float after,float limit)
{
    float a=center-before,b=after-center;
    return clamp(abs(a)<abs(b)?a:b,-limit,limit);
}
float aoRing(float2 uv,float z,float2 slope,float radius,float range)
{
    const float2 dirs[8]={float2(1,0),float2(-1,0),float2(0,1),float2(0,-1),float2(0.707,0.707),float2(-0.707,0.707),float2(0.707,-0.707),float2(-0.707,-0.707)};
    float sum=0;
    for(int i=0;i<8;++i)
    {
        float2 offset=dirs[i]*radius;
        float2 at=uv+offset*settings.viewport.xy;
        if(any(at<0.0)||any(at>1.0)) continue;
        float d=sceneDepth.SampleLevel(at,0).r;
        if(d<=0.000001) continue;
        float neighbor=viewDepth(d);
        float delta=z+dot(slope,offset)-neighbor;
        float nearby=1.0-smoothstep(range*0.35,range,abs(z-neighbor));
        sum+=smoothstep(range*0.035,range*0.24,delta)*nearby*coastalWeight(at,neighbor);
    }
    return saturate(sum/8.0);
}
float contactAO(float2 uv,float z)
{
    float range=clamp(z*0.045,0.8,8.0);
    float radius=clamp(420.0/max(z,1.0),3.0,14.0);
    float2 px=settings.viewport.xy;
    float2 slope=float2(
        surfaceSlope(depthAt(uv-float2(px.x,0)),z,depthAt(uv+float2(px.x,0)),range*0.12),
        surfaceSlope(depthAt(uv-float2(0,px.y)),z,depthAt(uv+float2(0,px.y)),range*0.12));
    float ao=aoRing(uv,z,slope,radius,range);
    if(settings.environment.y>0.5)
        ao=lerp(ao,aoRing(uv,z,slope,radius*1.8,range*1.6),0.38);
    return ao;
}
float3 atmosphericColor()
{
    // Follow the legacy sky's night/dusk/day interpolation.
    float sky=clamp(settings.environment.x,0.0,2.0);
    float3 night=float3(0.12,0.17,0.25);
    float3 dusk=float3(0.63,0.45,0.34);
    float3 day=float3(0.58,0.71,0.79);
    return sky<1.0?lerp(night,dusk,sky):lerp(dusk,day,sky-1.0);
}
float3 highlight(float3 c)
{
    float weight=smoothstep(0.67,0.98,luminance(c));
    return c*weight;
}
float3 grade(float3 c,float strength)
{
    // Gently lift deep shadows and compress the harshest highlights.
    float l=luminance(c);
    float lifted=l+0.085*(1.0-l)*(1.0-l)-0.035*l*l;
    float3 graded=c+(lifted-l);
    float warmth=smoothstep(0.28,0.92,l);
    graded*=lerp(float3(0.98,1.0,1.035),float3(1.035,1.01,0.975),warmth);
    graded=lerp(float3(lifted,lifted,lifted),graded,0.96);
    return lerp(c,saturate(graded),strength);
}
// Far-only depth-aware Gaussian gather, reject foreground and sky samples.
float3 distanceDefocus(float2 uv,float3 center)
{
    float raw=sceneDepth.SampleLevel(uv,0).r;
    if(raw<=0.000001) return center;
    float z=viewDepth(raw);
    if(z>=5000.0) return center;
    float amount=smoothstep(settings.dof.y,settings.dof.y+settings.dof.z,z)*settings.dof.x;
    if(amount<0.001) return center;
    float2 pixel=settings.viewport.xy*(0.6+3.4*amount);
    float3 sum=center*4.0;
    float weight=4.0;
    [unroll] for(int y=-1;y<=1;++y)
    {
        [unroll] for(int x=-1;x<=1;++x)
        {
            if(x==0&&y==0) continue;
            float2 sampleUV=saturate(uv+pixel*float2(x,y));
            float sampleRaw=sceneDepth.SampleLevel(sampleUV,0).r;
            float sampleZ=viewDepth(sampleRaw);
            if(sampleRaw>0.000001&&sampleZ<5000.0)
            {
                float agreement=1.0-smoothstep(max(2.0,z*0.035),max(5.0,z*0.10),abs(sampleZ-z));
                float w=(x==0||y==0?2.0:1.0)*agreement;
                sum+=colorAt(sampleUV)*w;
                weight+=w;
            }
        }
    }
    return lerp(center,sum/weight,saturate(amount));
}
// Analytic average density along the ray through a low-lying fog layer.
// Continuous at terrain silhouettes, including a sky ray with no scene depth.
float fogPrimitive(float y,float base,float thickness) {
    float h=y-base;
    if(h<=0.0)return h;
    if(h>=thickness)return thickness*0.5;
    return h-h*h/(2.0*thickness);
}
float fogRayDensity(float eye,float end,float base,float thickness) {
    if(abs(end-eye)<0.001)return saturate(1.0-(eye-base)/thickness);
    return saturate((fogPrimitive(end,base,thickness)-fogPrimitive(eye,base,thickness))/(end-eye));
}
[shader("fragment")]
float4 fragmentMain(VOut input) : SV_Target
{
    float2 uv=input.position.xy*settings.viewport.xy;
    float3 center=colorAt(uv);
    float3 result=center;
    if(settings.viewport.z>0.5)
    {
        float2 px=settings.viewport.xy;
        float lM=luminance(center);
        float lNW=luminance(colorAt(uv+px*float2(-1,-1)));
        float lNE=luminance(colorAt(uv+px*float2(1,-1)));
        float lSW=luminance(colorAt(uv+px*float2(-1,1)));
        float lSE=luminance(colorAt(uv+px*float2(1,1)));
        float low=min(lM,min(min(lNW,lNE),min(lSW,lSE)));
        float high=max(lM,max(max(lNW,lNE),max(lSW,lSE)));
        if(high-low>max(0.045,high*0.14))
        {
            float2 dir=float2(-((lNW+lNE)-(lSW+lSE)),(lNW+lSW)-(lNE+lSE));
            float reduction=max((lNW+lNE+lSW+lSE)*0.03125,0.0078125);
            dir=clamp(dir/(min(abs(dir.x),abs(dir.y))+reduction),-4.0,4.0)*px;
            float3 a=0.5*(colorAt(uv-dir/6.0)+colorAt(uv+dir/6.0));
            float3 b=a*0.5+0.25*(colorAt(uv-dir*0.5)+colorAt(uv+dir*0.5));
            float lb=luminance(b);
            result=lerp(center,(lb<low||lb>high)?a:b,0.85);
        }
    }
    if(settings.dof.x>0.001) result=distanceDefocus(uv,result);
    // Derivatives must be evaluated in uniform control flow, before branching
    // on per-pixel scene depth, so all lanes in the pixel quad participate.
    float shadow=0.0;
    if(settings.shadowInfo.x>0.001)
    {
        float raw=sceneDepth.SampleLevel(uv,0).r;
        float z=viewDepth(raw);
        float3 receiver=shadowPosition(uv,min(z,5000.0));
        float3 dx=ddx(receiver),dy=ddy(receiver);
        float depthJump=max(abs(ddx(z)),abs(ddy(z)));
        float determinant=dx.x*dy.y-dx.y*dy.x;
        float2 slope=float2(0.0,0.0);
        float bias=settings.shadowInfo.z;
        float confidence=1.0;
        const float depthLimit=max(3.0,z*0.06);
        bool reliable=abs(determinant)>1e-10 && depthJump<depthLimit;
        bool recovered=false;
        if(!reliable&&raw>0.000001&&z<5000.0){
            bool validX,validY;
            dx=sameSurfaceShadowDerivative(uv,z,receiver,float2(settings.viewport.x,0),depthLimit,validX);
            dy=sameSurfaceShadowDerivative(uv,z,receiver,float2(0,settings.viewport.y),depthLimit,validY);
            determinant=dx.x*dy.y-dx.y*dy.x;
            reliable=validX&&validY&&abs(determinant)>1e-10;
            recovered=true;
        }
        if(reliable)
        {
            slope=float2(dx.z*dy.y-dy.z*dx.y,dx.x*dy.z-dy.x*dx.z)/determinant;
            float limit=settings.look.z;
            float2 clamped=clamp(slope,-limit,limit);
            float residual=min(length(slope-clamped)*settings.shadowInfo.y*settings.shadowInfo.w,
                               settings.look.w);
            bias+=residual;
            // Extremely steep light-space receivers produce unreliable
            // comparisons. Fade the experimental terrain self-shadow here.
            if(settings.shadowTuning.z>0.5&&!recovered)
                confidence=1.0-smoothstep(limit*0.6,limit*1.35,max(abs(slope.x),abs(slope.y)));
            slope=clamped;
        }
        else
        {
            // A one-pixel or isolated receiver has no trustworthy gradient.
            // Still compare its actual depth against the shadow map. A small
            // bounded bias protects against acne without a forced unlit rim.
            bias+=min(settings.look.w*0.25,settings.shadowInfo.z*0.5);
        }
        if(raw>0.000001&&z<5000.0)
            shadow=directionalShadow(receiver,slope,bias)*coastalWeight(uv,z)*confidence;
    }
    if(settings.shadowTuning.y>0.5) return float4(float3(1.0-shadow,1.0-shadow,1.0-shadow),1.0);
    if(settings.viewport.w>0.001||settings.atmosphere.x>0.001||settings.shadowInfo.x>0.001)
    {
        float raw=sceneDepth.SampleLevel(uv,0).r;
        if(raw>0.000001)
        {
            float z=viewDepth(raw);
            // Skip the far sky dome, and fade AO out with distance.
            if(z<5000.0)
            {
                if(settings.shadowInfo.x>0.001)
                    result*=1.0-settings.shadowInfo.x*shadow;
                if(settings.viewport.w>0.001)
                    result*=1.0-settings.viewport.w*contactAO(uv,z)*coastalWeight(uv,z)*0.82*(1.0-smoothstep(300.0,1100.0,z));
                if(settings.atmosphere.x>0.001)
                {
                    float d=max(0.0,z-45.0)/max(50.0,settings.atmosphere.y);
                    float haze=(1.0-exp2(-d*d))*settings.atmosphere.x*(1.0-smoothstep(3500.0,5000.0,z));
                    if(settings.lowFog.x>0.001){
                        float2 ndc=float2(uv.x*2.0-1.0,1.0-uv.y*2.0);
                        float3 p=float3(ndc.x*z/settings.coast.x,ndc.y*z/settings.coast.y,z);
                        float height=dot(settings.worldY.xyz,p)+settings.worldY.w;
                        haze*=lerp(1.0,0.25+0.75*(1.0-smoothstep(settings.lowFog.y,settings.lowFog.y*2.5,height)),settings.lowFog.x);
                    }
                    result=lerp(result,atmosphericColor(),min(haze,0.72));
                }
            }
        }
    }
    if(settings.cloudShadow.x>0.001){
        float raw=sceneDepth.SampleLevel(uv,0).r;
        float z=viewDepth(raw);
        if(raw>0.000001&&z<5000.0){
            float2 ndc=float2(uv.x*2.0-1.0,1.0-uv.y*2.0);
            float3 p=float3(ndc.x*z/settings.coast.x,ndc.y*z/settings.coast.y,z);
            float3 world=(settings.viewCol0*p.x+settings.viewCol1*p.y+settings.viewCol2*p.z+settings.viewCol3).xyz;
            float2 projected=world.xz+float2(-0.55,-0.38)*max(0.0,settings.cloudShadow.z-world.y)/0.65;
            float2 at=projected/max(settings.cloudShadow.w,1.0)-settings.weatherFlow.xy;
            float shape=cloudNoise.SampleLevel(at,1).r*0.76+cloudNoise.SampleLevel(at*2.0+float2(0.31,0.57),1).g*0.24;
            float threshold=lerp(0.78,0.27,settings.cloudShadow.y);
            float mask=smoothstep(threshold-0.035,threshold+0.075,shape);
            result*=1.0-settings.cloudShadow.x*mask*saturate(settings.environment.x*0.5)*(1.0-smoothstep(3500.0,5000.0,z));
        }
    }
    if(settings.lowFog.x>0.001){
        float raw=sceneDepth.SampleLevel(uv,0).r;
        float z=raw>0.000001?min(viewDepth(raw),5000.0):5000.0;
        float2 ndc=float2(uv.x*2.0-1.0,1.0-uv.y*2.0);
        float3 p=float3(ndc.x*z/settings.coast.x,ndc.y*z/settings.coast.y,z);
        float endY=dot(settings.worldY.xyz,p)+settings.worldY.w;
        float density=fogRayDensity(settings.worldY.w,endY,settings.lowFog.z,max(1.0,settings.lowFog.y));
        float optical=length(p)*density/max(settings.lowFog.w,1.0)*settings.lowFog.x;
        float fog=min(0.90,1.0-exp2(-optical));
        result=lerp(result,atmosphericColor(),fog);
    }
    if(settings.atmosphere.w>0.001)
    {
        float2 px=settings.viewport.xy*3.0;
        float3 glow=(highlight(colorAt(uv+float2(px.x,0)))+highlight(colorAt(uv-float2(px.x,0)))+
                     highlight(colorAt(uv+float2(0,px.y)))+highlight(colorAt(uv-float2(0,px.y))))*0.25;
        result+=glow*(1.0-result)*settings.atmosphere.w;
    }
    if(settings.atmosphere.z>0.001) result=grade(result,settings.atmosphere.z);
    // Luminance-based contrast preserves the underlying colour relationships.
    float l=luminance(result);
    float amount=clamp(settings.look.x,-1.0,1.0);
    float target=amount>=0.0?lerp(l,smoothstep(0.0,1.0,l),amount):lerp(l,0.5+(l-0.5)*0.6,-amount);
    result+=target-l;
    float lum=luminance(result);
    result=lerp(float3(lum,lum,lum),result,1.0+clamp(settings.finish.x,-1.0,0.6));
    float warmth=clamp(settings.finish.y,-1.0,1.0);
    result*=float3(1.0+0.12*warmth,1.0+0.025*warmth,1.0-0.12*warmth);
    float2 centered=uv*2.0-1.0;
    float vignette=smoothstep(0.35,1.65,dot(centered,centered));
    result*=1.0-vignette*saturate(settings.finish.z)*0.4;
    if(settings.weatherFlow.z>0.001)result=lerp(result,float3(0.78,0.85,0.98),settings.weatherFlow.z*0.55);
    return float4(saturate(result),1.0);
}
