#pragma once
#include <Game/Kepler/PatchedConicsSimulation.h>
#include <Game/Kepler/TrajectoryPredictor.h>

namespace Simulator {
    struct ManeuverPreview {
        TrajectoryPrediction trajectory;
        PhysicsBodyState before, after;
        dx3d::Vec3d deltaVelocity;
        size_t coastCalls = 0;
        bool applied = false;
        std::string error;
        OrbitData postOrbit;
        dx3d::OrbitSystem::WorldState relativeBefore;
    };

    namespace maneuver_detail {
        // Both cached and synchronous previews resolve the frame after coasting
        // through any SOI changes. Only the isolated trial receives the impulse.
        inline void applyPreviewBurn(PatchedConicsSimulation& trial, const ManeuverNode& node,
            ManeuverPreview& result, const char* frameError) {
            if (!trial.relativeState(node.entity, result.relativeBefore)
                || !trial.bodyState(node.entity, result.before)) {
                result.error = frameError;
                return;
            }

            result.error = maneuverDeltaVelocity(node, result.relativeBefore, result.deltaVelocity);
            if (!result.error.empty()) return;
            result.error = trial.applyImpulse(node.entity, result.deltaVelocity);
            if (!result.error.empty()) return;

            result.applied = true;
            result.postOrbit = trial.orbitState(node.entity);
            trial.bodyState(node.entity, result.after);
        }
    }

    // Reuse a validated pre-burn snapshot when only delta-v changes.
    inline std::unique_ptr<PatchedConicsSimulation> prepareManeuver(const PatchedConicsSimulation& atNode,
        const ManeuverNode& node, ManeuverPreview& result) {
        result = {};
        constexpr auto missingState = "No validated state at the maneuver epoch.";
        if (atNode.epoch() != node.epoch) {
            result.error = missingState;
            return {};
        }

        auto trial = std::make_unique<PatchedConicsSimulation>(atNode);
        maneuver_detail::applyPreviewBurn(*trial, node, result, missingState);
        if (!result.applied) return {};
        return trial;
    }

    // Synchronous reference path. The fixed horizon includes both the coast
    // to the node and the remaining post-burn prediction.
    inline ManeuverPreview previewManeuver(const PatchedConicsSimulation& source,
        const ManeuverNode& node, PredictionRequest request, size_t maxCoastCalls = 128) {
        ManeuverPreview result;
        const double end = source.epoch() + request.duration;
        if (node.entity != request.entity || !std::isfinite(node.epoch) || !std::isfinite(end)
            || node.epoch <= source.epoch() || node.epoch > end || !node.hasFiniteDeltaVelocity()) {
            result.error = "Node must be within the prediction horizon with finite velocity changes.";
            return result;
        }

        auto trial = source;
        while (trial.epoch() < node.epoch && result.coastCalls < maxCoastCalls) {
            const auto step = trial.advance(node.epoch - trial.epoch());
            ++result.coastCalls;
            if (!step.error.empty()) {
                result.error = step.error;
                return result;
            }
            if (!(step.advanced > 0)) break;
        }
        if (trial.epoch() < node.epoch) {
            result.error = "Coast budget exhausted before reaching the maneuver.";
            return result;
        }

        maneuver_detail::applyPreviewBurn(trial, node, result, "No valid attractor-relative maneuver frame.");
        if (!result.applied) return result;
        request.duration = end - node.epoch;
        result.trajectory = predictTrajectory(trial, request);
        return result;
    }
}
