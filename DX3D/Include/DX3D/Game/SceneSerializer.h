#pragma once
#include "json.hpp"
#include <DX3D/Game/Registry.h>
#include <DX3D/Game/TransformSystem.h>
#include <Game/Kepler/OrbitSystem.h>
#include <DX3D/Game/RenderComponentSystem.h>
#include <DX3D/Game/ComponentStorage.h>
#include <DX3D/Game/CoreComponents.h>
#include <DX3D/Graphics/Importers/AssetManager.h>
#include <unordered_map>
#include <Game/Kepler/ManeuverPlan.h>

namespace Simulator {
    class TimeController;
}

namespace dx3d {

    class SceneSerializer {
    public:
        SceneSerializer(Registry& registry, TransformSystem& tSys, RenderComponentSystem& rSys, ComponentStorage<NameComponent>& nSys, ComponentStorage<TagComponent>& tagSys, ComponentStorage<ModelComponent>& mSys, ComponentStorage<CelestialBodyComponent>& bodySys, OrbitSystem& oSys, Simulator::TimeController& timeController, AssetManager& aMan);

        bool Serialize(const std::string& filepath);
        bool Deserialize(const std::string& filepath);
        void setManeuverPlan(Simulator::ManeuverPlan& plan) { m_plan=&plan; }

    private:
        int CalculateSimDepth(Entity entity) const;
        uint32_t GetEntityIdFromOrbitEntity(Entity entity) const;

        Registry& m_registry;
        OrbitSystem& m_orbitSystem;
        TransformSystem& m_transformSystem;
        RenderComponentSystem& m_renderSystem;
        ComponentStorage<NameComponent>& m_nameSystem;
        ComponentStorage<TagComponent>& m_tagSystem;
        ComponentStorage<ModelComponent>& m_modelSystem;
        ComponentStorage<CelestialBodyComponent>& m_celestialBodySystem;
        Simulator::TimeController& m_timeController;
        AssetManager& m_assetManager;
        Simulator::ManeuverPlan* m_plan=nullptr;
    };

}
