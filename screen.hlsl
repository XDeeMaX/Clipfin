// The duplication texture is in the panel's unrotated coordinate system.
cbuffer Options : register(b0) {
    float4 rot;        // source U basis, V basis
    float2 offset;
    float2 size;
    float2 cursorPos;
    float2 cursorSize;
    float useLinear, white; float2 cover;
}
struct Vertex { float4 pos : SV_POSITION; float2 uv : TEXCOORD; };
Vertex VS(uint i : SV_VertexID) {
    Vertex v;
    v.uv = float2((i<<1)&2,i&2);
    v.pos = float4(v.uv * float2(2,-2)+float2(-1,1),0,1);
    return v;
}
Texture2D screen : register(t0);
Texture2D pointerIcon : register(t1);
SamplerState linearClamp : register(s0);
float4 PS(Vertex v) : SV_TARGET {
    v.uv = (v.uv-0.5)*cover+0.5;
    if(any(v.uv<0)||any(v.uv>1))return float4(0,0,0,1);
    float2 src = offset + float2(dot(v.uv, rot.xy), dot(v.uv, rot.zw));
    float4 bg = screen.SampleLevel(linearClamp,src,0);
    if(useLinear>0.5) {
        float3 vlin=saturate(bg.rgb/white);
        bg.rgb=lerp(12.92*vlin,1.055*pow(vlin,1.0/2.4)-0.055,step(.0031308,vlin));
    }
    float2 p = v.uv*size - cursorPos;
    if(all(p>=0) && all(p<cursorSize)) {
        float4 c = pointerIcon.Load(int3(p,0));
        bg.rgb=lerp(bg.rgb,c.rgb,c.a);
    }
    return float4(bg.rgb,1);
}


