#pragma once
#include <Game/Kepler/TrajectoryPredictor.h>

namespace Simulator {
    struct TrajectoryEdge { dx3d::Vec3d from, to; size_t segment; };
    struct TrajectoryMarker {
        dx3d::Vec3d position; double epoch; size_t segment;
        dx3d::Entity from, to;
    };
    struct TrajectoryGeometry {
        std::vector<TrajectoryEdge> edges;
        std::vector<TrajectoryMarker> markers;
    };

    // Split sampled edges at the exact event states, not interpolated positions.
    // Events for other bodies must not split or recolor the selected trajectory.
    inline TrajectoryGeometry buildTrajectoryGeometry(const TrajectoryPrediction& prediction, dx3d::Entity target) {
        TrajectoryGeometry geometry;
        if (prediction.samples.empty()) return geometry;
        std::vector<PhysicsEvent> events;
        const double start = prediction.samples.front().epoch, end = prediction.samples.back().epoch;
        for (const auto& event : prediction.events)
            if (event.entity == target && event.kind == PhysicsEvent::Kind::AttractorChanged
                && event.epoch >= start && event.epoch <= end) events.push_back(event);
        std::stable_sort(events.begin(), events.end(), [](const auto& a, const auto& b) { return a.epoch < b.epoch; });
        size_t next = 0, segment = 0;
        auto previous = prediction.samples.front().position;
        auto append = [&](const dx3d::Vec3d& position) {
            if ((position-previous).sqrMagnitude() > 0) geometry.edges.push_back({previous,position,segment});
            previous = position;
        };
        for (const auto& sample : prediction.samples) {
            while (next < events.size() && events[next].epoch <= sample.epoch) {
                append(events[next].position);
                ++segment;
                geometry.markers.push_back({events[next].position,events[next].epoch,segment,events[next].from,events[next].to});
                ++next;
            }
            append(sample.position);
        }
        return geometry;
    }
}
