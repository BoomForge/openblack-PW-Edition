// PW camera-local rain and terrain-aligned impact sprites. Render-only.
struct Vertex { float2 position; }
struct VOut { float4 position : SV_Position; float2 uv; nointerpolation float4 style; }
struct RainData {
    float4x4 viewProjection;
    float4 right;
    float4 up;
    float4 mode; // splash flag, wind lean, daylight, spare
    float4 centers[96]; // xyz, half width
    float4 attributes[96]; // streak: half length, opacity; splash: normal x/z, age, opacity
}
[[vk::binding(0, 1)]] ConstantBuffer<RainData> rain;
[shader("vertex")]
VOut vertexMain(Vertex input,uint instanceID : SV_InstanceID) {
    VOut output;
    float4 c=rain.centers[instanceID],a=rain.attributes[instanceID];
    float3 offset;
    if(rain.mode.x>0.5) {
        float3 n=normalize(float3(a.x,sqrt(max(0.001,1.0-a.x*a.x-a.y*a.y)),a.y));
        float3 tangent=normalize(cross(float3(0,0,1),n));
        float3 bitangent=cross(n,tangent);
        offset=(tangent*input.position.x+bitangent*input.position.y)*c.w;
        output.style=float4(1.0,a.z,a.w,rain.mode.z);
    } else {
        offset=rain.right.xyz*input.position.x*c.w+rain.up.xyz*input.position.y*a.x;
        output.style=float4(0.0,0.0,a.y,rain.mode.z);
    }
    output.position=mul(rain.viewProjection,float4(c.xyz+offset,1));
    output.uv=input.position;
    return output;
}
[shader("fragment")]
float4 fragmentMain(VOut input) : SV_Target {
    float2 uv=input.uv;
    float alpha;
    if(input.style.x>0.5) {
        // Expanding broken ring and a few tiny droplets. No texture or physics.
        float r=length(uv);
        float angle=atan2(uv.y,uv.x);
        float ring=1.0-smoothstep(0.035,0.19,abs(r-lerp(0.24,0.77,input.style.y)));
        float broken=smoothstep(-0.65,0.1,sin(angle*7.0+input.style.y*5.0));
        float flecks=(1.0-smoothstep(0.025,0.09,abs(r-0.48)))*smoothstep(0.84,0.98,cos(angle*5.0));
        float center=(1.0-smoothstep(0.03,0.22,r))*pow(1.0-input.style.y,2.0);
        alpha=(ring*(0.40+0.60*broken)+flecks*0.75*(1.0-input.style.y)+center)*input.style.z;
    } else {
        alpha=(1.0-smoothstep(0.10,0.9,abs(uv.x)))*(1.0-smoothstep(0.15,1.0,abs(uv.y)))*input.style.z;
    }
    if(alpha<0.004) discard;
    return float4(float3(0.72,0.86,0.94)*lerp(0.38,1.0,input.style.w),saturate(alpha));
}
