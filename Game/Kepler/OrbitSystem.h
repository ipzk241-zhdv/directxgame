#pragma once
#include <DX3D/Game/Entity.h>
#include <Game/Kepler/OrbitData.h>
#include <Game/Kepler/KeplerPhysics.h>
#include <DX3D/Game/TransformSystem.h>
#include <vector>
#include <cassert>
#include <cmath>
#include <unordered_map>
#include <json.hpp>

namespace dx3d {

    class OrbitSystem {
    public:
        OrbitSystem() = default;
        ~OrbitSystem() = default;

        void assignOrbitToEntity(Entity e, const Simulator::OrbitData& data) {
            assert(!e.isNull() && "CRITICAL: Attempted to assign orbit to a Null Entity!");
            uint32_t entityIndex = e.getIndex();

            if (entityIndex >= m_sparse.size()) {
                m_sparse.resize(entityIndex + 1, INVALID_INDEX);
            }

            assert(m_sparse[entityIndex] == INVALID_INDEX && "Entity already has an Orbit assigned!");

            size_t denseIndex = m_denseData.size();
            m_sparse[entityIndex] = denseIndex;

            m_denseData.push_back(data);
            m_denseEntities.push_back(e);
            m_hierarchyDirty = true;
        }

        void removeOrbit(Entity e) {
            assert(hasOrbit(e) && "Entity does not have an Orbit!");

            uint32_t entityIndex = e.getIndex();
            size_t deletedDenseIndex = m_sparse[entityIndex];
            size_t lastDenseIndex = m_denseData.size() - 1;

            if (deletedDenseIndex != lastDenseIndex) {
                m_denseData[deletedDenseIndex] = std::move(m_denseData[lastDenseIndex]);

                Entity lastEntity = m_denseEntities[lastDenseIndex];
                m_denseEntities[deletedDenseIndex] = lastEntity;

                m_sparse[lastEntity.getIndex()] = deletedDenseIndex;
            }

            m_sparse[entityIndex] = INVALID_INDEX;
            m_denseData.pop_back();
            m_denseEntities.pop_back();
            m_hierarchyDirty = true;
        }

        Simulator::OrbitData& getOrbit(Entity e) {
            assert(!e.isNull() && "CRITICAL: Attempted to get orbit for a Null Entity!");
            assert(hasOrbit(e) && "Entity does not have an Orbit!");
            return m_denseData[m_sparse[e.getIndex()]];
        }

        const Simulator::OrbitData& getOrbit(Entity e) const {
            assert(!e.isNull() && "CRITICAL: Attempted to get orbit for a Null Entity!");
            assert(hasOrbit(e) && "Entity does not have an Orbit!");
            return m_denseData[m_sparse[e.getIndex()]];
        }

        bool hasOrbit(Entity e) const {
            uint32_t entityIndex = e.getIndex();
            return !e.isNull() && entityIndex < m_sparse.size() && m_sparse[entityIndex] != INVALID_INDEX
                && m_denseEntities[m_sparse[entityIndex]] == e;
        }

        struct WorldState {
            Vec3d position{};
            Vec3d velocity{};
        };

        // All orbital frames share world axes. Walk the entire parent chain,
        // including its velocities, without relying on potentially stale caches.
        bool getWorldState(Entity entity, WorldState& state, const TransformSystem& transforms) const {
            state = {};
            for (size_t depth = 0; !entity.isNull(); ++depth) {
                if (depth > m_denseData.size()) return false;
                if (!hasOrbit(entity)) {
                    if (!transforms.hasTransform(entity)) return false;
                    state.position = state.position + transforms.getWorld(entity).position;
                    return true; // Non-orbit roots are stationary in this model.
                }
                const auto& orbit = getOrbit(entity);
                state.position = state.position + orbit.positionRelativeToAttractor;
                state.velocity = state.velocity + orbit.velocityRelativeToAttractor;
                entity = orbit.ParentEntity;
            }
            return true;
        }

        bool canUseAttractor(Entity entity, Entity parent) const {
            Entity ancestor = parent;
            for (size_t depth = 0; !ancestor.isNull(); ++depth) {
                if (ancestor == entity || depth > m_denseData.size()) return false;
                if (!hasOrbit(ancestor)) break;
                ancestor = getOrbit(ancestor).ParentEntity;
            }
            return true;
        }

        // Commit only after validation; failed conversions leave the old orbit intact.
        bool changeAttractor(Entity entity, Entity parent, double parentMass,
            const TransformSystem& transforms) {
            if (!hasOrbit(entity) || !canUseAttractor(entity, parent)) return false;
            WorldState body, attractor;
            if (!getWorldState(entity, body, transforms)
                || !getWorldState(parent, attractor, transforms)) return false;
            auto candidate = getOrbit(entity);
            candidate.ParentEntity = parent;
            candidate.positionRelativeToAttractor = body.position - attractor.position;
            candidate.velocityRelativeToAttractor = body.velocity - attractor.velocity;
            candidate.absoluteWorldPosition = body.position;
            candidate.AttractorMass = parent.isNull() ? 0.0 : parentMass;
            const auto finite = [](const Vec3d& v) {
                return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
            };
            if (!finite(candidate.positionRelativeToAttractor) || !finite(candidate.velocityRelativeToAttractor)) return false;
            if (!parent.isNull()) {
                if (!(parentMass > 0.0) || !std::isfinite(parentMass)
                    || !(candidate.GravConst > 0.0) || !std::isfinite(candidate.GravConst)) return false;
                const double r = candidate.positionRelativeToAttractor.magnitude();
                if (!(r > 0.0)) return false;
                Simulator::Kepler::CalculateOrbitStateFromOrbitalVectors(candidate);
                // Radial/parabolic states are propagated directly from vectors.
                if (!std::isfinite(candidate.Eccentricity)
                    || !std::isfinite(candidate.MeanMotion) || !finite(candidate.SemiMajorAxisBasis)) return false;
            } else {
                candidate.MG = 0.0;
                candidate.SphereOfInfluenceRadius = 0.0;
            }
            candidate.elementsDirty = false;
            candidate.visualDirty = true;
            candidate.hierarchyDirty = true;
            getOrbit(entity) = candidate;
            m_hierarchyDirty = true;
            return true;
        }

        void markHierarchyDirty() { m_hierarchyDirty = true; }

        void setAttractorMassForChildren(Entity attractor, double mass) {
            for (auto& orbit : m_denseData) {
                if (orbit.ParentEntity == attractor) {
                    orbit.AttractorMass = mass;
                    orbit.elementsDirty = true;
                }
            }
        }

        void UpdateAll(double scaledDt, const TransformSystem* transforms = nullptr) {
            ResolveHierarchyIfNeeded();
            RebuildDirtyOrbits();
            AdvanceSimulation(scaledDt);
            ResolveAbsolutePositions(transforms);
            UpdateVisualState();
        }

        size_t getSparseIndex(Entity e) const {
            assert(hasOrbit(e) && "CRITICAL: Requested Sparse Index of Entity without an Orbit component!");
            return m_sparse[e.getIndex()];
        }

        template<typename Fn>
        void forEach(Fn&& fn) {
            for (size_t i = 0; i < m_denseEntities.size(); ++i) {
                fn(m_denseEntities[i], m_denseData[i]);
            }
        }

        template<typename Fn>
        void forEach(Fn&& fn) const {
            for (size_t i = 0; i < m_denseEntities.size(); ++i) {
                fn(m_denseEntities[i], m_denseData[i]);
            }
        }

        std::vector<Simulator::OrbitData>& getRawData() { return m_denseData; }
        const std::vector<Simulator::OrbitData>& getRawData() const { return m_denseData; }
        const std::vector<Entity>& getRawEntities() const { return m_denseEntities; }



        nlohmann::json saveToJson() const
        {
            nlohmann::json out = nlohmann::json::array();
            for (size_t i = 0; i < m_denseData.size(); ++i)
            {
                nlohmann::json entry;
                entry["entityId"] = m_denseEntities[i].id;
                entry["orbit"] = m_denseData[i];
                out.push_back(entry);
            }
            return out;
        }

        void loadFromJson(const nlohmann::json& j)
        {
            clear();
            if (!j.is_array())
            {
                return;
            }

            std::unordered_map<uint32_t, Entity> remap;
            std::unordered_map<int, Entity> orbitIndexToEntity;

            for (const auto& entry : j)
            {
                if (!entry.contains("entityId") || !entry.contains("orbit"))
                {
                    continue;
                }

                Entity e(entry.at("entityId").get<uint32_t>());
                Simulator::OrbitData data = entry.at("orbit").get<Simulator::OrbitData>();
                data.ParentEntity = Entity::Null;
                assignOrbitToEntity(e, data);
                remap[e.id] = e;

                const auto& orbitJson = entry.at("orbit");
                if (orbitJson.contains("index"))
                {
                    orbitIndexToEntity[orbitJson.at("index").get<int>()] = e;
                }
            }

            for (const auto& entry : j)
            {
                if (!entry.contains("entityId") || !entry.contains("orbit"))
                {
                    continue;
                }

                Entity child(entry.at("entityId").get<uint32_t>());
                if (!hasOrbit(child))
                {
                    continue;
                }

                const auto& orbitJson = entry.at("orbit");
                if (orbitJson.contains("ParentEntityId"))
                {
                    uint32_t parentId = orbitJson.at("ParentEntityId").get<uint32_t>();
                    auto it = remap.find(parentId);
                    getOrbit(child).ParentEntity = (it != remap.end()) ? it->second : Entity::Null;
                    continue;
                }


                if (orbitJson.contains("ParentOrbitIndex"))
                {
                    int parentOrbitIndex = orbitJson.at("ParentOrbitIndex").get<int>();
                    auto it = orbitIndexToEntity.find(parentOrbitIndex);
                    getOrbit(child).ParentEntity = (it != orbitIndexToEntity.end()) ? it->second : Entity::Null;
                }
            }

            m_hierarchyDirty = true;
        }

        void clear()
        {
            m_sparse.clear();
            m_denseData.clear();
            m_denseEntities.clear();
            m_parentDense.clear();
            m_updateOrder.clear();
            m_hierarchyDirty = true;
        }

    private:
        static constexpr size_t INVALID_INDEX = static_cast<size_t>(-1);

        void ResolveHierarchyIfNeeded()
        {
            if (!m_hierarchyDirty) {
                return;
            }

            m_parentDense.assign(m_denseData.size(), INVALID_INDEX);

            for (size_t i = 0; i < m_denseData.size(); ++i)
            {
                Entity parent = m_denseData[i].ParentEntity;
                if (parent != Entity::Null && hasOrbit(parent))
                {
                    m_parentDense[i] = getSparseIndex(parent);
                }
            }

            BuildTopologicalOrder();
            m_hierarchyDirty = false;
        }

        void BuildTopologicalOrder()
        {
            const size_t count = m_denseData.size();
            m_updateOrder.clear();
            m_updateOrder.reserve(count);

            std::vector<std::vector<size_t>> children(count);
            std::vector<size_t> indegree(count, 0);

            for (size_t i = 0; i < count; ++i)
            {
                size_t parent = m_parentDense[i];
                if (parent != INVALID_INDEX && parent < count)
                {
                    children[parent].push_back(i);
                    ++indegree[i];
                }
            }

            std::vector<size_t> frontier;
            frontier.reserve(count);
            for (size_t i = 0; i < count; ++i)
            {
                if (indegree[i] == 0)
                {
                    frontier.push_back(i);
                }
            }

            for (size_t idx = 0; idx < frontier.size(); ++idx)
            {
                size_t node = frontier[idx];
                m_updateOrder.push_back(node);
                for (size_t child : children[node])
                {
                    if (--indegree[child] == 0)
                    {
                        frontier.push_back(child);
                    }
                }
            }

            if (m_updateOrder.size() != count)
            {
                m_updateOrder.clear();
                for (size_t i = 0; i < count; ++i)
                {
                    m_updateOrder.push_back(i);
                }
            }
        }

        void RebuildDirtyOrbits()
        {
            for (size_t denseIndex : m_updateOrder)
            {
                auto& orbit = m_denseData[denseIndex];
                if (orbit.ParentEntity.isNull()) {
                    orbit.SphereOfInfluenceRadius = 0.0;
                    orbit.elementsDirty = false;
                    continue;
                }
                if (!orbit.elementsDirty)
                {
                    continue;
                }

                Simulator::Kepler::CalculateOrbitStateFromOrbitalVectors(orbit);
                orbit.elementsDirty = false;
                orbit.visualDirty = true;
            }
        }

        void AdvanceSimulation(double dt)
        {
            for (size_t denseIndex : m_updateOrder)
            {
                auto& orbit = m_denseData[denseIndex];
                if (orbit.isFrozen)
                {
                    continue;
                }

                if (orbit.ParentEntity.isNull()) {
                    orbit.positionRelativeToAttractor = orbit.positionRelativeToAttractor
                        + orbit.velocityRelativeToAttractor * dt;
                    continue;
                }
                const auto previous = orbit;
                if (orbit.vectorPropagation) {
                    if (!Simulator::Kepler::propagateUniversal(orbit.positionRelativeToAttractor,
                        orbit.velocityRelativeToAttractor, orbit.MG, dt)) orbit.isFrozen = true;
                    orbit.AttractorDistance = orbit.positionRelativeToAttractor.magnitude();
                    continue;
                }
                Simulator::Kepler::UpdateOrbitAnomaliesByTime(orbit, dt);

                const auto finite = [](const Vec3d& v) {
                    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
                };
                if (!finite(orbit.positionRelativeToAttractor) || !finite(orbit.velocityRelativeToAttractor))
                {
                    orbit = previous;
                    orbit.isFrozen = true;
                }
            }
        }

        void ResolveAbsolutePositions(const TransformSystem* transforms)
        {
            for (size_t denseIndex : m_updateOrder)
            {
                auto& orbit = m_denseData[denseIndex];
                size_t parentDense = m_parentDense[denseIndex];

                if (parentDense == INVALID_INDEX)
                {
                    orbit.absoluteWorldPosition = orbit.positionRelativeToAttractor;
                    if (transforms && !orbit.ParentEntity.isNull() && transforms->hasTransform(orbit.ParentEntity)) {
                        orbit.absoluteWorldPosition = transforms->getWorld(orbit.ParentEntity).position
                            + orbit.positionRelativeToAttractor;
                    }
                }
                else
                {
                    orbit.absoluteWorldPosition = m_denseData[parentDense].absoluteWorldPosition + orbit.positionRelativeToAttractor;
                }
            }
        }

        void UpdateVisualState()
        {
            for (auto& orbit : m_denseData)
            {
                if (!orbit.visualDirty)
                {
                    continue;
                }

                if (!orbit.freezeColor && !orbit.ParentEntity.isNull())
                {
                    double currentSpeed = orbit.velocityRelativeToAttractor.magnitude();
                    double referenceSpeed = std::sqrt(orbit.GravConst * orbit.AttractorMass /
                        (orbit.vectorPropagation ? orbit.AttractorDistance : orbit.SemiMajorAxis));
                    float speedRatio = static_cast<float>(currentSpeed / referenceSpeed);

                    orbit.orbitColor.x = speedRatio - 0.5f;
                    orbit.orbitColor.y = 1.0f - std::abs(speedRatio - 1.0f);
                    orbit.orbitColor.z = 1.5f - speedRatio;
                    orbit.orbitColor.w = 1.0f;
                }
            }
        }

        std::vector<size_t> m_sparse;
        std::vector<Simulator::OrbitData> m_denseData;
        std::vector<Entity> m_denseEntities;

        std::vector<size_t> m_parentDense;
        std::vector<size_t> m_updateOrder;
        bool m_hierarchyDirty = true;
    };

}
