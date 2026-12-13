cbuffer ConstantBuffer : register(b0)
{
    matrix World;
    matrix View;
    matrix Projection;
};

struct VS_INPUT
{
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 texcoord : TEXCOORD;
    float4 color : COLOR;
};

struct PS_INPUT
{
    float4 position : SV_POSITION;
    float4 color : COLOR;
};

PS_INPUT VSMain(VS_INPUT input)
{
    PS_INPUT output;
    matrix mvp = mul(World, mul(View, Projection));
    output.position = mul(float4(input.position, 1.0f), mvp);
    output.color = input.color;
    return output;
}

float4 PSMain(PS_INPUT input) : SV_TARGET
{
    return input.color;
}

cbuffer LineStyle : register(b1)
{
    float2 ViewportSize;
    float PixelWidth;
    float Padding;
};

// Clip before perspective division, then expand a line into a pixel-width quad.
bool ClipLine(inout PS_INPUT a, inout PS_INPUT b, float da, float db)
{
    if (da < 0 && db < 0) return false;
    if (da < 0 || db < 0) {
        float t = da / (da - db);
        PS_INPUT hit;
        hit.position = lerp(a.position, b.position, t);
        hit.color = lerp(a.color, b.color, t);
        if (da < 0) a = hit; else b = hit;
    }
    return true;
}

[maxvertexcount(4)]
void GSMain(line PS_INPUT input[2], inout TriangleStream<PS_INPUT> stream)
{
    PS_INPUT a = input[0], b = input[1];
    if (!ClipLine(a, b, a.position.w - 1e-5, b.position.w - 1e-5)) return;
    // Reversed Z: w - z clips the near plane, z clips the far plane.
    if (!ClipLine(a, b, a.position.w - a.position.z, b.position.w - b.position.z)) return;
    if (!ClipLine(a, b, a.position.z, b.position.z)) return;
    float2 direction = (b.position.xy / b.position.w - a.position.xy / a.position.w) * ViewportSize;
    float lengthSquared = dot(direction, direction);
    if (lengthSquared < 1e-10) return;
    float2 offset = float2(-direction.y, direction.x) * rsqrt(lengthSquared) * PixelWidth / ViewportSize;
    PS_INPUT vertex = a;
    vertex.position.xy = a.position.xy + offset * a.position.w; stream.Append(vertex);
    vertex.position.xy = a.position.xy - offset * a.position.w; stream.Append(vertex);
    vertex = b;
    vertex.position.xy = b.position.xy + offset * b.position.w; stream.Append(vertex);
    vertex.position.xy = b.position.xy - offset * b.position.w; stream.Append(vertex);
    stream.RestartStrip();
}
