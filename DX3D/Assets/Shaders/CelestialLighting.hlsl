struct Light
{
    float4 posRange; // xyz = position, w = range
    float4 dirSpot; // xyz = direction (normalized), w = spotHalfAngleRadians
    float4 colInt; // rgb = color, w = intensity
    int type; // 0=Dir, 1=Point, 2=Spot, 3=Star
    int shadowMapIndex;
    int2 _pad;
};
StructuredBuffer<Light> Lights : register(t1);

float starAttenuation(float distanceToStar, float halfDistance)
{
    float ratio = distanceToStar / max(halfDistance, 0.001);
    return rcp(1 + ratio * ratio);
}

// The high atmosphere remains lit a little past the surface terminator.
float3 skyIrradiance(float3 N, float3 position, int count)
{
    float3 sum = 0;
    [loop]
    for (int i = 0; i < count; ++i)
    {
        Light source = Lights[i];
        if (source.type != 0 && source.type != 3) continue;
        float3 ray = source.type == 3 ? source.posRange.xyz - position : -source.dirSpot.xyz;
        float dist = max(length(ray), 1e-5);
        float falloff = source.type == 3 ? starAttenuation(dist, source.posRange.w) : 1;
        float daylight = smoothstep(-0.24, 0.42, dot(N, ray / dist));
        sum += source.colInt.rgb * source.colInt.w * falloff * daylight;
    }
    return sum / (1 + sum);
}
