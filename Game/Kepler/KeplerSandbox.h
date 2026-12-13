#pragma once
#include <DX3D/Game/Game.h>
#include <Game/Kepler/ManeuverPlan.h>
#include <Game/Kepler/OrbitVisualizer.h>
#include <Game/Kepler/SphereOfInfluenceVisualizer.h>
#include <Game/Kepler/TimeController.h>
#include <memory>
#include <unordered_map>

#include <Game/Editor/FramePacingPanel.h>
#include <Game/Editor/SolarMap.h>
namespace dx3d
{
    class CelestialBodyFactory;
    class KeplerEditor;
    class ManeuverEditor;
    class SceneEntityFactory;
    class SceneSerializer;

    class KeplerSandbox : public Game
    {
    public:
        explicit KeplerSandbox(const GameDesc& desc);
        ~KeplerSandbox() override;

        void onMouseDown(int button) override;
        void onKeyDown(int key) override;
    protected:
        void onUpdate(double dt, double fdt) override;
        void onGUI() override;
        void onWindowResized(int width, int height) override;
        void onDrawDebug(DeviceContext& ctx, const DirectX::XMFLOAT4X4& view, const DirectX::XMFLOAT4X4& proj) override;

    private:
        void pruneInvalidManeuvers();
        void advanceSimulation(double dt);
        void syncOrbitTransforms();
        void syncCameraOrbitTarget();
        void drawProfiler();
        void drawSimulationMetrics();
        Simulator::OrbitVisualizer& visualizerFor(Entity entity);

        void deleteSelection();
        void toggleOrbitCamera();
        SceneSerializer sceneSerializer();
        void loadScene(const char* path);

        Simulator::TimeController m_timeController;
        Simulator::PatchedConicsPhysicsModel m_physicsModel;
        Simulator::PhysicsStepResult m_lastPhysicsStep;
        Simulator::ManeuverExecution m_maneuverExecution;
        Simulator::ManeuverPlan m_maneuverPlan;

        std::unordered_map<uint32_t, Simulator::OrbitVisualizer> m_orbitVisualizers;
        Simulator::SphereOfInfluenceVisualizer m_sphereOfInfluenceVisualizer;
        std::unique_ptr<SceneEntityFactory> m_entityFactory;
        std::unique_ptr<CelestialBodyFactory> m_celestialBodyFactory;
        std::unique_ptr<KeplerEditor> m_editor;
        std::unique_ptr<ManeuverEditor> m_maneuverEditor;

        struct FrameMetrics {
            double simulationTimeMs = 0.0;
            double transformTimeMs = 0.0;
            double renderBuildTimeMs = 0.0;
            size_t activeEntities = 0;
            size_t orbitCount = 0;
            size_t drawCalls = 0;
        };

        SolarMap m_solarMap;
        bool m_showProfiler = false;
        FramePacingPanel m_framePacingPanel;
        FrameMetrics m_metrics;
        void stressTest();
    };
}
