#pragma once
#include <DX3D/Graphics/Resources/Material.h>
#include <filesystem>
#include <string>
#include <vector>

namespace dx3d
{
    class MaterialLoader
    {
    public:
        static std::vector<Material> loadMTL(const std::filesystem::path& mtlPath);
    };
}
