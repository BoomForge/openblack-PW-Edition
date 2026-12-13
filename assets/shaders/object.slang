// L3D vertex layout, including two packed signed 16-bit bone indices.
struct Vertex
{
    float3 position;
    float2 uv;
    float3 normal;
    uint boneIndices;
}

struct VOut
{
    float4 position : SV_Position;
    float4 worldPosition;
    float2 uv;
    float3 normal;
    float3 worldNormal;
}

struct ObjectCamera
{
    float4x4 viewProjection;
    float4 islandExtent;
    uint4 offsets; // instance offset, bone offset, bone count, morph with terrain
}

[[vk::binding(0, 0)]] Sampler2D heightMap;
[[vk::binding(1, 0)]] StructuredBuffer<float4x4> matrices;
[[vk::binding(0, 1)]] ConstantBuffer<ObjectCamera> camera;
[[vk::binding(0, 2)]] Sampler2D diffuseTexture;
[[vk::binding(0, 3)]] ConstantBuffer<float4> skyAlphaThreshold;

[shader("vertex")]
VOut vertexMain(Vertex input, uint instanceID : SV_InstanceID)
{
    uint boneIndex = uint(max(0, int(input.boneIndices << 16) >> 16));
    boneIndex = min(boneIndex, camera.offsets.z - 1);
    float4x4 model = matrices[camera.offsets.x + instanceID];
    float4 worldPosition = mul(model, mul(matrices[camera.offsets.y + boneIndex], float4(input.position, 1.0)));
    if (camera.offsets.w != 0)
    {
        float2 uv = (worldPosition.xz - camera.islandExtent.xy) /
                    (camera.islandExtent.zw - camera.islandExtent.xy);
        float originalHeight = mul(model, float4(0, 0, 0, 1)).y;
        worldPosition.y += heightMap.SampleLevel(uv, 0).r * 170.85 - originalHeight;
    }
    VOut output;
    output.position = mul(camera.viewProjection, worldPosition);
    output.worldPosition = worldPosition;
    output.uv = input.uv;
    output.normal = input.normal;
    output.worldNormal = mul(model,mul(matrices[camera.offsets.y+boneIndex],float4(input.normal,0))).xyz;
    return output;
}


// Height-from-albedo approximation. Surface-gradient bump, no tangent or extra texture required.
// Clamp gradients and attenuate at grazing angles / subpixel geometry to limit shimmer.
float3 reliefNormal(float3 n,float3 p,float height,float strength)
{
    float3 dx=ddx(p),dy=ddy(p);
    float3 rx=cross(dy,n),ry=cross(n,dx);
    float determinant=dot(dx,rx);
    float gradientScale=abs(determinant);
    float3 gradient=(rx*ddx(height)+ry*ddy(height))*(determinant<0.0?-1.0:1.0)/max(gradientScale,0.00001);
    float magnitude=length(gradient);
    gradient*=min(1.0,2.0/max(magnitude,0.00001));
    return normalize(n-gradient*strength);
}

[shader("fragment")]
float4 fragmentMain(VOut input) : SV_Target
{
    float brightness = skyAlphaThreshold.x / 2.0;
    float ambient = brightness * 0.25 + 0.25;
    float3 lightDirection = normalize(float4(-4000, 1300, -1435, 1) - input.worldPosition).xyz;
    float lighting = ambient + brightness * max(dot(input.normal, lightDirection), 0.0) * 0.75;
    // Gentle wrapped diffuse reduces the hard contrast of legacy polygon lighting.
    float3 normal = input.normal * rsqrt(max(dot(input.normal, input.normal), 0.000001));
    float wrapped = saturate((dot(normal, lightDirection) + 0.45) / 1.45);
    float soft = 0.33 + brightness * (0.24 + 0.48 * wrapped);
    lighting = lerp(lighting, soft, saturate(skyAlphaThreshold.z));
    float4 color = diffuseTexture.Sample(input.uv);
    // Derivatives are evaluated before the alpha discard, including cutout boundaries.
    if(skyAlphaThreshold.w>0.001)
    {
        float3 n=input.worldNormal*rsqrt(max(dot(input.worldNormal,input.worldNormal),0.000001));
        float h=dot(color.rgb,float3(0.299,0.587,0.114));
        float3 bump=reliefNormal(n,input.worldPosition.xyz,h,skyAlphaThreshold.w*0.22);
        float base=saturate((dot(n,lightDirection)+0.25)/1.25);
        float lit=saturate((dot(bump,lightDirection)+0.25)/1.25);
        float coverage=smoothstep(0.45,0.95,color.a);
        // Give rotated surfaces consistent world-space sunlight, without shiny foliage.
        float directional=(lit-base)*0.7+0.28*(base-wrapped);
        lighting=max(0.12,lighting+brightness*directional*coverage*skyAlphaThreshold.w);
    }
    if (color.a <= skyAlphaThreshold.y)
        discard;
    return float4(color.rgb * lighting, color.a);
}
