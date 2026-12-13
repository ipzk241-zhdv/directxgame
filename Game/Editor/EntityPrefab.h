#pragma once
#include <DX3D/Game/CoreComponents.h>
#include <DX3D/Graphics/Resources/Light.h>
#include <DX3D/Math/Transform.h>
#include <filesystem>
#include <optional>

namespace dx3d
{
    // Portable local properties only. Position and relationships belong to the scene.
    struct EntityPrefab
    {
        std::string name, model, material, tag;
        Transform transform;
        bool visible = true;
        bool castsShadow = true;
        StarLightSettings starLight;
        std::optional<CelestialBodyComponent> body;

        static EntityPrefab load(const std::filesystem::path& directory, const std::string& file);
        void save(const std::filesystem::path& directory) const;
    };
}
