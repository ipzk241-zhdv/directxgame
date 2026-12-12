#pragma once
#include <DX3D/Game/Entity.h>
#include <DX3D/Math/Vec3d.h>
#include <memory>
#include <optional>
#include <vector>
#include <string>

namespace Simulator {
    // Common inertial world axes; scene length/mass/time units, not implicitly SI.
    // No orbital elements or attractor are required by the shared state contract.
    struct PhysicsBodyState {
        dx3d::Entity entity;
        dx3d::Vec3d position{}, velocity{};
        double mass = 0.0;
        bool providesGravity = false;
        bool respondsToGravity = false;
        // Optional non-rotating display frame; dynamics remain inertial.
        dx3d::Entity referenceBody;
        dx3d::Vec3d referencePosition{};
        dx3d::Vec3d referenceVelocity{};
        // Optional forecast hints, not requirements on the propagation model.
        // A period suggests when to test for a return; it does not prove one.
        double orbitalPeriod = 0.0;
        std::optional<double> nextManeuverEpoch;
    };
    struct PhysicsEvent {
        enum class Kind { AttractorChanged, ManeuverApplied };
        Kind kind = Kind::AttractorChanged;
        dx3d::Entity entity, from, to;
        double epoch = 0.0;
        // Exact inertial event location. For a predicted maneuver, from/to
        // identify the same display reference body; origins are equal.
        dx3d::Vec3d position{};
        dx3d::Vec3d fromOrigin{}, toOrigin{};
    };
    struct PhysicsStepResult {
        double advanced = 0.0;
        bool limited = false;
        std::string error;
        std::vector<PhysicsEvent> events;
    };

    // An independent simulation session. Concrete models own their internal data.
    // clone() must deeply isolate state, epoch, diagnostics and solver caches.
    class PhysicsModel {
    public:
        virtual ~PhysicsModel() = default;
        virtual std::unique_ptr<PhysicsModel> clone() const = 0;
        virtual double epoch() const = 0;
        virtual bool bodyState(dx3d::Entity entity, PhysicsBodyState& state) const = 0;
        // Forward only. Epoch advances by result.advanced, including partial work.
        virtual PhysicsStepResult advance(double duration) = 0;
        // Instantaneous inertial velocity change; unsupported models reject it.
        virtual std::string applyImpulse(dx3d::Entity, const dx3d::Vec3d&) {
            return "This physics model does not support impulses.";
        }
    };
}
