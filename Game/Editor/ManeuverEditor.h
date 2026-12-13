#pragma once
#include <Game/Editor/ManeuverDraft.h>
#include <Game/Editor/TrajectoryViewport.h>
#include <Game/Kepler/PredictionSession.h>
#include <Game/Kepler/TimeController.h>

namespace dx3d {
    // Owns the paused editing session. The live plan and single-burn schedule
    // belong to the sandbox and survive clearing a prediction or changing selection.
    class ManeuverEditor {
    public:
        ManeuverEditor(RuntimeWorld& world, Camera& camera, GraphicsEngine& graphics,
            Simulator::TimeController& time, Simulator::ManeuverPlan& plan, Simulator::ManeuverExecution& execution);

        void onGUI(Entity selected, Simulator::PatchedConicsPhysicsModel& physics, const Simulator::PhysicsStepResult& step);
        void drawViewport(Entity selected, DeviceContext& ctx,
            const DirectX::XMFLOAT4X4& view, const DirectX::XMFLOAT4X4& projection);
        bool capturesMouse() const;
        void cancelViewportInteraction() { m_viewport.cancelInteraction(); }
        bool showSoi() const { return m_showSoi; }

        void resetScene();
        void onPlanPruned();

    private:
        bool locked() const;
        void invalidateIfChanged(Entity selected);
        void clearPrediction();
        void updatePrediction(bool force);
        bool zoomRefreshDue();
        void startPrediction(bool force);
        Simulator::PredictionRequest makeRequest(const Simulator::PatchedConicsSimulation& snapshot) const;

        void drawSettings();
        void drawStoredPlan();
        void drawDraftControls();
        void drawForecast();
        void drawPostBurn();
        const char* armBlockReason() const;
        void drawExecution();
        void drawTransitionHistory(Simulator::PatchedConicsPhysicsModel& physics, const Simulator::PhysicsStepResult& step);
        const char* nameOf(Entity entity, const char* fallback = "None") const;

        RuntimeWorld& m_world;
        Camera& m_camera;
        Simulator::TimeController& m_time;
        Simulator::ManeuverPlan& m_plan;
        Simulator::ManeuverExecution& m_execution;

        ManeuverDraft m_draft;
        Simulator::PredictionSession m_session;
        TrajectoryViewport m_viewport;
        std::vector<double> m_inputs, m_inputScratch;

        bool m_showSoi = true;
        bool m_autoHorizon = true;
        double m_horizon = 2.0;
        double m_tolerance = 0.01;
        bool m_zoomAware = true;
        double m_lastPixelSize = 0;
        double m_zoomChangedAt = 0;
        float m_workBudgetMs = 0.5f;
    };
}
