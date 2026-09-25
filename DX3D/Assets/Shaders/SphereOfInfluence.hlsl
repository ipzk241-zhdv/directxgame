cbuffer TransformBuffer : register(b0)
{
    matrix World;
    matrix View;
    matrix Projection;
};

cbuffer ColorBuffer : register(b1)
{
    float4 sphereColor;
};

struct VS_INPUT
{
    float3 position : POSITION;
};

struct PS_INPUT
{
    float4 position : SV_POSITION;
};

PS_INPUT VSMain(VS_INPUT input)
{
    PS_INPUT output;
    matrix mvp = mul(World, mul(View, Projection));
    output.position = mul(float4(input.position, 1.0f), mvp);
    return output;
}

float4 PSMain(PS_INPUT input) : SV_TARGET
{
    return sphereColor;
}
