#pragma once
#include <Game/Kepler/OrbitVisualizer.h>
#include <Game/Kepler/TrajectoryGeometry.h>
#include <optional>

namespace Simulator
{
    class ManeuverPlan;
    struct ManeuverPreview;
    class PredictionJob;
    class PredictionSession;
}

namespace dx3d
{
    class Camera;
    class GraphicsEngine;
    struct ManeuverDraft;
    struct RuntimeWorld;

    // Owns display geometry and pointer interaction, not the simulation or plan.
    // Picking always uses the exact edges most recently uploaded to the GPU.
    class TrajectoryViewport
    {
    public:
        TrajectoryViewport(RuntimeWorld& world, Camera& camera, GraphicsEngine& graphics);

        void invalidate(bool baselineChanged);
        void publish(const Simulator::PredictionSession& session);
        void draw(DeviceContext& ctx, const DirectX::XMFLOAT4X4& view, const DirectX::XMFLOAT4X4& proj,
            const Simulator::PredictionSession& session, const Simulator::ManeuverPlan& plan,
            ManeuverDraft& draft, bool locked);

        void cancelInteraction();
        bool dragging() const { return m_drag.has_value(); }
        bool capturesMouse() const { return editEnabled && (dragging() || m_hovered); }

        bool editEnabled = false;
        bool showLabels = true;
        float markerScale = 2.0f;
        double handleSensitivity = 0.05;

    private:
        struct Frame;
        struct Curve {
            Simulator::TrajectoryGeometry geometry;
            Simulator::OrbitVisualizer line;
            std::optional<size_t> uploadedSamples;
        };
        struct Drag {
            int handle;
            double initialValue;
            Vec3d startMouse;
            Vec3d direction;
        };

        Vec3d anchor(Entity body) const;
        Vec3d nodePosition(const Simulator::ManeuverPreview& preview) const;
        void uploadCurve(Curve& curve, const Simulator::PredictionJob& job, Entity target, bool segmentColors);
        void uploadOutline(const Simulator::ManeuverPreview& preview);
        void drawEncounters(const Frame& frame, double epoch);
        void drawPostBurn(const Frame& frame, const Vec3d& node);

        void updateDrag(const Vec3d& mouse, ManeuverDraft& draft);
        void drawHandles(const Frame& frame, const Simulator::ManeuverPreview& preview, ManeuverDraft& draft, bool clickable);
        void drawStoredNodes(const Frame& frame, const Simulator::PredictionSession& session,
            const Simulator::ManeuverPlan& plan, ManeuverDraft& draft, bool clickable);
        void pickArc(const Frame& frame, double epoch, bool includePostBurn, ManeuverDraft& draft);

        const RuntimeWorld& m_world;
        const Camera& m_camera;
        GraphicsEngine& m_graphics;
        Simulator::OrbitData m_origin;
        Curve m_baseline;
        Curve m_postBurn;
        Simulator::OrbitVisualizer m_outline, m_nodeMarker, m_encounterMarkers;
        double m_lastUpload = -1;
        std::optional<Drag> m_drag;
        bool m_hovered = false;
    };
}
