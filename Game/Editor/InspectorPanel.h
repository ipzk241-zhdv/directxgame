#pragma once
#include <Game/Editor/UIPanel.h>
#include <DX3D/Game/Entity.h>
#include <DX3D/Game/ComponentStorage.h>
#include <DX3D/Game/CoreComponents.h>
#include <DX3D/Game/TransformSystem.h>
#include <DX3D/Game/RenderComponentSystem.h>
#include <Game/Kepler/OrbitSystem.h>
#include <Game/Editor/MaterialEdits.h>

namespace dx3d
{
    class AssetManager;
    class AssetBrowserPanel;
    class InspectorPanel : public UIPanel
    {
    public:
        InspectorPanel(
            Entity& selectedEntity,
            ComponentStorage<NameComponent>& names,
            ComponentStorage<TagComponent>& tags,
            ComponentStorage<CelestialBodyComponent>& celestialBodies,
            TransformSystem& transforms,
            RenderComponentSystem& renderables,
            AssetManager& assets,
            std::shared_ptr<AssetBrowserPanel> browser,
            OrbitSystem* orbitSystem
        );
        void init() override;
    protected:
        void updateContent() override;
    private:
        Entity& m_selectedEntity;
        ComponentStorage<NameComponent>& m_names;
        ComponentStorage<TagComponent>& m_tags;
        ComponentStorage<CelestialBodyComponent>& m_celestialBodies;
        TransformSystem& m_transforms;
        RenderComponentSystem& m_renderables;
        AssetManager& m_assets;
        std::shared_ptr<AssetBrowserPanel> m_browser;
        MaterialEdits m_edits;
        char m_newMaterialName[65]{};
        bool m_switchOnCopy = false;
        Entity m_materialSelection{};
        void drawSurfaceControls(const std::shared_ptr<Material>& material);
        void drawMapPicker(const std::shared_ptr<Material>& material, MaterialEdits::Map slot);
        void drawMaterialCopy(RenderComponent& render);
        std::string m_materialError;
        void drawMaterial(RenderComponent& render);
        OrbitSystem* m_orbitSystem = nullptr;
    };
}
