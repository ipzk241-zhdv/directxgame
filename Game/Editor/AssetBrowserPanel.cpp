#include <Game/Editor/AssetBrowserPanel.h>
#include <ThirdParty/ImGui/imgui.h>
#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <DX3D/Core/Logger.h>

namespace fs = std::filesystem;

namespace dx3d {
    AssetBrowserPanel::AssetBrowserPanel(fs::path root, SavePrefab save)
        : UIPanel("Asset Browser"), m_root(std::move(root)), m_save(std::move(save))
    {
        this->alignment = PanelAlignment::Bottom;
        this->height = 200.f;
        this->marginLeft = 250.f;
        this->marginRight = 300.f;
    }

    void AssetBrowserPanel::init()
    {
        refreshAssets();
    }

    void AssetBrowserPanel::refreshAssets()
    {
        auto scan = [&](const char* folder, std::initializer_list<const char*> suffixes,
                        auto& files, bool ignoreCase = false) {
            files.clear();
            const auto path = m_root / folder;
            if (!fs::exists(path)) return;
            for (const auto& entry : fs::directory_iterator(path)) {
                const auto bytes = entry.path().filename().u8string();
                const std::string filename(bytes.begin(), bytes.end());
                auto lower = filename;
                if (ignoreCase)
                    std::transform(lower.begin(), lower.end(), lower.begin(),
                        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (entry.is_regular_file() && std::any_of(suffixes.begin(), suffixes.end(),
                    [&](const char* suffix) { return lower.ends_with(suffix); }))
                    files.push_back(filename);
            }
            std::sort(files.begin(), files.end());
        };
        try {
            scan("Models", {".obj"}, m_models);
            scan("Materials", {".mat.json"}, m_materials);
            scan("Prefabs", {".prefab.json"}, m_prefabs);
            scan("Textures", {".png", ".jpg", ".jpeg"}, m_textures, true);
        } catch (const fs::filesystem_error& e) {
            DX3D_LOG_ERROR("Filesystem error scanning assets: {}", e.what());
        }
    }

    void AssetBrowserPanel::drawSavePopup()
    {
        if (ImGui::Button("Save selected as prefab")) {
            m_error.clear();
            m_name[0] = 0;
            ImGui::OpenPopup("New prefab");
        }
        if (!ImGui::BeginPopupModal("New prefab", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::InputText("Name", m_name, sizeof(m_name));
        ImGui::TextDisabled("One entity only. No orbit, parent, children or system root.");
        if (ImGui::Button("Save")) {
            try {
                m_save(m_name);
                refreshAssets();
                ImGui::CloseCurrentPopup();
            } catch (const std::exception& e) {
                m_error = e.what();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        if (!m_error.empty()) ImGui::TextWrapped("%s", m_error.c_str());
        ImGui::EndPopup();
    }

    void AssetBrowserPanel::updateContent()
    {
        if (ImGui::Button("Refresh")) refreshAssets();
        ImGui::SameLine();
        drawSavePopup();
        if (ImGui::BeginTabBar("Assets")) {
            drawAssets(m_models, Model);
            drawAssets(m_materials, MaterialFile);
            drawAssets(m_prefabs, Prefab);
            ImGui::EndTabBar();
        }
    }

    void AssetBrowserPanel::drawAssets(const std::vector<std::string>& assets, const char* type)
    {
        const bool material = type == MaterialFile;
        const bool prefab = type == Prefab;
        if (!ImGui::BeginTabItem(material ? "Materials" : prefab ? "Prefabs" : "Models")) return;
        if (assets.empty()) ImGui::TextDisabled("No assets yet.");
        const auto edge = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        for (const auto& file : assets) {
            const auto label = file.substr(0, file.rfind(material ? ".mat.json" : prefab ? ".prefab.json" : ".obj"));
            ImGui::PushID(file.c_str());
            ImGui::Button(label.c_str(), ImVec2(110, 54));
            if (ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload(type, file.c_str(), file.size() + 1);
                ImGui::Text("%s: %s", material ? "Apply" : "Spawn", file.c_str());
                ImGui::EndDragDropSource();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", file.c_str());
            ImGui::PopID();
            if (&file != &assets.back() && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + 110 < edge)
                ImGui::SameLine();
        }
        ImGui::EndTabItem();
    }
}
