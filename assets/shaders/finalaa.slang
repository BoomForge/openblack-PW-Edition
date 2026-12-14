// Final native-resolution spatial AA, after lighting and before UI.
struct Vertex { float2 position; }
struct VOut { float4 position : SV_Position; }
struct AASettings { float4 values; } // inverse size, strength, edge diagnostic
[[vk::binding(0, 2)]] Sampler2D finishedScene;
[[vk::binding(0, 3)]] ConstantBuffer<AASettings> settings;
[shader("vertex")]
VOut vertexMain(Vertex input) { VOut o; o.position=float4(input.position,0,1); return o; }
float3 readColor(float2 uv) { return finishedScene.SampleLevel(saturate(uv),0).rgb; }
[shader("fragment")]
float4 fragmentMain(VOut input) : SV_Target {
    float2 px=settings.values.xy,uv=input.position.xy*px;
    float strength=saturate(settings.values.z);
    bool debug=settings.values.w>0.5;
    if(strength<=0.001&&!debug)return float4(readColor(uv),1);
    float3 m=readColor(uv),n=readColor(uv-float2(0,px.y)),s=readColor(uv+float2(0,px.y));
    float3 w=readColor(uv-float2(px.x,0)),e=readColor(uv+float2(px.x,0));
    float3 lo=min(m,min(min(n,s),min(w,e))),hi=max(m,max(max(n,s),max(w,e)));
    float3 span=hi-lo;
    float range=max(span.r,max(span.g,span.b));
    // Use a lower absolute threshold in deep shade: dark trunks against dark foliage
    // are important silhouettes too. Relative threshold still rejects flat areas.
    if(range<max(0.012,0.055*max(hi.r,max(hi.g,hi.b))))return float4(debug?float3(0,0,0):m,1);
    float3 nw=readColor(uv+px*float2(-1,-1)),ne=readColor(uv+px*float2(1,-1));
    float3 sw=readColor(uv+px*float2(-1,1)),se=readColor(uv+px*float2(1,1));
    float3 axis=float3(0.299,0.587,0.114);
    float lm=dot(m,axis),ln=dot(n,axis),ls=dot(s,axis),lw=dot(w,axis),le=dot(e,axis);
    float actualLum=max(lm,max(max(ln,ls),max(lw,le)))-min(lm,min(min(ln,ls),min(lw,le)));
    if(actualLum<range*0.40)axis=span.r>=max(span.g,span.b)?float3(1,0,0):(span.g>=span.b?float3(0,1,0):float3(0,0,1));
    lm=dot(m,axis);ln=dot(n,axis);ls=dot(s,axis);lw=dot(w,axis);le=dot(e,axis);
    float lnw=dot(nw,axis),lne=dot(ne,axis),lsw=dot(sw,axis),lse=dot(se,axis);
    float horizontal=2*abs(ln+ls-2*lm)+abs(lnw+lsw-2*lw)+abs(lne+lse-2*le);
    float vertical=2*abs(lw+le-2*lm)+abs(lnw+lne-2*ln)+abs(lsw+lse-2*ls);
    bool acrossY=horizontal>=vertical;
    float a=acrossY?ln:lw,b=acrossY?ls:le;
    float da=abs(a-lm),db=abs(b-lm);
    float2 normal=acrossY?float2(0,px.y):float2(px.x,0);
    if(da>db)normal=-normal;
    float opposite=da>db?a:b,gradient=max(da,db);
    float2 tangent=acrossY?float2(px.x,0):float2(0,px.y);
    float edgeLevel=(lm+opposite)*0.5;
    float2 edgeUV=uv+normal*0.5;
    float threshold=max(0.005,gradient*0.25);
    float d0=1,d1=1,v0=0,v1=0;
    bool done0=false,done1=false;
    [unroll] for(int i=0;i<4;++i){
        float dist=i==0?1.0:(i==1?2.0:(i==2?4.0:8.0));
        if(!done0){d0=dist;v0=dot(readColor(edgeUV-tangent*dist),axis)-edgeLevel;done0=abs(v0)>=threshold;}
        if(!done1){d1=dist;v1=dot(readColor(edgeUV+tangent*dist),axis)-edgeLevel;done1=abs(v1)>=threshold;}
    }
    float endValue=d0<d1?v0:v1;
    bool found=d0<d1?done0:done1;
    bool valid=found&&((endValue<0)!=(lm-edgeLevel<0));
    float edgeOffset=valid?max(0.0,0.5-min(d0,d1)/max(d0+d1,1.0)):0.0;
    float average=(2*(ln+ls+lw+le)+lnw+lne+lsw+lse)/12.0;
    float localRange=max(max(lm,max(max(ln,ls),max(lw,le)))-min(lm,min(min(ln,ls),min(lw,le))),0.001);
    float sub=saturate(abs(average-lm)/localRange);
    sub=sub*sub*(3.0-2.0*sub);
    // Do not square the subpixel term a second time. That left short staircase
    // edges almost unchanged even at full strength.
    float offset=max(edgeOffset,0.65*sub)*strength;
    float3 filtered=readColor(uv+normal*min(offset,0.5));
    // Detect a coherent perpendicular pair on the other side of a silhouette.
    // This catches one-pixel stair corners when both endpoint searches stop
    // at equal distances (zero directional offset). Reject incoherent texture
    // detail and straight axis-aligned edges; preserve the source interior.
    float gxW=lw-lm,gxE=le-lm,gyN=ln-lm,gyS=ls-lm;
    float gx=abs(gxW)>abs(gxE)?gxW:gxE;
    float gy=abs(gyN)>abs(gyS)?gyN:gyS;
    float3 cx=abs(gxW)>abs(gxE)?w:e;
    float3 cy=abs(gyN)>abs(gyS)?n:s;
    float3 diagonal=abs(gyN)>abs(gyS)?(abs(gxW)>abs(gxE)?nw:ne):(abs(gxW)>abs(gxE)?sw:se);
    float coherence=1.0-smoothstep(0.16,0.50,abs(dot(cx-cy,axis))/localRange);
    float diagAgreement=1.0-smoothstep(0.20,0.65,abs(dot(diagonal-(cx+cy)*0.5,axis))/localRange);
    float corner=(gx*gy>0.0?1.0:0.0)*smoothstep(0.25,0.75,min(abs(gx),abs(gy))/localRange)*coherence*diagAgreement;
    float cornerWeight=corner*strength*0.38;
    float3 cornerFiltered=lerp(m,(cx+cy)*0.5,cornerWeight);
    filtered=lerp(filtered,cornerFiltered,corner);
    if(debug)return float4(float3(corner, min(1.0,offset*2.0),0.12),1);
    return float4(filtered,1);
}
