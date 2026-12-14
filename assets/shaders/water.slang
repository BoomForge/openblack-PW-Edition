struct Vertex
{
    float2 position;
}

struct VOut
{
    float4 position : SV_Position;
    float3 uvAndDistance;
    float4 reflectionPosition;
}

struct Camera
{
    float4x4 view;
    float4x4 viewProjection;
}

struct Water
{
    float4 skyFoam; // sky, intensity, width, time
    float4 shoreBounds; // world XZ origin and span
    float4 foamPattern; // animation speed, breakup, wash
    float4 foamDetail; // texture enabled, world repeat size, flow strength, texture width
}

[[vk::binding(0, 1)]] ConstantBuffer<Camera> camera;
[[vk::binding(0, 3)]] ConstantBuffer<Water> water;
[[vk::binding(0, 2)]] Sampler2D diffuseTexture;
[[vk::binding(1, 2)]] Sampler2D alphaTexture;
[[vk::binding(2, 2)]] Sampler2D reflectionTexture;
[[vk::binding(3, 2)]] Sampler2D shoreDistanceTexture;
[[vk::binding(4, 2)]] Sampler2D foamMask;

[shader("vertex")]
VOut vertexMain(Vertex input)
{
    float4 worldPosition = float4(input.position.x, 0.0, input.position.y, 1.0);
    float4 clipPosition = mul(camera.viewProjection, worldPosition);
    VOut output;
    output.position = clipPosition;
    output.uvAndDistance = float3(worldPosition.xz / 500.0, mul(camera.view, worldPosition).z);
    // SDL uses upward NDC Y and downward texture Y on every GPU backend.
    output.reflectionPosition = float4((clipPosition.xy * float2(1.0, -1.0) + clipPosition.ww) * 0.5,
                                      clipPosition.zw);
    return output;
}

// Cheap, stable world-space value noise. Only evaluated within the shore band.
float foamHash(float2 p)
{
    float3 q=frac(float3(p.x,p.y,p.x)*0.1031);
    q+=dot(q,q.yzx+33.33);
    return frac((q.x+q.y)*q.z);
}
float foamNoise(float2 p)
{
    float2 i=floor(p),f=frac(p);
    f=f*f*(3.0-2.0*f);
    return lerp(lerp(foamHash(i),foamHash(i+float2(1,0)),f.x),
                lerp(foamHash(i+float2(0,1)),foamHash(i+1.0),f.x),f.y);
}
[shader("fragment")]
float4 fragmentMain(VOut input) : SV_Target
{
    float brightness = lerp(0.25, 1.0, saturate(water.skyFoam.x / 2.0));
    float3 diffuse = brightness * diffuseTexture.Sample(input.uvAndDistance.xy).rgb;
    float2 reflectionUv = input.reflectionPosition.xy / input.reflectionPosition.w;
    float3 reflection = reflectionTexture.Sample(reflectionUv).rgb;
    float reflectionAlpha = alphaTexture.Sample(input.uvAndDistance.xy).r;
    float horizonAlpha = saturate(3000.0 / max(abs(input.uvAndDistance.z), 0.001));
    float3 color=lerp(reflection,diffuse,reflectionAlpha*horizonAlpha);
    float2 worldXZ=input.uvAndDistance.xy*500.0;
    float pixelSpan=max(length(ddx(worldXZ)),length(ddy(worldXZ)));
    if(water.skyFoam.y>0.001 && abs(input.uvAndDistance.z)<1000.0)
    {
        float2 world=worldXZ;
        float2 uv=(world-water.shoreBounds.xy)/max(water.shoreBounds.zw,float2(1.0));
        if(all(uv>=0.0)&&all(uv<=1.0)){
            // Field contains distance to the legacy alpha=0.5 coast contour, in 0..40 world units.
            float d=shoreDistanceTexture.SampleLevel(uv,0).r*40.0;
            float width=water.skyFoam.z;
            if(d<min(39.0,width*2.3)){
                float t=water.skyFoam.w*water.foamPattern.x;
                float broad=foamNoise(world*0.10+float2(t*0.035,-t*0.025));
                float fine=foamNoise(world*0.62+float2(-t*0.11,t*0.08));
                // Slow advancing/retreating swash; the breakup makes some sections disappear.
                float pulse=sin(t*1.25+broad*5.4);
                float edgeWidth=width*(0.48+0.55*broad+0.18*pulse);
                float coast=1.0-smoothstep(edgeWidth*0.20,max(edgeWidth,0.5),d);
                float broken=smoothstep(0.31,0.70,0.72*broad+0.28*fine);
                float edge=coast*lerp(1.0,broken,water.foamPattern.y);
                // A second, thin receding wash with scattered bubbles, not another solid outline.
                float washCentre=width*(1.10+0.32*pulse+0.20*broad);
                float wash=1.0-smoothstep(width*0.08,width*0.42,abs(d-washCentre));
                float bubbles=smoothstep(0.48,0.78,fine*0.70+broad*0.30);
                float offshore=(1.0-smoothstep(width,width*2.3,d))*bubbles*0.20;
                float foam=saturate(edge*(0.55+0.45*fine)+water.foamPattern.z*(wash*broken*bubbles*0.65+offshore));
                float distant=1.0-smoothstep(280.0,1000.0,abs(input.uvAndDistance.z));
                if(water.foamDetail.x>0.5){
                    // Direction of decreasing coast distance on the water side.
                    // Sample the cached field, not a per-frame fluid simulation.
                    float2 stepUV=2.5/max(water.shoreBounds.zw,float2(1.0));
                    float2 grad=float2(
                        shoreDistanceTexture.SampleLevel(uv+float2(stepUV.x,0),0).r-shoreDistanceTexture.SampleLevel(uv-float2(stepUV.x,0),0).r,
                        shoreDistanceTexture.SampleLevel(uv+float2(0,stepUV.y),0).r-shoreDistanceTexture.SampleLevel(uv-float2(0,stepUV.y),0).r);
                    float2 incoming=-grad/max(length(grad),0.025);
                    float2 tangent=float2(-incoming.y,incoming.x);
                    float2 velocity=(incoming*(0.65+0.35*pulse)+tangent*(broad-0.5)*0.6)*water.foamDetail.z;
                    float phase=frac(t*0.22),phaseB=frac(phase+0.5);
                    float blendPhase=abs(phase*2.0-1.0);
                    float2 base=world/max(water.foamDetail.y,0.1);
                    float lod=clamp(log2(max(pixelSpan*water.foamDetail.w/max(water.foamDetail.y,0.1),1.0)),0.0,10.0);
                    float a=foamMask.SampleLevel(base-velocity*(phase-0.5)*0.45,lod).r;
                    float b=foamMask.SampleLevel(base-velocity*(phaseB-0.5)*0.45+float2(0.37,0.61),lod).r;
                    float detail=lerp(a,b,blendPhase);
                    // White ridges in the source mask form fine lace, with filtered soft edges.
                    float lace=smoothstep(0.42,0.74,detail);
                    float crest=smoothstep(0.42,0.76,broad+0.10*pulse);
                    float swash=wash*lerp(1.0,crest,water.foamPattern.y);
                    float band=coast*lerp(1.0,0.18+0.82*broken,water.foamPattern.y);
                    foam=saturate(band*(0.12+0.88*lace)+water.foamPattern.z*(swash*lace*0.8+offshore*lace*0.5));
                }
                float3 foamColor=float3(0.94,0.98,0.99)*brightness;
                color=lerp(color,foamColor,foam*water.skyFoam.y*distant);
            }
        }
    }
    return float4(color,1.0);
}
