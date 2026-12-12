#include <DX3D/Graphics/Importers/MaterialLoader.h>
#include <DX3D/Core/Logger.h>
#include <fstream>
#include <sstream>
#include <filesystem>

namespace dx3d
{
    std::vector<Material> MaterialLoader::loadMTL(const std::filesystem::path& mtlPath)
    {
        std::vector<Material> materials;
        std::ifstream file(mtlPath);
        if (!file.is_open())
        {
            DX3D_LOG_WARNING("Material file not found: {}", mtlPath.string());
            return materials;
        }

        Material currentMat;
        std::string line;

        while (std::getline(file, line))
        {
            if (line.empty() || line[0] == '#')
                continue;

            std::istringstream iss(line);
            std::string prefix;
            iss >> prefix;

            if (prefix == "newmtl")
            {
                if (!currentMat.name.empty())
                    materials.push_back(currentMat);

                std::string name;
                iss >> name;

                currentMat = Material();
                currentMat.name = name;
            }
            else if (prefix == "Kd")
            {
                iss >> currentMat.diffuseColor.x >> currentMat.diffuseColor.y >> currentMat.diffuseColor.z;
            }
            else if (prefix == "Ka")
            {
                iss >> currentMat.ambientColor.x >> currentMat.ambientColor.y >> currentMat.ambientColor.z;
            }
            else if (prefix == "Ks")
            {
                iss >> currentMat.specularColor.x >> currentMat.specularColor.y >> currentMat.specularColor.z;
            }
            else if (prefix == "Ns")
            {
                iss >> currentMat.shininess;
            }
            else if (prefix == "d")
            {
                iss >> currentMat.opacity;
            }
            else if (prefix == "map_Kd")
            {
                iss >> currentMat.diffuseTexturePath;
            }
        }

        if (!currentMat.name.empty())
            materials.push_back(currentMat);

        DX3D_LOG_INFO("Loaded {} materials from {}", materials.size(), mtlPath.string());
        return materials;
    }
}
