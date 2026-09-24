#pragma once
#include <Game/Editor/UIPanel.h>
#include <DX3D/Game/Entity.h>
#include <DX3D/Game/ComponentStorage.h>
#include <DX3D/Game/CoreComponents.h>
#include <DX3D/Game/TransformSystem.h>
#include <DX3D/Game/VisibilitySystem.h>

namespace dx3d
{
    class HierarchyPanel : public UIPanel
    {
    public:
        HierarchyPanel(ComponentStorage<NameComponent>& names, TransformSystem& transforms, VisibilitySystem& visibility, Entity& selectedEntity);
        void init() override;
    protected:
        void updateContent() override;
    private:
        ComponentStorage<NameComponent>& m_names;
        TransformSystem& m_transforms;
        VisibilitySystem& m_visibility;
        Entity& m_selectedEntity;
        Entity m_lastSelectedEntity{ Entity::Null };
    };
}
