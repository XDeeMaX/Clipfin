#pragma once
inline constexpr const char* program=R"(
cbuffer c { float t;float frame;float w;float h;}
float4 vs(uint i : SV_VERTEXID):SV_POSITION{
    return float4(i==1?3:-1,i==2?-3:1,0,1);
}
float4 ps(float4 p:SV_POSITION):SV_TARGET{
    float2 q=p.xy/float2(w,h);
    float3 bg=lerp(float3(.10,.13,.18),float3(.18,.36,.49),1-q.y);
    float3 light=float3(1,.57,.35);
    float3 cool=float3(.23,.79,.73);
    float2 a=(q-float2(.35+.15*sin(t),.32))*float2(w/h,1);
    bg=lerp(bg,light,saturate((.078-length(a))*600));
    for(int i=0;i<6;i++){
        float z = q.y - (.45+.098*i+.075*sin(q.x*5+t*1.7+i)+.05*cos(q.x*11+i+t*.6));
        bg=lerp(bg,lerp(cool,float3(.066,.091,.14),.18*i),saturate(z*400));
    }
    if(q.y<.06 && q.x<.06)bg=light;
    if(q.y>.94 && q.x>.94)bg=cool;
    if(q.y>.88&&q.y<.93&&q.x>=.31&&q.x<.69) {
        uint k=uint((q.x-.31)/.038);
        bg=(((uint(frame)>>k)&1)>.5)?.85:.18;
    }
    return float4(bg,1);
})";
