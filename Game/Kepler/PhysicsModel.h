#pragma once
#include <DX3D/Game/Entity.h>
#include <DX3D/Math/Vec3d.h>
#include <memory>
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
    };
    struct PhysicsEvent {
        enum class Kind { AttractorChanged };
        Kind kind = Kind::AttractorChanged;
        dx3d::Entity entity, from, to;
        double epoch = 0.0;
        // Exact inertial event location, captured by the solver at transition time.
        dx3d::Vec3d position{};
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
    };
}
