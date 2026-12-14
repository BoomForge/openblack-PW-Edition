struct Vertex
{
    float3 position;
    float3 weight;
    // LandVertex stores these attributes as four packed bytes each.
    uint firstMaterialID;
    uint secondMaterialID;
    uint materialBlendCoefficient;
    uint lightLevel;
    float waterAlpha;
}

struct VOut
{
    float4 position : SV_Position;
    float2 uv;
    float2 materialUv;
    float2 footprintUv;
    float3 weight;
    nointerpolation uint3 firstMaterialID;
    nointerpolation uint3 secondMaterialID;
    float3 materialBlend;
    float lightLevel;
    float waterAlpha;
    float distance;
    float3 worldPosition;
    float3 smoothNormal;
}

struct Camera
{
    float4x4 view;
    float4x4 viewProjection;
}

struct Block
{
    float4 positionAndSize;
    float4 islandExtent;
    float4 heightGrid; // resolution xy, cell size, height range
}

struct Terrain
{
    float4 skyAndBump;
    float4 eyeAndPBR;
    float4 surface;
    float4 tiling; // global repeats, bump repeats, detail repeats, spare
    float4 layerTiling[64]; // 256 byte-indexed material slots, packed as float4
    float4 grassSurface; // strength, transition start/end, min coverage
    float4 grassLimits; // min/max normal Y, min/max altitude
    float4 grassPattern; // clump strength/size, density amount
    float4 grassLayers[4]; // 16 exactly represented 16-bit masks
}

[[vk::binding(0, 0)]] Sampler2D terrainHeight;
[[vk::binding(0, 1)]] ConstantBuffer<Camera> camera;
[[vk::binding(1, 1)]] ConstantBuffer<Block> block;
[[vk::binding(0, 3)]] ConstantBuffer<Terrain> terrain;
[[vk::binding(0, 2)]] Sampler2DArray materials;
[[vk::binding(1, 2)]] Sampler2D bumpTexture;
[[vk::binding(2, 2)]] Sampler2D smallBumpTexture;
[[vk::binding(3, 2)]] Sampler2D footprintTexture;
[[vk::binding(4, 2)]] Sampler2DArray originalMappingMaterials;

uint3 unpackBytes(uint packed)
{
    return uint3(packed, packed >> 8, packed >> 16) & 255;
}

[shader("vertex")]
VOut vertexMain(Vertex input)
{
    float4 worldPosition = float4(input.position.x + block.positionAndSize.x, input.position.y,
                                 input.position.z + block.positionAndSize.y, 1.0);
    VOut output;
    output.position = mul(camera.viewProjection, worldPosition);
    output.uv = input.position.zx / block.positionAndSize.wz;
    // Global coordinates keep fractional repeat counts aligned across blocks.
    output.materialUv = worldPosition.zx / block.positionAndSize.wz;
    output.footprintUv = (worldPosition.xz - block.islandExtent.xy) /
                         (block.islandExtent.zw - block.islandExtent.xy);
    output.footprintUv.y = 1.0 - output.footprintUv.y;
    output.weight = input.weight;
    output.firstMaterialID = unpackBytes(input.firstMaterialID);
    output.secondMaterialID = unpackBytes(input.secondMaterialID);
    output.materialBlend = float3(unpackBytes(input.materialBlendCoefficient)) / 255.0;
    output.lightLevel = float(input.lightLevel & 255) / 255.0;
    output.waterAlpha = input.waterAlpha;
    output.distance = mul(camera.view, worldPosition).z;
    output.worldPosition=worldPosition.xyz;
    // Sample the same global height grid at shared vertices, across block boundaries.
    float2 grid=(worldPosition.xz-block.islandExtent.xy)/block.heightGrid.z;
    float2 stepUV=1.0/block.heightGrid.xy;
    float2 uv=(grid+0.5)*stepUV;
    float hx0=terrainHeight.SampleLevel(uv-float2(stepUV.x,0),0).r;
    float hx1=terrainHeight.SampleLevel(uv+float2(stepUV.x,0),0).r;
    float hz0=terrainHeight.SampleLevel(uv-float2(0,stepUV.y),0).r;
    float hz1=terrainHeight.SampleLevel(uv+float2(0,stepUV.y),0).r;
    output.smoothNormal=normalize(float3((hx0-hx1)*block.heightGrid.w,2.0*block.heightGrid.z,(hz0-hz1)*block.heightGrid.w));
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


// GGX direct-light response with approximate sky ambient.
float3 pbrLight(float3 albedo,float3 n,float3 v,float3 l,float rough,float metal,float daylight,float specular)
{
    float3 base=pow(saturate(albedo),2.2);
    rough=clamp(rough,0.28,1.0);
    float3 h=normalize(v+l+float3(0.00001,0,0));
    float nl=saturate(dot(n,l)),nv=max(0.05,saturate(dot(n,v)));
    float nh=saturate(dot(n,h)),vh=saturate(dot(v,h));
    float a=rough*rough,a2=a*a;
    float d=nh*nh*(a2-1.0)+1.0;
    float D=a2/max(3.14159*d*d,0.0001);
    float k=(rough+1.0)*(rough+1.0)/8.0;
    float G=(nl/max(nl*(1.0-k)+k,0.001))*(nv/max(nv*(1.0-k)+k,0.001));
    float3 f0=lerp(float3(0.04,0.04,0.04),base,metal);
    float3 F=f0+(1.0-f0)*pow(1.0-vh,5.0);
    float3 diffuse=(1.0-F)*(1.0-metal)*base/3.14159;
    float3 spec=D*G*F/max(4.0*nl*nv,0.001);
    float sky=lerp(0.08,0.38,daylight);
    float3 lit=base*sky*(1.0-metal*0.65)+daylight*nl*(diffuse*2.4+spec*specular*1.6);
    return pow(max(lit,0.0),1.0/2.2);
}

float3 sampleTerrainLayer(VOut input,uint id)
{
    float mode=terrain.layerTiling[id>>2][id&3];
    // Clamp-sampled original block mapping for unique/nonseamless art.
    if(mode<0.0)
    {
        float2 uv=mode<-1.5?float2(1.0-input.footprintUv.y,input.footprintUv.x):input.uv;
        return originalMappingMaterials.Sample(float3(uv,id)).rgb;
    }
    float repeats=mode>0.0?mode:terrain.tiling.x;
    return materials.Sample(float3(input.materialUv*repeats,id)).rgb;
}
float grassLayerAllowed(uint id)
{
    uint index=id>>4;
    uint bits=uint(terrain.grassLayers[index>>2][index&3]);
    return float((bits>>(id&15))&1);
}
// Filtered world-space tonal detail. Uses existing terrain detail texture;
// no new draw calls, geometry, texture binding or texture residency.
[shader("fragment")]
float4 fragmentMain(VOut input) : SV_Target
{
    if (input.waterAlpha == 0.0)
        discard;

    float3 color = float3(0.0);
    for (int i = 0; i < 3; ++i)
    {
        float3 first = sampleTerrainLayer(input,input.firstMaterialID[i]);
        float3 second = sampleTerrainLayer(input,input.secondMaterialID[i]);
        color += lerp(first, second, input.materialBlend[i]) * input.weight[i];
    }
    float3 face=cross(ddx(input.worldPosition),ddy(input.worldPosition));
    float3 geometric=face*rsqrt(max(dot(face,face),0.000001));
    if(geometric.y<0.0) geometric=-geometric;
    float3 smooth=normalize(input.smoothNormal);
    // Evaluate derivatives before divergent material branches.
    float2 turfCoord=input.worldPosition.xz;
    float pixelSpan=max(length(ddx(turfCoord)),length(ddy(turfCoord)));
    if(terrain.grassSurface.x>0.001&&input.waterAlpha>0.999&&geometric.y>=terrain.grassLimits.x&&geometric.y<=terrain.grassLimits.y&&input.worldPosition.y>=terrain.grassLimits.z&&input.worldPosition.y<=terrain.grassLimits.w){
        float coverage=0;
        for(int i=0;i<3;++i)coverage+=lerp(grassLayerAllowed(input.firstMaterialID[i]),grassLayerAllowed(input.secondMaterialID[i]),input.materialBlend[i])*input.weight[i];
        float mask=smoothstep(max(0.0,terrain.grassSurface.w-0.05),max(terrain.grassSurface.w+0.001,min(1.0,terrain.grassSurface.w+0.12)),coverage);
        float distanceToEye=length(input.worldPosition-terrain.eyeAndPBR.xyz);
        float lod=lerp(0.20,1.0,smoothstep(terrain.grassSurface.y,terrain.grassSurface.z,distanceToEye));
        if(mask>0.001){
            float2 uv=turfCoord*float2(0.7,1.3);
            float fine=smallBumpTexture.SampleLevel(uv,0).r;
            fine=lerp(fine,0.5,smoothstep(0.08,0.45,pixelSpan));
            float broad=smallBumpTexture.SampleLevel(turfCoord/max(terrain.grassPattern.y,1.0)*0.15,0).r;
            float patch=lerp(1.0,0.68+0.42*broad,terrain.grassPattern.x);
            float amount=terrain.grassSurface.x*terrain.grassPattern.z*mask*lod;
            float shade=(0.88+0.24*fine)*patch;
            float3 turf=saturate(color*shade*1.07);
            color=lerp(color,turf,amount);
        }
    }
    float3 surfaceNormal=normalize(lerp(geometric,smooth,saturate(terrain.surface.y)));
    if(terrain.skyAndBump.w>0.001)
    {
        float3 n=surfaceNormal;
        float h=dot(color,float3(0.299,0.587,0.114));
        float3 bump=reliefNormal(n,input.worldPosition,h,0.45);
        float3 light=normalize(float3(-0.55,0.65,-0.38));
        float direct=saturate(dot(bump,light));
        float diffuse=0.72+0.58*direct;
        float fade=1.0-smoothstep(120.0,600.0,abs(input.distance));
        // Broad slope lighting remains visible at distance; fine relief fades out.
        float broad=0.72+0.58*saturate(dot(n,light));
        float response=lerp(broad,diffuse,fade);
        float coastal=smoothstep(0.0,1.0,input.waterAlpha);
        color*=lerp(1.0,response,terrain.skyAndBump.w*coastal*saturate(terrain.skyAndBump.x/2.0));
    }
    if(terrain.eyeAndPBR.w>0.001)
    {
        float3 n=surfaceNormal;
        float3 v=normalize(terrain.eyeAndPBR.xyz-input.worldPosition+float3(0.00001,0,0));
        float3 light=normalize(float3(-0.55,0.65,-0.38));
        float height=dot(color,float3(0.299,0.587,0.114));
        n=reliefNormal(n,input.worldPosition,height,0.30*(1.0-smoothstep(120.0,600.0,abs(input.distance))));
        float3 lit=pbrLight(color,n,v,light,lerp(0.86,0.38,terrain.surface.z),0.0,saturate(terrain.skyAndBump.x/2.0),terrain.surface.x);
        color=lerp(color,lit,saturate(terrain.eyeAndPBR.w)*smoothstep(0.0,1.0,input.waterAlpha));
    }
    color *= lerp(1.0, bumpTexture.Sample(input.materialUv*terrain.tiling.y).r * 2.0, terrain.skyAndBump.y);
    if (input.distance < 200.0)
    {
        float strength = (1.0 - input.distance / 200.0) * terrain.skyAndBump.z;
        color *= 1.0 - smallBumpTexture.Sample(input.materialUv*terrain.tiling.z).r * strength;
    }
    float4 footprint = footprintTexture.Sample(input.footprintUv);
    color = lerp(color, footprint.rgb, footprint.a);
    color *= lerp(0.25, clamp(input.lightLevel * 2.0, 0.5, 1.0), terrain.skyAndBump.x / 2.0);
    if(terrain.surface.z>0.001){
        float wet=terrain.surface.z*smoothstep(0.6,1.0,input.waterAlpha);
        float3 n=surfaceNormal;
        float3 v=normalize(terrain.eyeAndPBR.xyz-input.worldPosition+float3(0.00001,0,0));
        float3 h=normalize(v+normalize(float3(-0.55,0.65,-0.38))+float3(0.00001,0,0));
        float sheen=pow(saturate(dot(n,h)),24.0)*0.16;
        float puddle=0.35+0.65*smoothstep(0.7,1.0,n.y);
        color=color*(1.0-wet*0.23)+sheen*wet*puddle;
    }
    return float4(color, input.waterAlpha);
}
