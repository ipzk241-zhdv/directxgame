cbuffer Camera : register(b0)
{
    row_major float4x4 clipToWorld;
};

TextureCube<float4> sky : register(t0);
SamplerState skySampler : register(s0);

struct SkyVertex
{
    float4 position : SV_POSITION;
    float3 direction : TEXCOORD0;
};

SkyVertex VSMain(uint id : SV_VertexID)
{
    // One oversized triangle covers the viewport, with no vertex buffer.
    float2 corner = float2((id << 1) & 2, id & 2);
    float2 ndc = corner * float2(2, -2) + float2(-1, 1);
    SkyVertex output;
    output.position = float4(ndc, 1, 1); // Only pass where depth is still clear.
    output.direction = mul(float4(ndc, 0, 1), clipToWorld).xyz;
    return output;
}

float4 PSMain(SkyVertex input) : SV_TARGET
{
    return sky.Sample(skySampler, normalize(input.direction));
}
