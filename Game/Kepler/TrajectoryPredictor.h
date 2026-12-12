#pragma once
#include <Game/Kepler/PhysicsModel.h>
#include <algorithm>
#include <cmath>

namespace Simulator {
    struct TrajectorySample {
        double epoch;
        dx3d::Vec3d position, velocity;
        dx3d::Entity referenceBody;
        dx3d::Vec3d referencePosition{};
    };
    struct PredictionRequest {
        dx3d::Entity entity;
        // Fixed horizon for synchronous predictors and manual jobs.
        // Automatic jobs choose both times from the active orbit instead.
        double duration = 1.0;
        double sampleInterval = 0.1;
        size_t maxAdvanceCalls = 256;
        size_t maxSamples = 1024;
        // World-length tolerance for midpoint/chord and event deviation.
        // Zero disables adaptive subdivision, not the mode's interval cap.
        double curveTolerance = 0.0;

        bool operator==(const PredictionRequest&) const = default;
    };
    struct TrajectoryPrediction {
        std::vector<TrajectorySample> samples;
        std::vector<PhysicsEvent> events;
        bool complete = false;
        std::string error;
        size_t advanceCalls = 0;
    };

    inline TrajectoryPrediction predictAdaptiveTrajectory(const PhysicsModel& source, const PredictionRequest& request) {
        TrajectoryPrediction output;
        auto simulation = source.clone();
        const double end = source.epoch()+request.duration;
        PhysicsBodyState initial;
        if (!simulation->bodyState(request.entity,initial)) {
            output.error="Prediction target has no valid world state."; return output;
        }
        output.samples.push_back({simulation->epoch(),initial.position,initial.velocity,initial.referenceBody,initial.referencePosition});
        double interval=request.sampleInterval;
        while (simulation->epoch()<end && output.samples.size()+2<=request.maxSamples
            && output.advanceCalls<request.maxAdvanceCalls) {
            const auto first=output.samples.back();
            const double dt=std::min(interval,end-first.epoch);
            const double middle=first.epoch+dt*0.5, finish=first.epoch+dt;
            if (!(middle>first.epoch && finish>middle)) {
                output.error="Prediction sampling reached time precision limits."; return output;
            }
            // Trial state and events are discarded when an interval needs refinement.
            auto trial=simulation->clone();
            std::vector<PhysicsEvent> events;
            auto advanceTo=[&](double target) {
                while(trial->epoch()<target) {
                    if(output.advanceCalls>=request.maxAdvanceCalls) return false;
                    const double before=trial->epoch();
                    const auto step=trial->advance(target-before);
                    ++output.advanceCalls;
                    events.insert(events.end(),step.events.begin(),step.events.end());
                    if(!step.error.empty()) { output.error=step.error; return false; }
                    if(!(trial->epoch()>before)) {
                        if(!step.limited) output.error="Prediction solver made no progress.";
                        return false;
                    }
                }
                return true;
            };
            PhysicsBodyState mid,last;
            if(!advanceTo(middle)) return output;
            if(!trial->bodyState(request.entity,mid)) {
                output.error="Prediction target has no valid midpoint state."; return output;
            }
            if(!advanceTo(finish)) return output;
            if(!trial->bodyState(request.entity,last)) {
                output.error="Prediction target has no valid endpoint state."; return output;
            }
            double deviation=(mid.position-(first.position+last.position)*0.5).magnitude();
            if(first.referenceBody==mid.referenceBody && mid.referenceBody==last.referenceBody) {
                const auto a=first.position-first.referencePosition;
                const auto b=mid.position-mid.referencePosition;
                const auto c=last.position-last.referencePosition;
                deviation=std::max(deviation,(b-(a+c)*0.5).magnitude());
            }
            // Tangent change catches some inflections missed by midpoint position.
            deviation=std::max(deviation,(last.velocity-first.velocity).magnitude()*dt/8);
            for(const auto& event:events) if(event.entity==request.entity) {
                const double fraction=std::clamp((event.epoch-first.epoch)/dt,0.0,1.0);
                deviation=std::max(deviation,(event.position-(first.position+(last.position-first.position)*fraction)).magnitude());
            }
            if(!std::isfinite(deviation)) { output.error="Non-finite prediction geometry."; return output; }
            if(deviation>request.curveTolerance) { interval=dt*0.5; continue; }
            simulation=std::move(trial);
            output.samples.push_back({middle,mid.position,mid.velocity,mid.referenceBody,mid.referencePosition});
            output.samples.push_back({finish,last.position,last.velocity,last.referenceBody,last.referencePosition});
            output.events.insert(output.events.end(),events.begin(),events.end());
            // Grow cautiously in smooth sections, never above the temporal cap.
            interval=std::min(request.sampleInterval,dt*(deviation<request.curveTolerance*0.25 ? 2.0 : 1.0));
        }
        output.complete=simulation->epoch()>=end;
        return output;
    }

    // Partial results are intentional when either budget is exhausted. Callers
    // must distinguish them from a complete horizon; no live state is mutated.
    inline TrajectoryPrediction predictTrajectory(const PhysicsModel& source, const PredictionRequest& request) {
        TrajectoryPrediction output;
        const double start = source.epoch(), end = start + request.duration;
        if (!std::isfinite(start) || !std::isfinite(request.duration) || request.duration < 0
            || !std::isfinite(end) || (request.duration > 0 && end == start)
            || !std::isfinite(request.sampleInterval) || request.sampleInterval <= 0
            || !std::isfinite(request.curveTolerance) || request.curveTolerance < 0
            || request.maxSamples == 0) {
            output.error = "Invalid prediction horizon, interval or sample budget.";
            return output;
        }
        if(request.curveTolerance>0) return predictAdaptiveTrajectory(source,request);
        auto simulation = source.clone();
        auto sample = [&]() {
            PhysicsBodyState state;
            if (!simulation->bodyState(request.entity, state)) {
                output.error = "Prediction target has no valid world state.";
                return false;
            }
            output.samples.push_back({simulation->epoch(), state.position, state.velocity,state.referenceBody,state.referencePosition});
            return true;
        };
        if (!sample()) return output;
        for (size_t call = 0; simulation->epoch() < end && call < request.maxAdvanceCalls
            && output.samples.size() < request.maxSamples; ++call) {
            const double before = simulation->epoch();
            const double dt = std::min(request.sampleInterval, end - before);
            const auto step = simulation->advance(dt);
            ++output.advanceCalls;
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
