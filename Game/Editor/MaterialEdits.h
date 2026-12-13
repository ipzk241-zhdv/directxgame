#pragma once
#include <DX3D/Graphics/Importers/AssetManager.h>
#include <map>

namespace dx3d
{
    // The original texture handles stay alive while previewing replacements.
    struct SurfaceControls
    {
        DirectX::XMFLOAT3 color;
        float roughness, metallic, emission;
        bool unlit;
        bool star;
        bool smoothSphere;
        float glow, glowWidth;
        float atmosphere, atmosphereWidth;
        DirectX::XMFLOAT3 atmosphereColor;

        explicit SurfaceControls(const Material& m)
            : color(m.diffuseColor), roughness(m.roughness), metallic(m.metallic),
              emission(m.emission), unlit(m.unlit), star(m.star),
              smoothSphere(m.smoothSphere), glow(m.glow), glowWidth(m.glowWidth),
              atmosphere(m.atmosphere), atmosphereWidth(m.atmosphereWidth),
              atmosphereColor(m.atmosphereColor) {}

        void apply(Material& m) const
        {
            m.diffuseColor = color;
            m.roughness = roughness;
            m.metallic = metallic;
            m.emission = emission;
            m.unlit = unlit;
            m.star = star;
            m.smoothSphere = smoothSphere;
            m.glow = glow;
            m.glowWidth = glowWidth;
            m.atmosphere = atmosphere;
            m.atmosphereWidth = atmosphereWidth;
            m.atmosphereColor = atmosphereColor;
        }
    };

    class MaterialEdits
    {
    public:
        bool dirty(const Material& material) const { return m_originals.contains(&material); }

        void preview(const std::shared_ptr<Material>& material, const SurfaceControls& draft)
        {
            snapshot(material);
            draft.apply(*material);
        }

        enum class Map { Color, Roughness };

        void setMap(AssetManager& assets, const std::shared_ptr<Material>& material,
                    Map slot, const std::string& filename)
        {
            std::string path;
            std::shared_ptr<Texture2D> texture;
            if (!filename.empty()) {
                if (std::filesystem::path(filename).filename() != filename)
                    throw std::invalid_argument("Expected a texture filename.");
                path = "../Textures/" + filename;
                texture = assets.getTexture(path);
            }
            snapshot(material);
            if (slot == Map::Color) {
                material->diffuseTexturePath = std::move(path);
                material->diffuseTexture = std::move(texture);
            } else {
                material->roughnessTexturePath = std::move(path);
                material->roughnessTexture = std::move(texture);
            }
        }

        void save(AssetManager& assets, Material& material)
        {
            assets.saveSurface(material);
            m_originals.erase(&material);
        }

        void revert(Material& material)
        {
            if (auto it = m_originals.find(&material); it != m_originals.end()) {
                material = std::move(it->second.saved);
                m_originals.erase(it);
            }
        }

        // Switching a shared shader locally must never preview the change on the original.
        void switchOnCopy(AssetManager& assets, std::shared_ptr<Material>& selected,
                          std::string_view name, bool star)
        {
            Material copy = *selected;
            copy.star = star;
            selected = assets.createSurface(name, copy);
        }

        void saveCopy(AssetManager& assets, std::shared_ptr<Material>& selected, std::string_view name)
        {
            auto copy = selected ? assets.createSurface(name, *selected) : assets.createSurface(name, Material{});
            if (selected) revert(*selected);
            selected = std::move(copy);
        }

    private:
        // Keep dirty assets alive across selection changes, even if temporarily unassigned.
        struct Original
        {
            std::shared_ptr<Material> asset;
            Material saved;
        };
        void snapshot(const std::shared_ptr<Material>& material)
        {
            m_originals.try_emplace(material.get(), material, *material);
        }
        std::map<const Material*, Original> m_originals;
    };
}
