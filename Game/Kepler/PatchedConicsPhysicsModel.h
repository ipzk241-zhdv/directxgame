#pragma once
#include <Game/Kepler/PhysicsModel.h>
#include <Game/Kepler/OrbitSystem.h>
#include <DX3D/Game/CoreComponents.h>
#include <DX3D/Game/ComponentStorage.h>
#include <limits>

namespace Simulator {
    // ECS-facing kernel shared by live simulation and isolated sessions.
    class PatchedConicsPhysicsModel final {
        using Entity = dx3d::Entity;
        using State = dx3d::OrbitSystem::WorldState;
        struct Source {
            Entity entity;
            double mass, radius, speed;
            int depth;
            State state;
        };
    public:
        struct Transition { Entity entity, from, to; double epoch; };
        std::vector<Transition> recentTransitions;
        size_t maxSteps = 128;

        PhysicsStepResult advance(dx3d::OrbitSystem& orbits,
            const dx3d::TransformSystem& transforms,
            const dx3d::ComponentStorage<dx3d::CelestialBodyComponent>& bodies,
            double duration, double epoch) {
            PhysicsStepResult result;
            if (!std::isfinite(duration) || duration < 0.0) {
                result.error = "Simulation requires a finite forward time interval.";
                return result;
            }
            orbits.UpdateAll(0.0, &transforms);
            std::vector<Entity> travellers;
            orbits.forEach([&](Entity e, const OrbitData& orbit) {
                if (orbit.attractorPolicy == AttractorPolicy::Automatic && !orbit.isFrozen) travellers.push_back(e);
            });
            if (duration == 0.0) return result;
            if (travellers.empty()) {
                const auto before = orbits;
                orbits.UpdateAll(duration, &transforms);
                for (size_t i = 0; i < before.getRawData().size(); ++i) {
                    if (!before.getRawData()[i].isFrozen && orbits.getRawData()[i].isFrozen) {
                        orbits = before;
                        result.error = "Orbit propagation failed; last valid state retained.";
                        return result;
                    }
                }
                result.advanced = duration;
                return result;
            }
            Entity root;
            for (Entity e : bodies.getRawEntities()) {
                const auto& body = bodies.get(e);
                if (!body.systemRoot) continue;
                if (!root.isNull() || !body.providesGravity || !(body.mass > 0.0) || !std::isfinite(body.mass)
                    || (orbits.hasOrbit(e) && !orbits.getOrbit(e).ParentEntity.isNull())) {
                    result.error = "Choose exactly one parentless, positive-mass gravity source as system root.";
                    return result;
                }
                root = e;
            }
            if (root.isNull()) {
                result.error = "Automatic switching needs a designated system root (select the Sun in the Inspector).";
                return result;
            }
            for (Entity e : travellers) {
                if (bodies.has(e) && bodies.get(e).providesGravity) {
                    result.error = "Automatic travellers must have Eligible gravity source disabled.";
                    return result;
                }
            }

            for (size_t step = 0; step < maxSteps && result.advanced < duration; ++step) {
                const auto sources = collectSources(orbits, transforms, bodies, root);
                if (std::none_of(sources.begin(), sources.end(), [&](const Source& s) { return s.entity == root; })) {
                    result.error = "System root has no valid world state."; return result;
                }
                // Reconcile initial placement or editor changes before advancing.
                for (Entity e : travellers) {
                    State state;
                    if (!orbits.getWorldState(e, state, transforms)) {
                        result.error = "Invalid traveller hierarchy."; return result;
                    }
                    const Entity desired = select(orbits, e, state.position, sources, root);
                    if (desired != orbits.getOrbit(e).ParentEntity) {
                        if (!switchTo(orbits, transforms, bodies, e, desired, epoch + result.advanced, result)) {
                            result.error = "SOI conversion rejected an unsupported or invalid orbit. Simulation paused.";
                            return result;
                        }
                    }
                }
                double dt = duration - result.advanced;
                // Radial motion has no finite global periapsis-speed bound.
                // Keep each local interval within its validated radius bound.
                for (const auto& orbit : orbits.getRawData()) {
                    if (!orbit.isFrozen && !orbit.ParentEntity.isNull() && orbit.radialTrajectory) {
                        const double speed = std::sqrt(orbit.velocityRelativeToAttractor.sqrMagnitude()
                            + 2*orbit.MG/orbit.AttractorDistance);
                        dt = std::min(dt, 0.49*orbit.AttractorDistance/speed);
                    }
                }
                for (Entity e : travellers) {
                    State state;
                    orbits.getWorldState(e, state, transforms);
                    const double speed = speedBound(orbits, e);
                    for (const auto& source : sources) {
                        if (source.entity == root || !orbits.canUseAttractor(e, source.entity)) continue;
                        const double distance = (state.position - source.state.position).magnitude();
                        const double relativeSpeed = speed + source.speed;
                        if (!(relativeSpeed > 0.0)) continue;
                        // A global conic speed bound prevents jumping across a
                        // sphere between endpoints. A tiny tolerance band lets
                        // us cross the boundary instead of approaching forever.
                        const double tolerance = std::max(1e-8, source.radius * 1e-7);
                        const double clearance = std::abs(distance - source.radius);
                        dt = std::min(dt, std::max(clearance * 0.8, tolerance * 4) / relativeSpeed);
                    }
                }
                if (!std::isfinite(dt) || dt <= 0 || result.advanced + dt == result.advanced) {
                    result.error = "SOI stepping reached numerical precision limits."; return result;
                }
                const auto before = orbits.getRawData();
                auto sample = [&](double t) {
                    orbits.getRawData() = before;
                    orbits.UpdateAll(t, &transforms);
                };
                auto changed = [&]() {
                    const auto predicted = collectSources(orbits, transforms, bodies, root);
                    for (Entity e : travellers) {
                        State state;
                        if (!orbits.getWorldState(e, state, transforms)) return true;
                        if (select(orbits, e, state.position, predicted, root) != orbits.getOrbit(e).ParentEntity) return true;
                    }
                    return false;
                };
                sample(dt);
                bool failed = false;
                for (size_t i = 0; i < before.size(); ++i) {
                    if (!before[i].isFrozen && orbits.getRawData()[i].isFrozen) failed = true;
                }
                if (failed) {
                    sample(0);
                    result.error = "Orbit propagation failed; last valid state retained.";
                    return result;
                }
                if (changed()) {
                    double low = 0.0, high = dt;
                    for (int iteration = 0; iteration < 40; ++iteration) {
                        const double mid = low + (high - low) * 0.5;
                        sample(mid);
                        if (changed()) high = mid; else low = mid;
                    }
                    dt = high;
                    sample(dt);
                    // Conversion happens at this event time, even when it is
                    // exactly the end of the requested interval.
                    const auto atEvent = collectSources(orbits, transforms, bodies, root);
                    for (Entity e : travellers) {
                        State state;
                        orbits.getWorldState(e, state, transforms);
                        const Entity desired = select(orbits, e, state.position, atEvent, root);
                        if (desired != orbits.getOrbit(e).ParentEntity
                            && !switchTo(orbits, transforms, bodies, e, desired, epoch + result.advanced + dt, result)) {
                            result.advanced += dt;
                            result.error = "SOI conversion rejected an unsupported orbit at the boundary.";
                            return result;
                        }
                    }
                }
                result.advanced += dt;
            }
            result.limited = result.advanced < duration;
            return result;
        }

    private:
        static double speedBound(const dx3d::OrbitSystem& orbits, Entity e) {
            double speed = 0;
            for (size_t depth = 0; !e.isNull() && orbits.hasOrbit(e); ++depth) {
                if (depth > orbits.getRawData().size()) return std::numeric_limits<double>::infinity();
                const auto& orbit = orbits.getOrbit(e);
                if (!orbit.isFrozen) {
                    if (orbit.ParentEntity.isNull()) speed += orbit.velocityRelativeToAttractor.magnitude();
                    else if (orbit.radialTrajectory)
                        speed += std::sqrt(orbit.velocityRelativeToAttractor.sqrMagnitude() + 2*orbit.MG/orbit.AttractorDistance);
                    else if (orbit.FocalParameter > 0.0)
                        speed += std::sqrt(orbit.MG / orbit.FocalParameter) * (1.0 + orbit.Eccentricity);
                    else return std::numeric_limits<double>::infinity();
                }
                e = orbit.ParentEntity;
            }
            return speed;
        }

        static std::vector<Source> collectSources(const dx3d::OrbitSystem& orbits,
            const dx3d::TransformSystem& transforms,
            const dx3d::ComponentStorage<dx3d::CelestialBodyComponent>& bodies, Entity root) {
            std::vector<Source> sources;
            for (Entity e : bodies.getRawEntities()) {
                const auto& body = bodies.get(e);
                if (!body.providesGravity || !(body.mass > 0.0) || !std::isfinite(body.mass)) continue;
                State state;
                if (!orbits.getWorldState(e, state, transforms)) continue;
                if (e == root) { sources.push_back({e, body.mass, 0, speedBound(orbits, e), 0, state}); continue; }
                if (!orbits.hasOrbit(e)) continue;
                const auto& orbit = orbits.getOrbit(e);
                if (orbit.attractorPolicy != AttractorPolicy::Manual || !(orbit.SphereOfInfluenceRadius > 0)
                    || !std::isfinite(orbit.SphereOfInfluenceRadius)) continue;
                Entity ancestor = e;
                int depth = 0;
                while (ancestor != root && orbits.hasOrbit(ancestor) && depth <= static_cast<int>(orbits.getRawData().size())) {
                    ancestor = orbits.getOrbit(ancestor).ParentEntity;
                    ++depth;
                }
                if (ancestor == root) sources.push_back({e, body.mass, orbit.SphereOfInfluenceRadius,
                    speedBound(orbits, e), depth, state});
            }
            return sources;
        }

        static Entity select(const dx3d::OrbitSystem& orbits, Entity e, const dx3d::Vec3d& position,
            const std::vector<Source>& sources, Entity root) {
            Entity best = root;
            int depth = 0;
            double ratio = std::numeric_limits<double>::infinity();
            const Entity current = orbits.getOrbit(e).ParentEntity;
            for (const auto& source : sources) {
                if (source.entity == root || !orbits.canUseAttractor(e, source.entity)) continue;
                const double r = (position - source.state.position).magnitude() / source.radius;
                // A numerical deadband retains the current frame at the surface.
                if (r > (source.entity == current ? 1.0 + 1e-7 : 1.0 - 1e-7)) continue;
                if (source.depth > depth || (source.depth == depth &&
                    (source.entity == current || (best != current &&
                    (r < ratio || (r == ratio && source.entity.id < best.id)))))) {
                    best = source.entity; depth = source.depth; ratio = r;
                }
            }
            return best;
        }

        bool switchTo(dx3d::OrbitSystem& orbits, const dx3d::TransformSystem& transforms,
            const dx3d::ComponentStorage<dx3d::CelestialBodyComponent>& bodies,
            Entity entity, Entity parent, double epoch, PhysicsStepResult& result) {
            const Entity previous = orbits.getOrbit(entity).ParentEntity;
            if (!bodies.has(parent) || !orbits.changeAttractor(entity, parent, bodies.get(parent).mass, transforms)) return false;
            recentTransitions.push_back({entity, previous, parent, epoch});
            result.events.push_back({PhysicsEvent::Kind::AttractorChanged, entity, previous, parent, epoch});
            if (recentTransitions.size() > 32) recentTransitions.erase(recentTransitions.begin());
            return true;
        }
    };
}
