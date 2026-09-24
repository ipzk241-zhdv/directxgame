#pragma once
#include <Game/Editor/UIPanel.h>
#include <DX3D/Game/Entity.h>
#include <DX3D/Game/ComponentStorage.h>
#include <DX3D/Game/CoreComponents.h>
#include <DX3D/Game/TransformSystem.h>
#include <DX3D/Game/RenderComponentSystem.h>
#include <Game/Kepler/OrbitSystem.h>

namespace dx3d
{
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
        OrbitSystem* m_orbitSystem = nullptr;
    };
}
