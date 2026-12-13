#pragma once
#include <DX3D/Math/Vec3d.h>

namespace dx3d {
    // One frame's camera-relative coordinates. World values remain doubles;
    // only the final, smaller GPU coordinates are rounded to float.
    struct RenderSpace {
        Vec3d origin{};
        double worldUnitsPerUnit = 1.0;

        float length(double worldLength) const {
            return static_cast<float>(worldLength / worldUnitsPerUnit);
        }

        double worldLength(double renderLength) const {
            return renderLength * worldUnitsPerUnit;
        }

        DirectX::XMFLOAT3 position(const Vec3d& world) const {
            return ((world - origin) / worldUnitsPerUnit).toFloat3();
        }

        Vec3d worldPosition(const Vec3d& local) const {
            return origin + local * worldUnitsPerUnit;
        }

        DirectX::XMFLOAT4X4 modelMatrix(const Vec3d& center, const DirectX::XMFLOAT4& rotation,
                                       const DirectX::XMFLOAT3& scale) const {
            using namespace DirectX;
            const auto p = position(center);
            const auto matrix = XMMatrixScaling(length(scale.x), length(scale.y), length(scale.z))
                * XMMatrixRotationQuaternion(XMLoadFloat4(&rotation))
                * XMMatrixTranslation(p.x, p.y, p.z);
            XMFLOAT4X4 result;
            XMStoreFloat4x4(&result, matrix);
            return result;
        }
    };
}
