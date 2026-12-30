cbuffer Draw : register(b0) {
    float2 origin, axisX;
    float2 axisY, viewport;
    float4 uv;
    float4 tint;
    float2 size;
    float radius, stroke;
    float4 multiply, offset;
    uint mode;
};
Texture2D image : register(t0);
SamplerState linearClamp : register(s0);
struct Vertex {
    float4 position : SV_Position;
    float2 p : TEXCOORD0;
};
Vertex vs(uint id : SV_VertexID) {
    Vertex o;
    o.p = float2(id & 1, id >> 1);
    float2 pixel = origin + axisX * o.p.x + axisY * o.p.y;
    o.position = float4(pixel / viewport * float2(2,-2) + float2(-1,1), 0, 1);
    return o;
}
float4 ps(Vertex i) : SV_Target {
    float4 c = 1;
    if (mode != 0) c = image.Sample(linearClamp, uv.xy + i.p * uv.zw);
    if (mode != 2) {
        c = saturate(c * multiply + offset);
        c.rgb *= c.a;
    }
    c *= float4(tint.rgb * tint.a, tint.a);
    if (radius > 0 || stroke > 0) {
        float2 d = abs(i.p - .5) * size - size * .5 + radius;
        float dist = length(max(d, 0)) + min(max(d.x, d.y), 0) - radius;
        c *= saturate(.5 - dist);
        if (stroke > 0) c *= saturate(.5 + dist + stroke);
    }
    return c;
}
