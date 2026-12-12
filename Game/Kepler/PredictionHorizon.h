#pragma once
#include <Game/Kepler/PhysicsModel.h>
#include <cmath>

namespace Simulator {
    enum class HorizonMode { Manual, Automatic };
    enum class PredictionStop { Running, ManualEnd, RepeatedOrbit, OpenWindow, CallLimit, SampleLimit, Error };

    // Per-job ceilings, independent of the UI's much smaller per-frame slice.
    // A detailed first lap alone can need thousands of points in the default scene.
    inline constexpr size_t automaticCallLimit = 16384;
    inline constexpr size_t automaticSampleLimit = 12289;

    // Tracks only accepted states. A trial that is rejected for drawing error
    // must not reset the orbit check or consume a scheduled maneuver.
    class AutomaticHorizon {
    public:
        void startPatch(double epoch, const PhysicsBodyState& state) {
            m_reference = state.referenceBody;
            m_position = state.position - state.referencePosition;
            m_velocity = state.velocity - state.referenceVelocity;
            m_period = state.orbitalPeriod;
            m_firstLapComplete = false;
            m_leftStart = false;

            const bool periodic = !m_reference.isNull() && state.respondsToGravity
                && std::isfinite(m_period) && m_period > 0.0
                && m_position.magnitude() > 0.0 && m_velocity.magnitude() > 0.0;
            if (!periodic) m_period = 0.0;

            if (state.nextManeuverEpoch && *state.nextManeuverEpoch > epoch) {
                // Land on the next burn even if there are several revolutions
                // before it. Its accepted event starts a new patch.
                m_target = *state.nextManeuverEpoch;
                m_maxInterval = periodic ? m_period / intervalsPerOrbit : (m_target - epoch) / openIntervals;
            } else if (periodic) {
                m_target = epoch + m_period;
                m_maxInterval = m_period / intervalsPerOrbit;
            } else {
                // Escape, radial motion, or a model with no period hint. Scale
                // the preview to local travel time, not to a scene-wide distance.
                const double speed = m_velocity.magnitude();
                double window = speed > 0.0 ? 4.0 * m_position.magnitude() / speed : 0.0;
                if (!(window > 0.0) || !std::isfinite(window)) window = 2.0;
                m_target = epoch + window;
                m_maxInterval = window / openIntervals;
            }
        }

        PredictionStop accept(double epoch, const PhysicsBodyState& state, bool patchChanged) {
            if (patchChanged || state.referenceBody != m_reference) {
                startPatch(epoch, state);
                return PredictionStop::Running;
            }

            const auto position = state.position - state.referencePosition;
            const double displacement = (position - m_position).magnitude();
            // A stationary body or a short run of nearby samples is not a lap.
            if (displacement > 0.1 * m_position.magnitude()) m_leftStart = true;
            if (epoch < m_target) return PredictionStop::Running;
            if (m_period == 0.0) return PredictionStop::OpenWindow;

            const auto velocity = state.velocity - state.referenceVelocity;
            const bool returned = m_leftStart
                && displacement <= returnTolerance * m_position.magnitude()
                && (velocity - m_velocity).magnitude() <= returnTolerance * m_velocity.magnitude();
            if (!returned) {
                // The period is only a hint. Re-anchor instead of declaring
                // closure if the state has not actually repeated.
                startPatch(epoch, state);
                return PredictionStop::Running;
            }
            if (m_firstLapComplete) return PredictionStop::RepeatedOrbit;

            m_firstLapComplete = true;
            m_target = epoch + m_period;
            m_leftStart = false;
            return PredictionStop::Running;
        }

        double target() const { return m_target; }
        double maxInterval() const { return m_maxInterval; }
        bool firstLapComplete() const { return m_firstLapComplete; }

    private:
        static constexpr double returnTolerance = 1e-6;
        static constexpr double intervalsPerOrbit = 64.0;
        static constexpr double openIntervals = 128.0;
        dx3d::Entity m_reference;
        dx3d::Vec3d m_position, m_velocity;
        double m_period = 0.0;
        double m_target = 0.0;
        double m_maxInterval = 0.0;
        bool m_leftStart = false;
        bool m_firstLapComplete = false;
    };
}
