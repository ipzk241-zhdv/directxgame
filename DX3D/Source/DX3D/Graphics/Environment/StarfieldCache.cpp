#include <DX3D/Graphics/Environment/Starfield.h>
#include <DX3D/Core/Logger.h>
#include <fstream>

namespace dx3d::Starfield
{
    namespace
    {
        // Bump the version when changing the palette, distribution or filtering.
        constexpr uint32_t version = 1;
        constexpr std::array<uint32_t, 5> header{ 0x594B5344, version, FaceSize, Seed, StarCount };
        static_assert(sizeof(Pixel) == 4);
        constexpr size_t pixelsPerFace = FaceSize * FaceSize;
        constexpr size_t faceBytes = pixelsPerFace * sizeof(Pixel);

        bool load(const std::filesystem::path& path, Faces& faces)
        {
            std::ifstream file(path, std::ios::binary | std::ios::ate);
            if (!file || file.tellg() != std::streamoff(sizeof(header) + FaceCount * faceBytes))
                return false;

            file.seekg(0);
            auto stored = decltype(header){};
            if (!file.read(reinterpret_cast<char*>(stored.data()), sizeof(stored)) || stored != header)
                return false;

            for (auto& pixels : faces)
            {
                pixels.resize(pixelsPerFace);
                if (!file.read(reinterpret_cast<char*>(pixels.data()), faceBytes)) return false;
            }
            return true;
        }

        bool save(const std::filesystem::path& path, const Faces& faces)
        {
            std::error_code error;
            if (!path.parent_path().empty())
                std::filesystem::create_directories(path.parent_path(), error);
            if (error) return false;

            std::ofstream file(path, std::ios::binary);
            if (!file.write(reinterpret_cast<const char*>(header.data()), sizeof(header))) return false;
            for (const auto& pixels : faces)
                if (!file.write(reinterpret_cast<const char*>(pixels.data()), faceBytes)) return false;

            file.close();
            return !file.fail();
        }
    }

    Faces loadOrBake(const std::filesystem::path& cache)
    {
        Faces faces;
        if (load(cache, faces))
        {
            DX3D_LOG_INFO("Starfield: loaded {}px cubemap from {}", FaceSize, cache.string());
            return faces;
        }

        DX3D_LOG_INFO("Starfield: baking {} stars across {} faces", StarCount, FaceCount);
        faces = bake();
        if (!save(cache, faces))
            DX3D_LOG_WARNING("Cannot save sky cache '{}'; using in-memory sky", cache.string());
        return faces;
    }
}
