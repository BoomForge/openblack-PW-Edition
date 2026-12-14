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
    nointerpolation float4 groundTint;
}

struct TreeCamera
{
    float4x4 viewProjection;
    float4 islandExtent;
    uint4 offsets; // model matrix offset, sway parameter offset
}

[[vk::binding(0, 0)]] Sampler2D heightMap;
[[vk::binding(1, 0)]] StructuredBuffer<float4x4> matrices;
[[vk::binding(2, 0)]] StructuredBuffer<float4> swayParameters;
[[vk::binding(0, 1)]] ConstantBuffer<TreeCamera> camera;
[[vk::binding(0, 2)]] Sampler2D diffuseTexture;
[[vk::binding(1, 2)]] Sampler2D materialTexture;
struct MaterialSettings { float4 skyAlphaThreshold; float4 eyeAndPBR; float4 surface; }
[[vk::binding(0, 3)]] ConstantBuffer<MaterialSettings> material;

[shader("vertex")]
VOut vertexMain(Vertex input, uint instanceID : SV_InstanceID)
{
    float4x4 model = matrices[camera.offsets.x + instanceID];
    float4 sway = swayParameters[camera.offsets.y + instanceID];
    float directionLength = length(sway.xy);
    float2 windDirection = directionLength > 0 ? sway.xy / directionLength : float2(0, 0);
    float4 worldPosition = mul(model, float4(input.position, 1));
    float3 base = mul(model, float4(0, 0, 0, 1)).xyz;
    if(camera.offsets.z==1) {
        // Scatter already uses the exact triangle height and ground-centred model.
        // Scale wind in world units, not in the original crop mesh's local units.
        worldPosition.xz += sway.xy * sin(sway.z+sway.w) * max(0.0,worldPosition.y-base.y);
    } else {
        worldPosition.xz += windDirection * sin(sway.z * 0.08 * sway.w) * input.position.y;
        if(camera.offsets.z!=2){
            float2 uv = (base.xz - camera.islandExtent.xy) / (camera.islandExtent.zw - camera.islandExtent.xy);
            worldPosition.y += heightMap.SampleLevel(uv, 0).r * 170.85 - base.y;
        }
    }

    VOut output;
    output.position = mul(camera.viewProjection, worldPosition);
    output.worldPosition = worldPosition;
    output.uv = input.uv;
    output.normal = input.normal;
    output.worldNormal = mul(model,float4(input.normal,0)).xyz;
    output.groundTint=float4(1,1,1,0);
    if(camera.offsets.z==1&&camera.offsets.w!=0) output.groundTint=swayParameters[camera.offsets.w+instanceID];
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

float3 mapNormal(float3 n,float3 p,float2 uv,float2 xy,float strength)
{
    float3 dx=ddx(p),dy=ddy(p);
    float2 du=ddx(uv),dv=ddy(uv);
    float det=du.x*dv.y-du.y*dv.x;
    if(abs(det)<0.00000001) return n;
    float3 t=(dx*dv.y-dy*du.y)/det;
    float3 b=(dy*du.x-dx*dv.x)/det;
    t-=n*dot(t,n);b-=n*dot(b,n);
    t*=rsqrt(max(dot(t,t),0.000001));b*=rsqrt(max(dot(b,b),0.000001));
    xy*=strength;
    return normalize(n*sqrt(max(0.01,1.0-dot(xy,xy)))+t*xy.x+b*xy.y);
}

[shader("fragment")]
float4 fragmentMain(VOut input) : SV_Target
{
    float4 skyAlphaThreshold=material.skyAlphaThreshold;
    float brightness = skyAlphaThreshold.x / 2.0;
    float ambient = brightness * 0.25 + 0.75;
    float3 lightDirection = normalize(float4(-4000, 1300, -1435, 1) - input.worldPosition).xyz;
    float lighting = ambient + brightness * max(dot(input.normal, lightDirection), 0.0) * 0.25;
    // Gentle wrapped diffuse reduces the hard contrast of legacy polygon lighting.
    float3 normal = input.normal * rsqrt(max(dot(input.normal, input.normal), 0.000001));
    float wrapped = saturate((dot(normal, lightDirection) + 0.45) / 1.45);
    float soft = 0.68 + brightness * (0.12 + 0.24 * wrapped);
    lighting = lerp(lighting, soft, saturate(skyAlphaThreshold.z));
    float4 color = diffuseTexture.Sample(input.uv);
    // Screen-space alpha derivatives are evaluated before any discard.
    // Encoded surface.z: 0 opaque, 1 hard cutout, >2 soft coverage.
    float alphaGradient = fwidth(color.a);
    // Recolour toward the underlying blended terrain albedo, preserving texture detail and alpha.
    if(input.groundTint.a>0.001){
        float luma=dot(color.rgb,float3(0.299,0.587,0.114));
        float detail=clamp(luma/max(material.surface.w,0.05),0.42,1.65);
        float3 matched=saturate(input.groundTint.rgb*detail*1.12);
        color.rgb=lerp(color.rgb,matched,input.groundTint.a);
    }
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
    float3 shaded=color.rgb*lighting;
    if(material.eyeAndPBR.w>0.001)
    {
        float3 n=input.worldNormal*rsqrt(max(dot(input.worldNormal,input.worldNormal),0.000001));
        float3 v=normalize(material.eyeAndPBR.xyz-input.worldPosition.xyz+float3(0.00001,0,0));
        if(material.surface.z>0.5 && dot(n,v)<0.0) n=-n;
        float rough=0.85,metal=0.0;
        if(material.surface.x>0.5)
        {
            float4 map=materialTexture.Sample(input.uv);
            n=mapNormal(n,input.worldPosition.xyz,input.uv,map.xy*2.0-1.0,skyAlphaThreshold.w);
            rough=map.z;metal=map.w;
        }
        else
        {
            float height=dot(color.rgb,float3(0.299,0.587,0.114));
            n=reliefNormal(n,input.worldPosition.xyz,height,skyAlphaThreshold.w*0.22);
        }
        if(material.surface.z>0.5) {rough=max(rough,0.72);metal=0.0;}
        float3 light=normalize(float3(-0.55,0.65,-0.38));
        float3 pbr=pbrLight(color.rgb,n,v,light,rough,metal,brightness,material.surface.y);
        shaded=lerp(shaded,pbr,material.eyeAndPBR.w);
    }
    if(material.surface.z>=2.0){
        // At maximum softness retain the actual filtered alpha, not a narrow
        // threshold band. This also works on magnified leaves with tiny fwidth.
        bool diagnostic=material.surface.z>=4.0;
        float softness=saturate(material.surface.z-(diagnostic?4.0:2.0));
        float halfWidth=clamp(alphaGradient*0.75,0.025,0.25);
        float cutoff=skyAlphaThreshold.y;
        float hard=smoothstep(cutoff-halfWidth,cutoff+halfWidth,color.a);
        float native=saturate((color.a-0.015)/0.985);
        float coverage=softness<=0.001?step(cutoff,color.a):lerp(hard,native,softness);
        if(coverage<=0.015||color.a<=0.015)discard;
        if(diagnostic){
            // Green opaque interiors, magenta partial coverage; unaffected
            // materials keep their usual shading.
            return float4(lerp(float3(1,0.05,0.65),float3(0.1,1,0.1),smoothstep(0.8,0.99,coverage)),max(coverage,0.3));
        }
        return float4(shaded,coverage);
    }
    if (color.a <= skyAlphaThreshold.y)
        discard;
    return float4(shaded, color.a);
}
