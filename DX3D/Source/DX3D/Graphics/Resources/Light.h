#pragma once
#include <DirectXMath.h>
#include <optional>
#include <DX3D/Math/Vec3d.h>

namespace dx3d
{
    using namespace DirectX;

    enum class LightType : int
    {
        Directional = 0,
        Point = 1,
        Spot = 2,
        Star = 3
    };

    struct StarLightSettings
    {
        float intensity = 4.0f;
        float halfDistance = 4000.0f;
        static constexpr float maxHalfDistance = 1.0e15f;
    };

    struct StarLight
    {
        XMFLOAT3 cameraRelativePosition;
        XMFLOAT3 tint;
        StarLightSettings settings;
    };

    struct LightShadowData
    {
        int slice = -1;
        XMFLOAT4X4 view{};
        XMFLOAT4X4 proj{};
        XMFLOAT4X4 viewProj{}; // Only the combined matrix is transposed for HLSL.
    };

    struct Light
    {
        LightType type = LightType::Directional;

        Vec3d position = Vec3d(0.0, 0.0, 0.0);               // Point / Spot
        float range = 1000.0f;

        XMFLOAT3 direction = XMFLOAT3(0, -1, 0);             // Directional / Spot
        float spotAngle = XMConvertToRadians(45.0f);         // store radians

        XMFLOAT3 color = XMFLOAT3(1.0f, 1.0f, 1.0f);
        float intensity = 1.0f;

        std::optional<LightShadowData> shadow;
        bool fallbackOnly = false;
    };

    struct LightGPU
    {
        XMFLOAT4 posRange; // xyz pos,  w = range
        XMFLOAT4 dirSpot;  // xyz dir,  w = spotAngleRadians
        XMFLOAT4 colInt;   // rgb col,  w = intensity
        int type;
        int shadowMapIndex; // -1 if no shadow
        int _pad[2]; // 16-byte alignment
    };
}
