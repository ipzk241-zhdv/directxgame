#pragma once
#include <Game/Kepler/ManeuverExecution.h>
#include <Game/Kepler/PatchedConicsSimulation.h>
#include <json.hpp>
#include <algorithm>
#include <span>
#include <unordered_map>
#include <vector>

namespace Simulator {
    inline constexpr size_t maxManeuverNodes = 256;

    inline std::vector<ManeuverNode> orderedManeuvers(std::vector<ManeuverNode> nodes) {
        // Different bodies may burn simultaneously. Preserve their storage order.
        std::stable_sort(nodes.begin(), nodes.end(), [](const auto& a, const auto& b) {
            return a.epoch < b.epoch;
        });
        return nodes;
    }

    // The current draft replaces its stored node rather than adding another burn.
    inline bool hasManeuverConflict(std::span<const ManeuverNode> nodes,
        const ManeuverNode& candidate, int replacedIndex = -1) {
        for (size_t i = 0; i < nodes.size(); ++i) {
            if (static_cast<int>(i) == replacedIndex) continue;
            if (nodes[i].entity == candidate.entity && nodes[i].epoch == candidate.epoch) return true;
        }
        return false;
    }

    // Scene-local IDs, never live ECS handles. Loading never restores armed state.
    inline nlohmann::json saveManeuvers(const std::vector<ManeuverNode>& nodes,
        const std::unordered_map<uint32_t, uint32_t>& ids) {
        auto result = nlohmann::json::array();
        for (const auto& node : nodes) {
            const auto target = ids.find(node.entity.id);
            if (!validManeuver(node) || target == ids.end()) continue;
            result.push_back({
                {"targetFileId", target->second},
                {"epoch", node.epoch},
                {"prograde", node.prograde},
                {"normal", node.normal},
                {"radialOut", node.radialOut}
            });
        }
        return result;
    }

    inline bool loadManeuvers(const nlohmann::json& json,
        const std::unordered_map<uint32_t, dx3d::Entity>& ids, std::vector<ManeuverNode>& output) {
        if (!json.is_array() || json.size() > maxManeuverNodes) return false;

        // Do not replace the caller's plan until every target and burn is valid.
        std::vector<ManeuverNode> loaded;
        loaded.reserve(json.size());
        try {
            for (const auto& item : json) {
                const auto target = ids.find(item.at("targetFileId").get<uint32_t>());
                if (target == ids.end()) return false;

                const ManeuverNode node{
                    target->second,
                    item.at("epoch").get<double>(),
                    item.at("prograde").get<double>(),
                    item.at("normal").get<double>(),
                    item.at("radialOut").get<double>()
                };
                if (!validManeuver(node) || hasManeuverConflict(loaded, node)) return false;
                loaded.push_back(node);
            }
        } catch (const nlohmann::json::exception&) {
            return false;
        }
        output = std::move(loaded);
        return true;
    }

    // Forecast only. Each copy owns its simulation, pending-node cursor and
    // event history so a rejected prediction trial cannot consume a real burn.
    class PlannedSimulation final : public PhysicsModel {
    public:
        PlannedSimulation(const PatchedConicsSimulation& source, std::vector<ManeuverNode> nodes)
            : simulation(source), m_nodes(orderedManeuvers(std::move(nodes))) {}

        std::unique_ptr<PhysicsModel> clone() const override {
            return std::make_unique<PlannedSimulation>(*this);
        }

        double epoch() const override { return simulation.epoch(); }

        bool bodyState(dx3d::Entity entity, PhysicsBodyState& state) const override {
            if (!simulation.bodyState(entity, state)) return false;

            // Do not let an early closed orbit hide a later planned burn.
            for (size_t i = m_next; i < m_nodes.size(); ++i) {
                if (m_nodes[i].entity == entity && m_nodes[i].epoch > epoch()) {
                    state.nextManeuverEpoch = m_nodes[i].epoch;
                    break;
                }
            }
            return true;
        }

        const std::vector<PhysicsEvent>& maneuverEvents() const { return m_maneuverEvents; }

        PhysicsStepResult advance(double duration) override {
            PhysicsStepResult result;
            if (!std::isfinite(duration) || duration < 0) {
                result.error = "Invalid plan interval.";
                return result;
            }

            // A snapshot can begin at a node. Emit its event before coasting.
            applyDueBurns(result);
            if (!result.error.empty() || duration == 0) return result;

            // One bounded solver call. Never advance past a pending burn.
            double coastTime = duration;
            if (m_next < m_nodes.size()) coastTime = std::min(coastTime, m_nodes[m_next].epoch - epoch());
            maneuver_detail::appendStep(result, simulation.advance(coastTime));
            if (result.error.empty()) applyDueBurns(result);
            result.limited = result.limited || result.advanced < duration;
            return result;
        }

        PatchedConicsSimulation simulation;

    private:
        void applyDueBurns(PhysicsStepResult& result) {
            while (m_next < m_nodes.size() && m_nodes[m_next].epoch <= epoch()) {
                const auto& node = m_nodes[m_next];
                if (node.epoch < epoch()) {
                    result.error = "Plan contains a past node.";
                    return;
                }
                result.error = applyBurn(node, result.events);
                if (!result.error.empty()) return;
                ++m_next;
            }
        }

        std::string applyBurn(const ManeuverNode& node, std::vector<PhysicsEvent>& events) {
            dx3d::OrbitSystem::WorldState relative;
            if (!simulation.relativeState(node.entity, relative)) return "Plan target has no maneuver frame.";
            PhysicsBodyState state;
            if (!simulation.bodyState(node.entity, state)) return "Plan target has no display state.";

            dx3d::Vec3d delta;
            auto error = maneuverDeltaVelocity(node, relative, delta);
            if (!error.empty()) return error;
            error = simulation.applyImpulse(node.entity, delta);
            if (!error.empty()) return error;

            // An impulse changes velocity, not position or reference frame.
            const PhysicsEvent event{
                PhysicsEvent::Kind::ManeuverApplied, node.entity, state.referenceBody, state.referenceBody,
                node.epoch, state.position, state.referencePosition, state.referencePosition
            };
            events.push_back(event);
            m_maneuverEvents.push_back(event);
            return {};
        }

        std::vector<ManeuverNode> m_nodes;
        std::vector<PhysicsEvent> m_maneuverEvents;
        size_t m_next = 0;
    };

    // Live plan: only successful burns are removed. Cancelling or encountering
    // an error leaves the remaining nodes available for editing and saving.
    class ManeuverPlan {
    public:
        std::vector<ManeuverNode> nodes;
        bool armed = false;
        std::string message;

        bool arm(double epoch) {
            if (armed) return false;
            if (nodes.empty() || nodes.size() > maxManeuverNodes || !std::isfinite(epoch)) {
                message = "Store a valid plan (1-256 nodes) before arming.";
                return false;
            }
            for (const auto& node : nodes) {
                if (!validManeuver(node) || node.epoch <= epoch) {
                    message = "Remove or reschedule past/invalid nodes before arming.";
                    return false;
                }
            }
            const std::span<const ManeuverNode> pending(nodes);
            for (size_t i = 0; i < nodes.size(); ++i) {
                if (hasManeuverConflict(pending.first(i), nodes[i])) {
                    message = "Two nodes for the same body cannot share an epoch.";
                    return false;
                }
            }

            nodes = orderedManeuvers(nodes);
            armed = true;
            message = "Plan armed; burns are validated again at execution.";
            return true;
        }

        void cancel() {
            armed = false;
            message = "Plan disarmed; remaining nodes retained.";
        }

        PhysicsStepResult advance(PatchedConicsPhysicsModel& physics, dx3d::OrbitSystem& orbits,
            const dx3d::TransformSystem& transforms,
            const dx3d::ComponentStorage<dx3d::CelestialBodyComponent>& bodies,
            double duration, double epoch) {
            if (!armed) return physics.advance(orbits, transforms, bodies, duration, epoch);

            PhysicsStepResult total;
            if (nodes.empty() || !maneuver_detail::validInterval(epoch, duration)) {
                total.error = "Invalid plan interval or empty armed plan.";
                stop(total.error);
                return total;
            }

            // Bound work even when a large time-warp frame spans many nodes.
            constexpr int maxBurnsPerFrame = 8;
            for (int i = 0; i < maxBurnsPerFrame && total.advanced < duration; ++i) {
                const auto burn = maneuver_detail::advanceToBurn(nodes.front(), physics, orbits, transforms,
                    bodies, duration - total.advanced, epoch + total.advanced);
                maneuver_detail::appendStep(total, burn.coast);
                if (!total.error.empty()) {
                    stop(total.error);
                    return total;
                }
                if (!burn.executed) break; // Coast ended before the node.

                nodes.erase(nodes.begin());
                if (nodes.empty()) {
                    stop("Plan completed.");
                    break;
                }
            }

            // Only an exhausted plan may coast freely for the rest of the frame.
            if (!armed && total.advanced < duration) {
                const auto rest = physics.advance(orbits, transforms, bodies,
                    duration - total.advanced, epoch + total.advanced);
                maneuver_detail::appendStep(total, rest);
            }
            total.limited = total.limited || total.advanced < duration;
            return total;
        }

    private:
        void stop(const std::string& reason) {
            armed = false;
            message = reason;
        }
    };
}
