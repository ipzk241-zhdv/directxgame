#pragma once
#include <Game/Kepler/PhysicsModel.h>
#include <algorithm>
#include <cmath>

namespace Simulator {
    struct TrajectorySample {
        double epoch;
        dx3d::Vec3d position, velocity;
    };
    struct PredictionRequest {
        dx3d::Entity entity;
        double duration = 1.0;
        double sampleInterval = 0.1;
        size_t maxAdvanceCalls = 256;
        size_t maxSamples = 1024;
    };
    struct TrajectoryPrediction {
        std::vector<TrajectorySample> samples;
        std::vector<PhysicsEvent> events;
        bool complete = false;
        std::string error;
    };

    // Partial results are intentional when either budget is exhausted. Callers
    // must distinguish them from a complete horizon; no live state is mutated.
    inline TrajectoryPrediction predictTrajectory(const PhysicsModel& source, const PredictionRequest& request) {
        TrajectoryPrediction output;
        const double start = source.epoch(), end = start + request.duration;
        if (!std::isfinite(start) || !std::isfinite(request.duration) || request.duration < 0
            || !std::isfinite(end) || (request.duration > 0 && end == start)
            || !std::isfinite(request.sampleInterval) || request.sampleInterval <= 0
            || request.maxSamples == 0) {
            output.error = "Invalid prediction horizon, interval or sample budget.";
            return output;
        }
        auto simulation = source.clone();
        auto sample = [&]() {
            PhysicsBodyState state;
            if (!simulation->bodyState(request.entity, state)) {
                output.error = "Prediction target has no valid world state.";
                return false;
            }
            output.samples.push_back({simulation->epoch(), state.position, state.velocity});
            return true;
        };
        if (!sample()) return output;
        for (size_t call = 0; simulation->epoch() < end && call < request.maxAdvanceCalls
            && output.samples.size() < request.maxSamples; ++call) {
            const double before = simulation->epoch();
            const double dt = std::min(request.sampleInterval, end - before);
            const auto step = simulation->advance(dt);
            output.events.insert(output.events.end(), step.events.begin(), step.events.end());
            if (step.advanced > 0 && !sample()) return output;
            if (!step.error.empty()) { output.error = step.error; return output; }
            if (!(simulation->epoch() > before)) {
                if (!step.limited) output.error = "Prediction solver made no progress.";
                return output;
            }
        }
        output.complete = simulation->epoch() >= end;
        return output;
    }
}
