#pragma once
#include <Game/Kepler/PredictionHorizon.h>
#include <Game/Kepler/TrajectoryPredictor.h>
#include <chrono>
#include <optional>

namespace Simulator {
    // Cooperative job: yields between solver calls, retaining uncommitted trial
    // state. The deadline is soft: an individual solver call cannot be preempted.
    class PredictionJob {
    public:
        PredictionJob(const PhysicsModel& source, PredictionRequest request,
            HorizonMode mode = HorizonMode::Manual)
            : m_request(request), m_state(source.clone()), m_mode(mode) {
            const double start = source.epoch();
            if (!std::isfinite(start) || !std::isfinite(request.curveTolerance)
                || request.curveTolerance < 0 || !request.maxSamples) {
                fail("Invalid prediction settings.");
                return;
            }

            PhysicsBodyState state;
            if (!m_state->bodyState(request.entity, state)) {
                fail("Invalid prediction target.");
                return;
            }

            if (m_mode == HorizonMode::Automatic) {
                m_horizon.startPatch(start, state);
                m_interval = m_horizon.maxInterval();
            } else {
                m_manualEnd = start + request.duration;
                m_interval = request.sampleInterval;
                if (!std::isfinite(m_manualEnd) || request.duration < 0
                    || !std::isfinite(m_interval) || m_interval <= 0) {
                    fail("Invalid prediction settings.");
                    return;
                }
                if (request.duration == 0) finish(PredictionStop::ManualEnd);
            }
            m_result.samples.push_back(sample(state, start));
        }

        bool done() const { return m_stop != PredictionStop::Running; }
        HorizonMode mode() const { return m_mode; }
        PredictionStop stopReason() const { return m_stop; }
        const TrajectoryPrediction& result() const { return m_result; }
        bool checkingReturn() const { return m_confirmation.has_value(); }

        // Keep computing the confirmation lap, but do not overlay a duplicate
        // pickable curve. A new encounter or failed return reveals that arc.
        size_t visibleSamples() const {
            return m_firstLapSamples ? m_firstLapSamples : m_result.samples.size();
        }

        void tick(double milliseconds = 1.0, size_t callBudget = 16) {
            if (done() || milliseconds <= 0 || callBudget == 0) return;
            const auto deadline = std::chrono::steady_clock::now()
                + std::chrono::duration<double, std::milli>(milliseconds);
            for (size_t call = 0; call < callBudget && !done() && std::chrono::steady_clock::now() < deadline; ++call) {
                if (m_result.advanceCalls >= m_request.maxAdvanceCalls) {
                    finish(PredictionStop::CallLimit);
                    break;
                }
                if (m_confirmation) {
                    checkReturn();
                    continue;
                }
                if (!m_trial && !beginTrial()) break;

                const double target = m_secondHalf ? m_finish : m_midTime;
                const double before = m_trial->epoch();
                const auto step = m_trial->advance(target - before);
                ++m_result.advanceCalls;
                if (!step.error.empty()) {
                    fail(step.error);
                    break;
                }
                if (!(step.advanced > 0) || !(m_trial->epoch() > before)) {
                    fail("Prediction solver made no progress.");
                    break;
                }
                m_events.insert(m_events.end(), step.events.begin(), step.events.end());
                if (m_trial->epoch() < target) continue; // Partial physics step.

                PhysicsBodyState state;
                if (!m_trial->bodyState(m_request.entity, state)) {
                    fail("Invalid predicted state.");
                    break;
                }
                if (!m_secondHalf) {
                    m_mid = state;
                    m_secondHalf = true;
                } else {
                    evaluateTrial(state);
                }
            }
        }

    private:
        // The first lap already supplies a clickable curve. Check the next one
        // on a single isolated copy, without paying to tessellate it again.
        struct Confirmation {
            std::unique_ptr<PhysicsModel> state;
            AutomaticHorizon horizon;
            std::vector<TrajectorySample> samples;
            std::vector<PhysicsEvent> events;
        };

        // Repeated additions of period / N can leave a tiny tail that no
        // longer has a representable midpoint. Snap only near the checkpoint,
        // relative to this interval (not the potentially huge absolute epoch).
        static double checkpointEnd(double start, double interval, double end) {
            const double next = start + interval;
            return end - next <= interval * 1e-6 ? end : next;
        }

        void checkReturn() {
            auto& probe = *m_confirmation;
            if (m_result.samples.size() + probe.samples.size() >= m_request.maxSamples) {
                finish(PredictionStop::SampleLimit);
                return;
            }

            const double before = probe.state->epoch();
            const double end = checkpointEnd(before, probe.horizon.maxInterval(), probe.horizon.target());
            const auto step = probe.state->advance(end - before);
            ++m_result.advanceCalls;
            if (!step.error.empty()) {
                fail(step.error);
                return;
            }
            const double now = probe.state->epoch();
            if (!(step.advanced > 0) || !(now > before)) {
                fail("Orbit confirmation made no progress.");
                return;
            }
            PhysicsBodyState state;
            if (!probe.state->bodyState(m_request.entity, state)) {
                fail("Invalid orbit confirmation state.");
                return;
            }

            const auto stop = probe.horizon.accept(now, state, targetChanged(step.events));
            if (!probe.horizon.firstLapComplete()) {
                // The path diverged. Resume ordinary adaptive sampling from
                // the end of lap one; none of this trial's events were published.
                m_confirmation.reset();
                return;
            }
            probe.samples.push_back(sample(state, now));
            probe.events.insert(probe.events.end(), step.events.begin(), step.events.end());
            if (stop != PredictionStop::RepeatedOrbit) return;

            m_firstLapSamples = m_result.samples.size();
            m_result.samples.insert(m_result.samples.end(), probe.samples.begin(), probe.samples.end());
            m_result.events.insert(m_result.events.end(), probe.events.begin(), probe.events.end());
            finish(stop);
        }

        bool targetChanged(const std::vector<PhysicsEvent>& events) const {
            return std::any_of(events.begin(), events.end(),
                [&](const PhysicsEvent& event) { return event.entity == m_request.entity; });
        }

        bool beginTrial() {
            if (m_result.samples.size() + 2 > m_request.maxSamples) {
                finish(PredictionStop::SampleLimit);
                return false;
            }
            m_first = m_result.samples.back();
            const double end = m_mode == HorizonMode::Automatic ? m_horizon.target() : m_manualEnd;
            m_finish = m_mode == HorizonMode::Automatic
                ? checkpointEnd(m_first.epoch, m_interval, end)
                : std::min(end, m_first.epoch + m_interval);
            m_midTime = m_first.epoch + (m_finish - m_first.epoch) / 2;
            if (!std::isfinite(end) || !(m_midTime > m_first.epoch && m_finish > m_midTime)) {
                fail("Prediction reached time precision limits.");
                return false;
            }
            m_trial = m_state->clone();
            m_events.clear();
            m_secondHalf = false;
            return true;
        }

        double drawingError(const PhysicsBodyState& last, double dt) const {
            double error = (m_mid.position - (m_first.position + last.position) * 0.5).magnitude();
            if (m_first.referenceBody == m_mid.referenceBody && m_mid.referenceBody == last.referenceBody) {
                const auto a = m_first.position - m_first.referencePosition;
                const auto b = m_mid.position - m_mid.referencePosition;
                const auto c = last.position - last.referencePosition;
                error = std::max(error, (b - (a + c) * 0.5).magnitude());
            }
            error = std::max(error, (last.velocity - m_first.velocity).magnitude() * dt / 8);
            for (const auto& event : m_events) {
                if (event.entity != m_request.entity) continue;
                const double t = std::clamp((event.epoch - m_first.epoch) / dt, 0.0, 1.0);
                const auto chord = m_first.position + (last.position - m_first.position) * t;
                error = std::max(error, (event.position - chord).magnitude());
            }
            return error;
        }

        void evaluateTrial(const PhysicsBodyState& state) {
            const double dt = m_finish - m_first.epoch;
            const double error = drawingError(state, dt);
            if (!std::isfinite(error)) {
                fail("Non-finite predicted geometry.");
                return;
            }
            if (m_request.curveTolerance > 0 && error > m_request.curveTolerance) {
                m_interval = dt / 2;
                m_trial.reset();
                return;
            }

            m_state = std::move(m_trial);
            m_result.samples.push_back(sample(m_mid, m_midTime));
            m_result.samples.push_back(sample(state, m_finish));
            m_result.events.insert(m_result.events.end(), m_events.begin(), m_events.end());
            const double nextInterval = dt * (error < m_request.curveTolerance / 4 ? 2 : 1);
            if (m_mode == HorizonMode::Manual) {
                m_interval = std::min(m_request.sampleInterval, nextInterval);
                if (m_state->epoch() >= m_manualEnd) finish(PredictionStop::ManualEnd);
                return;
            }

            const bool changed = targetChanged(m_events);
            const double previousTarget = m_horizon.target();
            const bool hadFirstLap = m_horizon.firstLapComplete();
            const auto stop = m_horizon.accept(m_finish, state, changed);
            if (!hadFirstLap && m_horizon.firstLapComplete())
                m_confirmation = Confirmation{m_state->clone(), m_horizon};

            // Recompute cadence at a new patch or lap. A short final interval
            // before a burn must not pin the entire next orbit to a tiny step.
            m_interval = changed || m_finish >= previousTarget
                ? m_horizon.maxInterval() : std::min(m_horizon.maxInterval(), nextInterval);
            if (stop != PredictionStop::Running) finish(stop);
        }

        static TrajectorySample sample(const PhysicsBodyState& state, double epoch) {
            return {epoch, state.position, state.velocity, state.referenceBody, state.referencePosition};
        }
        void finish(PredictionStop reason) {
            m_confirmation.reset();
            m_stop = reason;
            m_result.complete = reason == PredictionStop::ManualEnd
                || reason == PredictionStop::RepeatedOrbit || reason == PredictionStop::OpenWindow;
        }
        void fail(const std::string& message) {
            m_result.error = message;
            finish(PredictionStop::Error);
        }

        PredictionRequest m_request;
        TrajectoryPrediction m_result;
        std::unique_ptr<PhysicsModel> m_state, m_trial;
        HorizonMode m_mode;
        AutomaticHorizon m_horizon;
        std::optional<Confirmation> m_confirmation;
        PredictionStop m_stop = PredictionStop::Running;
        size_t m_firstLapSamples = 0;
        TrajectorySample m_first;
        PhysicsBodyState m_mid;
        std::vector<PhysicsEvent> m_events;
        double m_manualEnd = 0, m_interval = 0, m_midTime = 0, m_finish = 0;
        bool m_secondHalf = false;
    };
}
