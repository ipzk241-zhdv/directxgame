#pragma once
#include <Game/Kepler/ManeuverPlan.h>
#include <Game/Kepler/ManeuverPreview.h>
#include <Game/Kepler/PredictionJob.h>
#include <chrono>

namespace Simulator {
    // One paused target. The colored baseline has no burns; the draft preview
    // coasts through prior stored burns and continues through later ones.
    // Everything here runs on copies; neither ECS writes nor GUI calls belong here.
    class PredictionSession {
    public:
        const PredictionJob* baseline() const { return m_baseline.get(); }
        const PredictionJob* postBurn() const { return m_postBurn.get(); }
        const ManeuverPreview& preview() const { return m_preview; }
        const PredictionRequest& request() const { return m_request; }
        dx3d::Entity entity() const { return m_request.entity; }
        double epoch() const { return m_epoch; }
        bool preparing() const { return m_preparing; }
        size_t coastCalls() const { return m_coastCalls; }
        double solverMilliseconds() const { return m_solverMs; }

        const std::vector<PhysicsEvent>& priorBurnEvents() const {
            static const std::vector<PhysicsEvent> empty;
            // A disabled or invalid draft may still have a reusable coast,
            // but its old markers no longer describe the active request.
            if (!m_coast || (!m_preparing && !m_preview.applied)) return empty;
            return m_coast->maneuverEvents();
        }

        // Callers discard the whole session on a live physics edit or scene
        // change. A draft edit alone can keep the baseline and pre-burn state.
        // Return true when the viewport also needs a new baseline.
        bool start(const PatchedConicsSimulation& snapshot, const PredictionRequest& request,
            HorizonMode mode, bool forceBaseline) {
            const bool sameSource = m_baseline && entity() == request.entity && m_epoch == snapshot.epoch();
            const bool replace = forceBaseline || !sameSource
                || m_baseline->mode() != mode || m_request != request;
            if (!sameSource || forceBaseline) m_coast.reset();
            m_epoch = snapshot.epoch();
            m_request = request;
            if (replace) m_baseline = std::make_unique<PredictionJob>(snapshot, request, mode);
            clearDraft();
            return replace;
        }

        void clearDraft() {
            m_preview = {};
            m_postBurn.reset();
            m_preparing = false;
            m_later.clear();
        }

        void previewDraft(const PatchedConicsSimulation& snapshot, const ManeuverNode& draft,
            const std::vector<ManeuverNode>& stored, int editedIndex) {
            clearDraft();
            if (!m_baseline || draft.entity != entity() || snapshot.epoch() != m_epoch) {
                m_preview.error = "Draft does not match the prediction target or epoch.";
                return;
            }
            if (!std::isfinite(draft.epoch) || draft.epoch <= m_epoch) {
                m_preview.error = "Arming blocked: choose a finite future node epoch.";
                return;
            }
            if (m_baseline->mode() == HorizonMode::Manual && (!std::isfinite(m_request.duration)
                || draft.epoch > m_epoch + m_request.duration)) {
                m_preview.error = "Node outside the manual horizon. Enable automatic horizon or extend the duration.";
                return;
            }

            if (hasManeuverConflict(stored, draft, editedIndex)) {
                m_preview.error = "A stored node already occupies this time. Select it in the list to edit it, or change the draft epoch.";
                return;
            }

            std::vector<ManeuverNode> earlier;
            for (size_t i = 0; i < stored.size(); ++i) {
                const auto& node = stored[i];
                if (static_cast<int>(i) == editedIndex || node.entity != entity() || node.epoch <= m_epoch) continue;
                if (node.epoch < draft.epoch) earlier.push_back(node);
                else m_later.push_back(node);
            }

            // Changing only delta-v cannot affect the state immediately before
            // the impulse. Editing an earlier node at the same epoch can.
            if (!m_coast || m_node.epoch != draft.epoch || m_earlier != earlier) {
                m_earlier = std::move(earlier);
                m_coast = std::make_unique<PlannedSimulation>(snapshot, m_earlier);
                m_coastCalls = 0;
            }
            m_node = draft;
            m_preparing = true;
        }

        // Advance cooperatively. The baseline gets the first slice; unused
        // time remains available for node validation and the magenta curve.
        void tick(double budgetMs) {
            if (!m_baseline || budgetMs <= 0) return;
            const auto startTime = Clock::now();
            m_baseline->tick(budgetMs * baselineShare, baselineCallsPerFrame);
            if (m_preparing) advanceToDraft(startTime, budgetMs);
            if (m_postBurn) m_postBurn->tick(budgetMs - elapsedMs(startTime), postBurnCallsPerFrame);
            m_solverMs = elapsedMs(startTime);
        }

    private:
        using Clock = std::chrono::steady_clock;
        static constexpr double baselineShare = 0.375;
        static constexpr size_t baselineCallsPerFrame = 8;
        static constexpr size_t coastCallsPerFrame = 8;
        static constexpr size_t postBurnCallsPerFrame = 16;
        static constexpr size_t coastCallLimit = 8192;

        static double elapsedMs(Clock::time_point start) {
            return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        }

        void advanceToDraft(Clock::time_point start, double budgetMs) {
            for (size_t i = 0; i < coastCallsPerFrame && m_coast->epoch() < m_node.epoch; ++i) {
                if (elapsedMs(start) >= budgetMs) return;
                const auto step = m_coast->advance(m_node.epoch - m_coast->epoch());
                ++m_coastCalls;
                const bool exhausted = m_coastCalls >= coastCallLimit && m_coast->epoch() < m_node.epoch;
                if (!step.error.empty() || !(step.advanced > 0) || exhausted) {
                    m_preview.error = !step.error.empty() ? step.error
                        : "Node validation made no progress or exhausted its total work budget.";
                    m_preparing = false;
                    m_coast.reset();
                    return;
                }
            }
            if (m_coast->epoch() >= m_node.epoch) startPostBurn();
        }

        void startPostBurn() {
            m_preparing = false;
            auto afterImpulse = prepareManeuver(m_coast->simulation, m_node, m_preview);
            if (!afterImpulse) return;

            // Manual forecasts share an absolute end epoch, not a duration.
            auto request = m_request;
            const auto mode = m_baseline->mode();
            if (mode == HorizonMode::Manual) request.duration = m_epoch + request.duration - m_node.epoch;
            PlannedSimulation planned(*afterImpulse, std::move(m_later));
            m_postBurn = std::make_unique<PredictionJob>(planned, request, mode);
        }

        PredictionRequest m_request;
        double m_epoch = 0;
        double m_solverMs = 0;
        std::unique_ptr<PredictionJob> m_baseline;
        std::unique_ptr<PredictionJob> m_postBurn;

        ManeuverNode m_node;
        ManeuverPreview m_preview;
        std::unique_ptr<PlannedSimulation> m_coast;
        std::vector<ManeuverNode> m_earlier, m_later;
        size_t m_coastCalls = 0;
        bool m_preparing = false;
    };
}
