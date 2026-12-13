#include <DX3D/Graphics/Importers/AssetManager.h>
#include <DX3D/Graphics/Importers/ModelImporter.h>
#include <DX3D/Graphics/Importers/MaterialLoader.h>
#include <DX3D/Core/Logger.h>
#include <mutex>
#include <system_error>
#include <fstream>
#include <json.hpp>
#include <cmath>
#include <Windows.h>

namespace dx3d
{
    AssetManager::AssetManager(const AssetManagerDesc& desc)
        : Base(desc.base)
        , m_device(desc.graphicsDevice)
        , m_assetsRoot(std::filesystem::weakly_canonical(std::filesystem::absolute(desc.assetsRoot.empty() ? "." : desc.assetsRoot)))
    {
        if (!m_device)
            DX3D_LOG_THROW_ERROR("AssetManager: GraphicsDevice is null.");

        DX3D_LOG_INFO("AssetManager initialized. Root='{}'", m_assetsRoot.string());
    }

    AssetManager::~AssetManager()
    {
        clearAll();
        DX3D_LOG_DEBUG("AssetManager destroyed.");
    }

    std::shared_ptr<Texture2D> AssetManager::getTexture(std::string_view texPath)
    {
        const std::string key = makeKey(texPath);
        {
            std::shared_lock lock(m_cacheMutex);
            if (auto it = m_textureCache.find(key); it != m_textureCache.end())
                if (auto texture = it->second.lock()) return texture;
        }

        auto texture = m_device->createTexture2D(key);
        std::unique_lock lock(m_cacheMutex);
        auto& entry = m_textureCache[key];
        if (auto existing = entry.lock()) return existing;
        entry = texture;
        return texture;
    }

    bool AssetManager::hasTexture(std::string_view texPath) const
    {
        const std::string key = makeKey(texPath);
        std::shared_lock rlock(m_cacheMutex);
        auto it = m_textureCache.find(key);
        return it != m_textureCache.end() && !it->second.expired();
    }

    std::vector<Material> AssetManager::materialDefinitions(const std::string& key)
    {
        {
            std::shared_lock lock(m_cacheMutex);
            if (auto it = m_materialFileCache.find(key); it != m_materialFileCache.end())
                return it->second;
        }

        auto definitions = MaterialLoader::loadMTL(key);
        if (definitions.empty()) return {};

        std::unique_lock lock(m_cacheMutex);
        return m_materialFileCache.try_emplace(key, std::move(definitions)).first->second;
    }

    namespace
    {
        Material readSurface(const std::filesystem::path& path)
        {
            std::ifstream file(path);
            const auto json = nlohmann::json::parse(file);
            const auto& color = json.at("albedo");
            if (!color.is_array() || color.size() != 3)
                throw std::runtime_error("Expected three albedo channels");

            auto unit = [](float v) {
                if (!(v >= 0 && v <= 1)) throw std::runtime_error("Expected a value in [0, 1]");
                return v;
            };
            Material result;
            result.name = path.filename().string();
            result.diffuseColor = { unit(color.at(0)), unit(color.at(1)), unit(color.at(2)) };
            result.roughness = unit(json.value("roughness", 0.5f));
            result.metallic = unit(json.value("metallic", 0.0f));
            result.unlit = json.value("unlit", false);
            result.smoothSphere = json.value("smoothSphere", false);
            result.atmosphere = unit(json.value("atmosphere", result.atmosphere));
            result.atmosphereWidth = json.value("atmosphereWidth", result.atmosphereWidth);
            if (!(result.atmosphereWidth >= 0.01f && result.atmosphereWidth <= 0.2f))
                throw std::runtime_error("Expected atmosphereWidth in [0.01, 0.2]");
            if (json.contains("atmosphereColor")) {
                const auto& tint = json.at("atmosphereColor");
                if (!tint.is_array() || tint.size() != 3)
                    throw std::runtime_error("Expected three atmosphere color channels");
                result.atmosphereColor = {unit(tint.at(0)), unit(tint.at(1)), unit(tint.at(2))};
            }
            const auto shader = json.value("shader", "Basic");
            if (shader != "Basic" && shader != "Star")
                throw std::runtime_error("Unknown material shader: " + shader);
            result.star = shader == "Star";
            result.glow = json.value("glow", 0.65f);
            result.glowWidth = json.value("glowWidth", 0.8f);
            if (!(result.glow >= 0 && result.glow <= 2 && result.glowWidth >= 0.1f && result.glowWidth <= 3))
                throw std::runtime_error("Expected glow in [0, 2] and glowWidth in [0.1, 3]");
            result.emission = json.value("emission", 0.0f);
            if (!(result.emission >= 0 && result.emission <= 16))
                throw std::runtime_error("Emission must be between 0 and 16");
            result.diffuseTexturePath = json.value("texture", "");
            result.roughnessTexturePath = json.value("roughnessMap", "");
            return result;
        }

        std::filesystem::path surfacePath(const std::filesystem::path& root, std::string_view filename)
        {
            if (!filename.ends_with(".mat.json") || std::filesystem::path(filename).filename() != filename ||
                filename.find_first_of("\\/:*?\"<>|") != std::string_view::npos)
                throw std::invalid_argument("Expected a material filename");
            return root.parent_path() / "Materials" / filename;
        }

        void writeSurface(const std::filesystem::path& path, const Material& material, bool replace)
        {
            // Keep fields not exposed in the Inspector when updating an existing asset.
            nlohmann::json data = nlohmann::json::object();
            if (replace) {
                std::ifstream file(path);
                data = nlohmann::json::parse(file);
            }
            const auto color = material.diffuseColor;
            data["albedo"] = {color.x, color.y, color.z};
            data["roughness"] = material.roughness;
            data["metallic"] = material.metallic;
            data["unlit"] = material.unlit;
            data["smoothSphere"] = material.smoothSphere;
            data["atmosphere"] = material.atmosphere;
            data["atmosphereWidth"] = material.atmosphereWidth;
            const auto tint = material.atmosphereColor;
            data["atmosphereColor"] = {tint.x, tint.y, tint.z};
            data["shader"] = material.star ? "Star" : "Basic";
            data["glow"] = material.glow;
            data["glowWidth"] = material.glowWidth;
            data["emission"] = material.emission;
            auto setTexture = [&](const char* key, const std::string& filename) {
                if (filename.empty()) data.erase(key);
                else data[key] = filename;
            };
            setTexture("texture", material.diffuseTexturePath);
            setTexture("roughnessMap", material.roughnessTexturePath);

            // Publish only a complete, readable file. Never truncate an existing asset.
            std::filesystem::create_directories(path.parent_path());
            wchar_t temp[MAX_PATH]{};
            if (!GetTempFileNameW(path.parent_path().c_str(), L"mat", 0, temp))
                throw std::runtime_error("Cannot create a temporary material file.");
            try {
                std::ofstream file{std::filesystem::path(temp)};
                file.exceptions(std::ios::badbit | std::ios::failbit);
                file << data.dump(4) << '\n';
                file.close();
                readSurface(temp);
                if (!MoveFileExW(temp, path.c_str(), replace ? MOVEFILE_REPLACE_EXISTING : 0))
                    throw std::runtime_error("Cannot save material. Check the name and write permissions.");
            } catch (...) {
                DeleteFileW(temp);
                throw;
            }
        }
    }

    std::shared_ptr<Material> AssetManager::getSurface(std::string_view filename)
    {
        return getMaterial(surfacePath(m_assetsRoot, filename).string());
    }

    void AssetManager::saveSurface(const Material& material)
    {
        writeSurface(surfacePath(m_assetsRoot, material.name), material, true);
    }

    std::shared_ptr<Material> AssetManager::createSurface(std::string_view name, const Material& source)
    {
        if (name.empty() || name.size() > 64 || name.find_first_not_of(" .") == std::string_view::npos ||
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-") != std::string_view::npos)
            throw std::invalid_argument("Use letters A-Z, digits, spaces, - or _.");
        const auto filename = std::string(name) + ".mat.json";
        const auto path = surfacePath(m_assetsRoot, filename);
        if (std::filesystem::exists(path) || hasMaterial(path.string()))
            throw std::runtime_error("That material already exists.");
        writeSurface(path, source, false);
        return getSurface(filename);
    }

    std::shared_ptr<Material> AssetManager::getMaterial(std::string_view mtlPath)
    {
        const auto key = makeKey(mtlPath);
        {
            std::shared_lock lock(m_cacheMutex);
            if (auto it = m_materialCache.find(key); it != m_materialCache.end())
                if (auto material = it->second.lock()) return material;
        }

        std::shared_ptr<Material> material;
        if (key.ends_with(".mat.json"))
            material = std::make_shared<Material>(readSurface(key));
        else
        {
            auto definitions = materialDefinitions(key);
            if (definitions.empty()) return nullptr;
            material = std::make_shared<Material>(std::move(definitions.front()));
        }
        if (!material->diffuseTexturePath.empty())
        {
            const auto path = std::filesystem::path(key).parent_path() / material->diffuseTexturePath;
            material->diffuseTexture = getTexture(path.string());
        }
        if (!material->roughnessTexturePath.empty())
        {
            const auto path = std::filesystem::path(key).parent_path() / material->roughnessTexturePath;
            material->roughnessTexture = getTexture(path.string());
        }

        std::unique_lock lock(m_cacheMutex);
        auto& entry = m_materialCache[key];
        if (auto existing = entry.lock()) return existing;
        entry = material;
        return material;
    }

    std::vector<Material> AssetManager::getMaterialsFromFile(const std::string& fullPath, const std::string& mtlFile)
    {
        const auto folder = std::filesystem::path(fullPath).parent_path();
        const auto library = (folder / mtlFile).lexically_normal();
        auto materials = materialDefinitions(makeKey(library.string()));
        for (auto& material : materials)
        {
            if (material.diffuseTexturePath.empty()) continue;
            const auto texture = (library.parent_path() / material.diffuseTexturePath).lexically_normal();
            material.diffuseTexture = getTexture(texture.string());
            // Binary caches live beside the OBJ, not necessarily beside the MTL.
            material.diffuseTexturePath = texture.lexically_proximate(folder).generic_string();
        }
        return materials;
    }

    bool AssetManager::hasMaterial(std::string_view mtlPath) const
    {
        const std::string key = makeKey(mtlPath);
        std::shared_lock rlock(m_cacheMutex);
        auto it = m_materialCache.find(key);
        return it != m_materialCache.end() && !it->second.expired();
    }

    std::shared_ptr<ModelGPU> AssetManager::getModel(std::string_view relativePath)
    {
        const std::string key = makeKey(relativePath);

        {
            std::shared_lock rlock(m_cacheMutex);
            if (auto it = m_modelCache.find(key); it != m_modelCache.end())
                if (auto sp = it->second.lock())
                    return sp;
        }

        auto data = loadModelData(key);
        if (data.vertices.empty() || data.indices.empty())
            DX3D_LOG_THROW_ERROR("Model has no drawable geometry: {}", key);

        auto model = std::make_shared<ModelGPU>(m_device->createModelGPU(data));
        std::unique_lock lock(m_cacheMutex);
        auto& entry = m_modelCache[key];
        if (auto existing = entry.lock()) return existing;
        entry = model;
        return model;
    }

    ModelData AssetManager::loadModelData(const std::string& key)
    {
        ModelImporter importer(m_device, this);
        const auto cache = key + ".bin";
        if (std::filesystem::exists(cache) && std::filesystem::exists(key) &&
            std::filesystem::last_write_time(cache) > std::filesystem::last_write_time(key))
        {
            auto data = importer.loadBinary(cache);
            if (!data.vertices.empty() && !data.indices.empty()) return data;
        }

        auto data = importer.loadOBJ(key);
        if (!data.vertices.empty() && !data.indices.empty())
            importer.saveBinary(cache, data);
        return data;
    }

    bool AssetManager::hasModel(std::string_view relativePath) const
    {
        const std::string key = makeKey(relativePath);
        std::shared_lock rlock(m_cacheMutex);
        auto it = m_modelCache.find(key);
        return it != m_modelCache.end() && !it->second.expired();
    }

    void AssetManager::clearGPU()
    {
        std::unique_lock wlock(m_cacheMutex);
        m_modelCache.clear();
        DX3D_LOG_INFO("AssetManager: Cleared model cache");
    }

    void AssetManager::clearAll()
    {
        std::unique_lock wlock(m_cacheMutex);
        m_modelCache.clear();
        m_materialCache.clear();
        m_textureCache.clear();
        m_materialFileCache.clear();
        DX3D_LOG_INFO("AssetManager: Cleared all caches");
    }

    std::string AssetManager::makeKey(std::string_view relativePath) const
    {
        const auto p = m_assetsRoot / relativePath;
        std::error_code ec;
        std::filesystem::path canon = std::filesystem::weakly_canonical(p, ec);
        if (ec) canon = p.lexically_normal();
        return canon.generic_string();
    }

    void AssetManager::evictModel(std::string_view relativePath)
    {
        const std::string key = makeKey(relativePath);
        std::unique_lock wlock(m_cacheMutex);
        m_modelCache.erase(key);
        DX3D_LOG_DEBUG("AssetManager: evicted GPU entry '{}'", key);
    }
}
