#pragma once
#include <Game/Editor/UIPanel.h>
#include <vector>
#include <functional>
#include <filesystem>
#include <string>

namespace dx3d {

    class AssetBrowserPanel : public UIPanel
    {
    public:
        using SavePrefab = std::function<void(const std::string&)>;
        AssetBrowserPanel(std::filesystem::path root, SavePrefab save);
        static constexpr auto Model = "DND_ASSET_MODEL";
        static constexpr auto MaterialFile = "DND_ASSET_MATERIAL";
        static constexpr auto Prefab = "DND_ASSET_PREFAB";
        ~AssetBrowserPanel() override = default;

        void init() override;
        void updateContent() override;
        void refreshAssets();
        const std::vector<std::string>& textures() const noexcept { return m_textures; }

    private:
        std::filesystem::path m_root;
        SavePrefab m_save;
        std::vector<std::string> m_models, m_materials, m_prefabs, m_textures;
        char m_name[81]{};
        std::string m_error;
        void drawSavePopup();
        void drawAssets(const std::vector<std::string>& assets, const char* type);

    };

}
