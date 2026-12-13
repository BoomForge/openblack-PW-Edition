// Lightweight scene-only post-processing. UI is rendered after this pass.
struct Vertex { float2 position; }
struct VOut { float4 position : SV_Position; }
struct PostSettings {
    float4 viewport; // inverse width, inverse height, AA enabled, AO strength
    float4 projection; // A, B, C, D of projection z/w
}
[[vk::binding(0, 2)]] Sampler2D sceneColor;
[[vk::binding(1, 2)]] Sampler2D sceneDepth;
[[vk::binding(0, 3)]] ConstantBuffer<PostSettings> settings;

[shader("vertex")]
VOut vertexMain(Vertex input)
{
    VOut output;
    output.position=float4(input.position,0,1);
    return output;
}

float luminance(float3 c) { return dot(c,float3(0.299,0.587,0.114)); }
float3 colorAt(float2 uv) { return sceneColor.SampleLevel(saturate(uv),0).rgb; }
float viewDepth(float raw)
{
    float denom=raw*settings.projection.z-settings.projection.x;
    return abs((settings.projection.y-raw*settings.projection.w)/(abs(denom)<0.000001?0.000001:denom));
}
float contactAO(float2 uv)
{
    float raw=sceneDepth.SampleLevel(uv,0).r;
    if(raw<=0.000001) return 0;
    float z=viewDepth(raw);
    float range=clamp(z*0.045,0.8,7.0);
    float radius=clamp(350.0/max(z,1.0),3.0,12.0);
    // Estimate the tangent-plane depth gradient to avoid darkening flat slopes.
    float zx=viewDepth(sceneDepth.SampleLevel(saturate(uv+float2(settings.viewport.x,0)),0).r)-z;
    float zy=viewDepth(sceneDepth.SampleLevel(saturate(uv+float2(0,settings.viewport.y)),0).r)-z;
    float slopeLimit=range*0.12;
    float2 slope=clamp(float2(zx,zy),-slopeLimit,slopeLimit);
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
        float expected=z+dot(slope,offset);
        float delta=expected-neighbor;
        // Only nearby, closer occluders: reject distant silhouettes / sky.
        float nearby=1.0-smoothstep(range*0.4,range,abs(z-neighbor));
        sum+=smoothstep(range*0.035,range*0.25,delta)*nearby;
    }
    return saturate(sum/8.0);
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
    if(settings.viewport.w>0.001)
        result*=1.0-settings.viewport.w*contactAO(uv)*0.65;
    return float4(saturate(result),1.0);
}
