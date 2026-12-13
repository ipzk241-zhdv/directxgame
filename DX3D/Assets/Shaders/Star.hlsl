// Compiled with Basic.hlsl's vertex outputs, material buffer and tone mapper.
float starHash(float3 cell)
{
    float3 p = frac(cell * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}

// Interpolate eight lattice values instead of projecting a flat image onto a sphere.
float starNoise(float3 p)
{
    float3 cell = floor(p);
    float3 f = frac(p);
    f = f * f * (3 - 2 * f);
    float4 low = float4(starHash(cell), starHash(cell + float3(1,0,0)),
                        starHash(cell + float3(0,1,0)), starHash(cell + float3(1,1,0)));
    cell.z += 1;
    float4 high = float4(starHash(cell), starHash(cell + float3(1,0,0)),
                         starHash(cell + float3(0,1,0)), starHash(cell + float3(1,1,0)));
    float4 slice = lerp(low, high, f.z);
    float2 row = lerp(slice.xz, slice.yw, f.x);
    return lerp(row.x, row.y, f.y);
}

float starLayer(float3 p, float pixelWidth, float frequency, float3 drift)
{
    float weight = 1 - smoothstep(0.35, 1.1, pixelWidth * frequency);
    if (weight == 0) return 0;
    return (starNoise(p * frequency + surfaceTime * drift) - 0.5) * weight;
}

float4 StarPS(VSOutput input) : SV_Target
{
    float3 p = normalize(input.localPosition);
    float footprint = max(length(ddx(p)), length(ddy(p)));
    float large = starLayer(p, footprint, 5, float3(0.025, 0.04, 0.0));
    // Distort the finer layers with the broad flow to break up the noise grid.
    float3 flow = p.yzx + large * float3(0.067, -0.045, 0.032);
    float medium = starLayer(flow, footprint, 19, float3(-0.06, 0.0, 0.08));
    float3 grain = p + medium * float3(-0.014, 0.021, 0.012);
    float fine = starLayer(grain, footprint, 85, float3(0.09, -0.12, 0.03));
    float heat = saturate(0.49 + large * 0.82 + medium * 0.68 + fine * 0.42);

    // Limb darkening: looking obliquely through the surface shows cooler layers.
    float3 sphereNormal = normalize(input.worldPos - input.modelCenter);
    float facing = saturate(dot(sphereNormal, normalize(-input.worldPos)));
    float limb = 0.45 + 0.55 * sqrt(facing);
    float3 tint = pow(max(albedo, 0.0), 2.2);
    float3 hot = lerp(tint, float3(1,1,1), heat * heat * 0.34);
    float3 radiance = hot * (0.42 + 1.65 * heat) * limb * (1 + emission);
    return float4(pow(ACESFilmicToneMapping(radiance), 1.0 / 2.2), 1);
}
