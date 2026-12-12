#pragma once
#include <Game/Kepler/ManeuverPlan.h>
#include <algorithm>

namespace dx3d {
    // Unsaved edits shared by the numeric controls and viewport handles.
    // Selecting a stored node copies its values; only store() writes them back.
    struct ManeuverDraft {
        Simulator::ManeuverNode node;
        int planIndex = -1;
        bool previewEnabled = false;
        bool refreshPending = false;

        void requestRefresh(bool immediate = false) {
            refreshPending = true;
            if (immediate) m_lastRefresh = -1;
        }

        bool refreshDue(double now) const {
            return refreshPending && (m_lastRefresh < 0 || now - m_lastRefresh >= 1.0 / 60.0);
        }

        void markRefreshed(double now) {
            refreshPending = false;
            m_lastRefresh = now;
        }

        void setTarget(Entity target, double epoch) {
            if (node.entity == target) return;
            node = {target, epoch + defaultDelay};
            planIndex = -1;
            refreshPending = false;
        }

        void selectStored(int index, const Simulator::ManeuverNode& stored) {
            planIndex = index;
            node = stored;
            previewEnabled = true;
            requestRefresh(true);
        }

        void moveTo(double epoch) {
            node.epoch = epoch;
            previewEnabled = true;
            requestRefresh();
        }

        void newDraft(double now, const Simulator::ManeuverPlan& plan) {
            planIndex = -1;
            node = {node.entity, now + defaultDelay};
            for (const auto& stored : plan.nodes) {
                if (stored.entity == node.entity)
                    node.epoch = std::max(node.epoch, stored.epoch + defaultDelay);
            }
            previewEnabled = true;
            requestRefresh();
        }

        void store(Simulator::ManeuverPlan& plan, double now, bool hasOrbit) {
            if (plan.armed) return;
            const bool adding = planIndex < 0;
            const bool validSlot = adding ? plan.nodes.size() < Simulator::maxManeuverNodes
                : static_cast<size_t>(planIndex) < plan.nodes.size() && plan.nodes[planIndex].entity == node.entity;
            if (!hasOrbit || !Simulator::validManeuver(node) || node.epoch <= now
                || !validSlot || Simulator::hasManeuverConflict(plan.nodes, node, planIndex)) {
                plan.message = "Node must be finite, future, unique for this body/time; maximum 256 nodes.";
                return;
            }
            if (adding) {
                planIndex = static_cast<int>(plan.nodes.size());
                plan.nodes.push_back(node);
            } else {
                plan.nodes[planIndex] = node;
            }
            plan.message = "Stored. F5 saves the plan; F6 loads it disarmed.";
            requestRefresh();
        }

        void eraseSelected(Simulator::ManeuverPlan& plan) {
            if (plan.armed || planIndex < 0 || static_cast<size_t>(planIndex) >= plan.nodes.size()) return;
            plan.nodes.erase(plan.nodes.begin() + planIndex);
            planIndex = -1;
            requestRefresh();
        }

    private:
        static constexpr double defaultDelay = 0.5;
        double m_lastRefresh = -1;
    };
}
