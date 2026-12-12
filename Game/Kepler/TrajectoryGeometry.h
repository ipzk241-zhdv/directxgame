#pragma once
#include <Game/Kepler/TrajectoryPredictor.h>
#include <functional>
#include <limits>

namespace Simulator {
    struct TrajectoryEdge { dx3d::Vec3d from, to; size_t segment; double fromEpoch=0,toEpoch=0; };
    struct TrajectoryMarker {
        dx3d::Vec3d position; double epoch; size_t segment;
        dx3d::Entity from, to;
        bool departure=false;
    };
    struct TrajectoryGeometry {
        std::vector<TrajectoryEdge> edges;
        std::vector<TrajectoryMarker> markers;
        std::vector<TrajectoryMarker> maneuverMarkers;
    };
    inline double trajectoryEpochAtScreenFraction(const TrajectoryEdge& edge,double fraction,double fromW,double toW) {
        const double s=std::clamp(fraction,0.0,1.0);
        // Perspective-correct interpolation along the straight rendered chord.
        const double t=(s/toW)/((1-s)/fromW+s/toW);
        return edge.fromEpoch+(edge.toEpoch-edge.fromEpoch)*t;
    }

    // Split sampled edges at the exact event states, not interpolated positions.
    // Events for other bodies must not split or recolor the selected trajectory.
    inline TrajectoryGeometry buildTrajectoryGeometry(const TrajectoryPrediction& prediction, dx3d::Entity target,
        const std::function<dx3d::Vec3d(dx3d::Entity)>& anchor = {},
        size_t sampleCount = std::numeric_limits<size_t>::max()) {
        TrajectoryGeometry geometry;
        sampleCount = std::min(sampleCount, prediction.samples.size());
        if (!sampleCount) return geometry;
        geometry.edges.reserve(sampleCount - 1);
        std::vector<PhysicsEvent> events;
        const double start = prediction.samples.front().epoch, end = prediction.samples[sampleCount - 1].epoch;
        for (const auto& event : prediction.events)
            if (event.entity == target
                && event.epoch >= start && event.epoch <= end) events.push_back(event);
        std::stable_sort(events.begin(), events.end(), [](const auto& a, const auto& b) { return a.epoch < b.epoch; });
        size_t next = 0, segment = 0;
        auto display=[&](const dx3d::Vec3d& position,dx3d::Entity body,const dx3d::Vec3d& origin) {
            return anchor ? position-origin+anchor(body) : position;
        };
        const auto& initial=prediction.samples.front();
        auto previous = display(initial.position,initial.referenceBody,initial.referencePosition);
        double previousEpoch=initial.epoch;
        auto append = [&](const dx3d::Vec3d& position,double epoch) {
            if (epoch>previousEpoch && (position-previous).sqrMagnitude() > 0) geometry.edges.push_back({previous,position,segment,previousEpoch,epoch});
            previous = position;
            previousEpoch=epoch;
        };
        for (size_t i = 0; i < sampleCount; ++i) {
            const auto& sample = prediction.samples[i];
            while (next < events.size() && events[next].epoch <= sample.epoch) {
                const auto& event=events[next];
                append(display(event.position,event.from,event.fromOrigin),event.epoch);
                if(event.kind==PhysicsEvent::Kind::ManeuverApplied) {
                    // Impulses kink the path, but do not create an SOI patch.
                    geometry.maneuverMarkers.push_back({previous,event.epoch,segment,event.from,event.to,false});
                    ++next; continue;
                }
                ++segment;
                if(anchor) geometry.markers.push_back({previous,event.epoch,segment,event.from,event.to,true});
                previous=display(event.position,event.to,event.toOrigin);
                geometry.markers.push_back({previous,event.epoch,segment,event.from,event.to,false});
                ++next;
            }
            append(display(sample.position,sample.referenceBody,sample.referencePosition),sample.epoch);
        }
        return geometry;
    }
}
