#pragma once
#include <string>
#include <memory>
#include <DirectXMath.h>

namespace dx3d
{
    class Texture2D;

    struct Material
    {
        std::string name;

        DirectX::XMFLOAT3 diffuseColor{ 1.0f, 1.0f, 1.0f };   // Albedo (Base Color)
        float             shininess = 0.0f;                  // Legacy

        DirectX::XMFLOAT3 ambientColor{ 0.0f, 0.0f, 0.0f };   // Legacy
        float             opacity = 1.0f;

        DirectX::XMFLOAT3 specularColor{ 0.0f, 0.0f, 0.0f };  // Legacy

        // --- NEW PBR PROPERTIES ---
        float              roughness = 0.5f;                // 0.0 (smooth) - 1.0 (rough)
        float              metallic = 0.0f;                 // 0.0 (dielectric) - 1.0 (metal)
        float              emission = 0.0f;
        bool               unlit = false;
        bool               star = false;
        bool               smoothSphere = false;
        float              atmosphere = 0.0f;
        float              atmosphereWidth = 0.045f; // Fraction of the projected radius.
        DirectX::XMFLOAT3  atmosphereColor{0.28f, 0.62f, 1.0f};
        float              glow = 0.65f;
        float              glowWidth = 0.8f; // In stellar radii beyond the limb.

        std::string diffuseTexturePath;
        std::shared_ptr<Texture2D> diffuseTexture;
        std::string roughnessTexturePath;
        std::shared_ptr<Texture2D> roughnessTexture;
    };
}
