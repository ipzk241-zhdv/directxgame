cbuffer Glow : register(b0)
{
    row_major float4x4 projection;
    float3 center;
    float projectedRadius;
    float3 glowColor;
    float width;
    row_major float4x4 inverseView;
    float3 worldCenter;
    float radius;
    int lightCount;
    int atmosphere;
    float2 padding;
};

struct GlowVertex
{
    float4 position : SV_Position;
    float2 offset : TEXCOORD0;
    float3 radial : TEXCOORD1;
};

GlowVertex VSMain(uint id : SV_VertexID)
{
    // Two triangles facing the eye, even near the edge of a wide field of view.
    static const float2 corners[6] = {
        float2(-1,-1), float2(-1,1), float2(1,1),
        float2(-1,-1), float2(1,1), float2(1,-1)
    };
    float3 axis = normalize(center);
    float3 up = abs(axis.y) < 0.99 ? float3(0,1,0) : float3(1,0,0);
    float3 right = normalize(cross(up, axis));
    up = cross(axis, right);
    GlowVertex output;
    output.offset = corners[id] * (1 + width);
    output.radial = right * output.offset.x + up * output.offset.y;
    float3 pos = center + projectedRadius * output.radial;
    output.position = mul(float4(pos, 1), projection);
    return output;
}

float4 PSMain(GlowVertex input) : SV_Target
{
    // The opaque star already hides the center. Fade smoothly to zero at the edge.
    float t = saturate((length(input.offset) - 1) / width);
    if (atmosphere)
    {
        // At the silhouette the eye ray is tangent to the sphere. Reconstruct
        // that point's normal so the outer glow follows the surface lighting.
        float ratio = radius / length(center);
        float3 radial = input.radial / max(length(input.radial), 1e-5);
        float3 normalView = radial * sqrt(saturate(1 - ratio * ratio)) - normalize(center) * ratio;
        float3 N = mul(float4(normalView, 0), inverseView).xyz;
        float3 sky = skyIrradiance(N, worldCenter + radius * N, lightCount);
        float fade = exp(-3.5 * t) * (1 - smoothstep(0.6, 1, t));
        return float4(glowColor * sky * fade, 0);
    }
    float intensity = (0.52 * exp(-12 * t) + 0.48 * exp(-3 * t)) * (1 - smoothstep(0.65, 1, t));
    return float4(glowColor * intensity, 0);
}
