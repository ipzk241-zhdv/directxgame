#pragma once
#include <Game/Kepler/Maneuver.h>
#include <Game/Kepler/PatchedConicsPhysicsModel.h>
#include <algorithm>
#include <utility>

namespace Simulator {
    namespace maneuver_detail {
        inline bool validInterval(double epoch, double duration) {
            return std::isfinite(epoch) && std::isfinite(duration) && duration >= 0
                && std::isfinite(epoch + duration);
        }

        inline void appendStep(PhysicsStepResult& total, const PhysicsStepResult& step) {
            total.advanced += step.advanced;
            total.events.insert(total.events.end(), step.events.begin(), step.events.end());
            total.limited = step.limited;
            total.error = step.error;
        }

        struct BurnStep {
            PhysicsStepResult coast;
            dx3d::Vec3d delta;
            bool executed = false;
        };

        // Single burns and plans must agree on the exact boundary. Stop at this
        // burn; the caller decides whether to coast further or process another.
        inline BurnStep advanceToBurn(const ManeuverNode& node, PatchedConicsPhysicsModel& physics,
            dx3d::OrbitSystem& orbits, const dx3d::TransformSystem& transforms,
            const dx3d::ComponentStorage<dx3d::CelestialBodyComponent>& bodies,
            double duration, double epoch) {
            BurnStep step;
            if (!orbits.hasOrbit(node.entity)) {
                step.coast.error = "Maneuver target no longer exists.";
                return step;
            }
            if (epoch > node.epoch) {
                step.coast.error = "Maneuver epoch has already passed; burn not applied.";
                return step;
            }

            const double untilBurn = node.epoch - epoch;
            const double coastTime = std::min(duration, untilBurn);
            if (coastTime > 0) {
                step.coast = physics.advance(orbits, transforms, bodies, coastTime, epoch);
                if (!step.coast.error.empty() || step.coast.advanced < coastTime) return step;
            }
            // A positive frame can begin at a second body's simultaneous burn.
            // A zero-duration update, however, never executes a live burn.
            if (duration == 0 || duration < untilBurn) return step;

            // Coasting may have crossed an SOI: resolve the axes only now.
            const auto& orbit = orbits.getOrbit(node.entity);
            const dx3d::OrbitSystem::WorldState relative{
                orbit.positionRelativeToAttractor, orbit.velocityRelativeToAttractor
            };
            step.coast.error = maneuverDeltaVelocity(node, relative, step.delta);
            if (step.coast.error.empty())
                step.coast.error = applyWorldImpulse(orbits, transforms, bodies, node.entity, step.delta);
            step.executed = step.coast.error.empty();
            return step;
        }
    }

    class ManeuverExecution {
    public:
        enum class Status { Empty, Armed, Executed, Cancelled, Failed };
        Status status = Status::Empty;
        ManeuverNode node;
        std::string message;
        dx3d::Vec3d appliedDelta;

        bool arm(const ManeuverNode& draft, double epoch) {
            if (status == Status::Armed || !validManeuver(draft)
                || !std::isfinite(epoch) || draft.epoch <= epoch) return false;

            node = draft;
            status = Status::Armed;
            message = "Armed";
            appliedDelta = {};
            return true;
        }

        void cancel() {
            if (status != Status::Armed) return;
            status = Status::Cancelled;
            message = "Cancelled";
        }

        PhysicsStepResult advance(PatchedConicsPhysicsModel& physics, dx3d::OrbitSystem& orbits,
            const dx3d::TransformSystem& transforms,
            const dx3d::ComponentStorage<dx3d::CelestialBodyComponent>& bodies,
            double duration, double epoch) {
            if (status != Status::Armed) return physics.advance(orbits, transforms, bodies, duration, epoch);
            if (!maneuver_detail::validInterval(epoch, duration)) {
                PhysicsStepResult invalid;
                invalid.error = "Invalid maneuver simulation interval.";
                return fail(std::move(invalid));
            }

            auto burn = maneuver_detail::advanceToBurn(node, physics, orbits, transforms, bodies, duration, epoch);
            appliedDelta = burn.delta;
            if (!burn.coast.error.empty()) return fail(std::move(burn.coast));
            if (!burn.executed) return std::move(burn.coast);

            // Commit first: even a failed post-burn coast must not replay the impulse.
            status = Status::Executed;
            message = "Executed once at the scheduled epoch";
            const double remainder = duration - (node.epoch - epoch);
            if (remainder > 0) {
                const auto after = physics.advance(orbits, transforms, bodies, remainder, node.epoch);
                maneuver_detail::appendStep(burn.coast, after);
            }
            return std::move(burn.coast);
        }

    private:
        PhysicsStepResult fail(PhysicsStepResult result) {
            status = Status::Failed;
            message = result.error;
            return result;
        }
    };
}
