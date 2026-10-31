#pragma once
#include <Game/Kepler/PatchedConicsPhysicsModel.h>

namespace Simulator {
    // Capture is deliberately read-only. Value-owned stores have no pointers back
    // to the live world. Transform-only roots retain their captured world position.
    class PatchedConicsSimulation final : public PhysicsModel {
    public:
        PatchedConicsSimulation(const dx3d::OrbitSystem& orbits,
            const dx3d::TransformSystem& transforms,
            const dx3d::ComponentStorage<dx3d::CelestialBodyComponent>& bodies,
            double epoch, size_t intervalBudget = 128)
            : m_orbits(orbits), m_transforms(transforms), m_bodies(bodies), m_epoch(epoch) {
            m_solver.maxSteps = intervalBudget;
        }

        std::unique_ptr<PhysicsModel> clone() const override {
            return std::make_unique<PatchedConicsSimulation>(*this);
        }
        double epoch() const override { return m_epoch; }
        bool bodyState(dx3d::Entity entity, PhysicsBodyState& state) const override {
            if (entity.isNull()) return false;
            // Validate full generation, including transform-only entities.
            const auto& entities = m_transforms.getRawEntities();
            if (!m_orbits.hasOrbit(entity)
                && std::find(entities.begin(), entities.end(), entity) == entities.end()) return false;
            dx3d::OrbitSystem::WorldState world;
            if (!m_orbits.getWorldState(entity, world, m_transforms)) return false;
            const auto finite = [](const dx3d::Vec3d& v) {
                return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
            };
            if (!finite(world.position) || !finite(world.velocity)) return false;
            state = {};
            state.entity = entity;
            state.position = world.position;
            state.velocity = world.velocity;
            if (m_orbits.hasOrbit(entity)) {
                const auto& orbit = m_orbits.getOrbit(entity);
                state.respondsToGravity = !orbit.isFrozen && !orbit.ParentEntity.isNull();
            }
            const auto& bodyEntities = m_bodies.getRawEntities();
            if (std::find(bodyEntities.begin(), bodyEntities.end(), entity) != bodyEntities.end()) {
                state.mass = m_bodies.get(entity).mass;
                state.providesGravity = m_bodies.get(entity).providesGravity;
            }
            return true;
        }
        PhysicsStepResult advance(double duration) override {
            if (!std::isfinite(m_epoch) || !std::isfinite(duration) || duration < 0.0
                || !std::isfinite(m_epoch + duration)
                || (duration > 0.0 && m_epoch + duration == m_epoch)) {
                PhysicsStepResult invalid;
                invalid.error = "Invalid simulation epoch or forward interval.";
                return invalid;
            }
            auto result = m_solver.advance(m_orbits, m_transforms, m_bodies, duration, m_epoch);
            m_epoch += result.advanced;
            return result;
        }
    private:
        dx3d::OrbitSystem m_orbits;
        dx3d::TransformSystem m_transforms;
        dx3d::ComponentStorage<dx3d::CelestialBodyComponent> m_bodies;
        PatchedConicsPhysicsModel m_solver;
        double m_epoch;
    };
}
