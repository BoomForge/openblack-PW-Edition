struct Vertex
{
    float3 position;
    float2 uv;
    float3 normal;
    int16_t2 indices;
}

struct VOut
{
    float4 position : SV_Position;
    float2 uv;
float3 normal;
    float3 worldPosition;
}

struct Camera
{
    float4x4 mvp;
}

struct Sky
{
    float4 state; // time of day, alignment, opacity, coverage
    float4 eyeAltitude;
    float4 flow; // periodic UV offset, world scale, darkness
    float4 atmosphere; // fog
}

// In SDL-Gpu, the set 1 is for vertex shader uniforms
[[vk::binding(0, 1)]]
ConstantBuffer<Camera> camera;

// In SDL-Gpu, the set 3 is for fragment shader uniforms
[[vk::binding(0, 3)]]
ConstantBuffer<Sky> sky;
[[vk::binding(0, 2)]]
Sampler2DArray texture;
[[vk::binding(1, 2)]] Sampler2D cloudNoise;

[shader("vertex")]
VOut vertexMain(Vertex input)
{
    VOut output;
    output.position = mul(camera.mvp, float4(input.position, 1.0));
    output.normal = input.normal;
    output.uv = input.uv;
    output.worldPosition=input.position;
    return output;
}

enum TimeOfDay
{
    Night = 0,
    Dusk = 1,
    Day = 2,
    _COUNT
}

enum Alignment
{
    Evil = 0,
    Neutral = 1,
    Good = 2,
    _COUNT
}

[shader("fragment")]
float4 fragmentMain(VOut input) : SV_Target
{
    float timeOfDay = clamp(sky.state.x, float(TimeOfDay.Night), float(TimeOfDay.Day));
	float alignment = clamp(sky.state.y, float(Alignment.Evil), float(Alignment.Good));

	float alignT = fmod(alignment, 1.0f);
	float alignA = alignment - alignT;
	float alignB = min(alignA + 1.0f, float(Alignment.Good));

	float todT = fmod(timeOfDay, 1.0f);
	float todA = timeOfDay - todT;
	float todB = min(todA + 1.0f, float(TimeOfDay.Day));

	float indexAA = todA + float(TimeOfDay._COUNT) * alignA;
	float indexAB = todB + float(TimeOfDay._COUNT) * alignA;
	float indexBA = todA + float(TimeOfDay._COUNT) * alignB;
	float indexBB = todB + float(TimeOfDay._COUNT) * alignB;

	float4 colorAA = texture.Sample(float3(input.uv, indexAA));
	float4 colorAB = texture.Sample(float3(input.uv, indexAB));
	float4 colorBA = texture.Sample(float3(input.uv, indexBA));
	float4 colorBB = texture.Sample(float3(input.uv, indexBB));

	float4 colorAlignA = lerp(colorAA, colorBA, alignT);
	float4 colorAlignB = lerp(colorAB, colorBB, alignT);

    float4 base=lerp(colorAlignA,colorAlignB,todT);
    if(sky.state.z>0.001){
        // Two projected horizontal density layers in the existing sky draw.
        // No volumetric raymarch, new geometry or extra render pass.
        float3 ray=normalize(input.worldPosition-sky.eyeAltitude.xyz+float3(0.00001,0,0));
        float height=sky.eyeAltitude.w-sky.eyeAltitude.y;
        float denom=max(abs(ray.y),0.035);
        float travel=height/((ray.y>=0.0)?denom:-denom);
        float visible=smoothstep(0.035,0.14,abs(ray.y))*step(0.0,travel);
        if(visible>0.001){
            float2 p=sky.eyeAltitude.xz+ray.xz*min(travel,20000.0);
            float2 uv=p/max(sky.flow.z,1.0)-sky.flow.xy;
            float2 density=cloudNoise.SampleLevel(uv,0).rg;
            float second=cloudNoise.SampleLevel(uv*2.0+float2(0.31,0.57),0).g;
            float shape=density.r*0.76+second*0.24;
            float threshold=lerp(0.78,0.27,sky.state.w);
            float alpha=smoothstep(threshold-0.035,threshold+0.075,shape);
            float lit=cloudNoise.SampleLevel(uv+float2(-0.013,-0.010),0).r;
            float relief=clamp((shape-lit)*3.2+0.62,0.28,1.0);
            float daylight=saturate(timeOfDay*0.5);
            float3 light=lerp(float3(0.10,0.13,0.20),float3(1.0,0.98,0.94),daylight);
            float3 dark=lerp(float3(0.035,0.045,0.075),float3(0.34,0.40,0.48),daylight);
            float3 cloud=lerp(dark,light,relief*(1.0-sky.flow.w*0.75));
            // Preserve some of the underlying original good/evil and dusk palette.
            cloud=lerp(cloud,base.rgb,0.12);
            base.rgb=lerp(base.rgb,cloud,saturate(alpha*visible*sky.state.z));
        }
        float horizon=1.0-smoothstep(0.02,0.32,abs(ray.y));
        base.rgb=lerp(base.rgb,lerp(float3(0.12,0.15,0.20),float3(0.66,0.70,0.73),saturate(timeOfDay*0.5)),
            horizon*sky.atmosphere.x*sky.state.z*0.65);
    }
    if(sky.atmosphere.y>0.001){
        float3 ray=normalize(input.worldPosition-sky.eyeAltitude.xyz+float3(0.00001,0,0));
        float2 direction=sky.atmosphere.zw;
        float forward=dot(ray.xz,direction);
        float side=dot(ray.xz,float2(-direction.y,direction.x));
        float height=ray.y;
        float t=saturate((height-0.045)/0.52);
        float zig=sin(t*26.0)*0.018+sin(t*61.0)*0.007;
        float bolt=(1.0-smoothstep(0.0015,0.006,abs(side-zig)))*smoothstep(0.02,0.07,height)*(1.0-smoothstep(0.48,0.60,height))*step(0.0,forward);
        base.rgb=lerp(base.rgb,float3(0.85,0.9,1),sky.atmosphere.y*0.24);
        base.rgb=lerp(base.rgb,float3(0.96,0.98,1),bolt*saturate(sky.atmosphere.y*2.2));
    }
    return base;
}
