#pragma once
#include <Game/Kepler/OrbitSystem.h>
#include <DX3D/Game/CoreComponents.h>
#include <DX3D/Game/ComponentStorage.h>
#include <cmath>
#include <string>

namespace Simulator {
    struct ManeuverNode {
        dx3d::Entity entity;
        double epoch = 0; // Absolute simulation time, not a delay from now.
        double prograde = 0;
        double normal = 0;
        double radialOut = 0;

        bool operator==(const ManeuverNode&) const = default;

        bool hasFiniteDeltaVelocity() const {
            return std::isfinite(prograde) && std::isfinite(normal) && std::isfinite(radialOut);
        }
    };

    // Structural validation only. Scheduling also checks time; the orbital
    // frame and target eligibility must be checked again at the burn epoch.
    inline bool validManeuver(const ManeuverNode& node) {
        return !node.entity.isNull() && std::isfinite(node.epoch) && node.hasFiniteDeltaVelocity();
    }

    // The viewport and the solver share the same axes at the node epoch.
    // Undefined axes stay zero so the viewport can omit their handles.
    struct ManeuverBasis {
        dx3d::Vec3d prograde, normal, radialOut;
    };

    inline ManeuverBasis maneuverBasis(const dx3d::OrbitSystem::WorldState& relative) {
        ManeuverBasis basis;
        const double speed = relative.velocity.magnitude();
        if (!(speed > 0)) return basis;
        basis.prograde = relative.velocity / speed;

        const auto angularMomentum = dx3d::Vec3d::Cross(relative.position, relative.velocity);
        const double radialThreshold = 1e-12 * relative.position.sqrMagnitude() * relative.velocity.sqrMagnitude();
        if (angularMomentum.sqrMagnitude() <= radialThreshold) return basis;

        basis.normal = angularMomentum / angularMomentum.magnitude();
        // Perpendicular to velocity, not necessarily parallel to position.
        basis.radialOut = dx3d::Vec3d::Cross(basis.prograde, basis.normal);
        return basis;
    }

    inline std::string maneuverDeltaVelocity(const ManeuverNode& node,
        const dx3d::OrbitSystem::WorldState& relative, dx3d::Vec3d& delta) {
        delta = {};
        if (!node.hasFiniteDeltaVelocity()) return "Maneuver velocity changes must be finite.";
        if (node.prograde == 0 && node.normal == 0 && node.radialOut == 0) return {};

        const auto basis = maneuverBasis(relative);
        if (basis.prograde.sqrMagnitude() == 0)
            return "Prograde direction is undefined at zero relative speed.";
        const bool needsPlane = node.normal != 0 || node.radialOut != 0;
        if (needsPlane && basis.normal.sqrMagnitude() == 0)
            return "Normal/radial directions are undefined for radial motion; use prograde only.";

        delta = basis.prograde * node.prograde + basis.normal * node.normal + basis.radialOut * node.radialOut;
        return Kepler::finiteVector(delta) ? std::string{} : "Invalid maneuver frame.";
    }

    inline std::string applyWorldImpulse(dx3d::OrbitSystem& orbits,
        const dx3d::TransformSystem& transforms,
        const dx3d::ComponentStorage<dx3d::CelestialBodyComponent>& bodies,
        dx3d::Entity entity, const dx3d::Vec3d& delta) {
        if (!orbits.hasOrbit(entity) || !Kepler::finiteVector(delta))
            return "Invalid impulse target or velocity.";

        const auto before = orbits.getOrbit(entity);
        const bool providesGravity = bodies.has(entity) && bodies.get(entity).providesGravity;
        if (before.isFrozen || before.ParentEntity.isNull() || providesGravity)
            return "Maneuvers require an unfrozen, non-gravity-source traveller with an attractor.";

        // Re-select the same attractor to rebuild orbital elements from the
        // new velocity. Restore the full previous orbit if conversion fails.
        orbits.getOrbit(entity).velocityRelativeToAttractor = before.velocityRelativeToAttractor + delta;
        if (!orbits.changeAttractor(entity, before.ParentEntity, before.AttractorMass, transforms)) {
            orbits.getOrbit(entity) = before;
            return "Impulse could not produce a valid state.";
        }
        return {};
    }
}
