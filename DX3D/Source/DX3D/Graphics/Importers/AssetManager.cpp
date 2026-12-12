#include <DX3D/Graphics/Importers/AssetManager.h>
#include <DX3D/Graphics/Importers/ModelImporter.h>
#include <DX3D/Graphics/Importers/MaterialLoader.h>
#include <DX3D/Core/Logger.h>
#include <mutex>
#include <system_error>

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

    std::shared_ptr<Material> AssetManager::getMaterial(std::string_view mtlPath)
    {
        const auto key = makeKey(mtlPath);
        {
            std::shared_lock lock(m_cacheMutex);
            if (auto it = m_materialCache.find(key); it != m_materialCache.end())
                if (auto material = it->second.lock()) return material;
        }

        auto definitions = materialDefinitions(key);
        if (definitions.empty()) return nullptr;
        auto material = std::make_shared<Material>(std::move(definitions.front()));
        if (!material->diffuseTexturePath.empty())
        {
            const auto path = std::filesystem::path(key).parent_path() / material->diffuseTexturePath;
            material->diffuseTexture = getTexture(path.string());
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
