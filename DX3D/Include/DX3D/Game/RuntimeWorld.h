#pragma once
#include <DX3D/Game/Registry.h>
#include <DX3D/Game/TransformSystem.h>
#include <DX3D/Game/RenderComponentSystem.h>
#include <DX3D/Game/VisibilitySystem.h>
#include <DX3D/Game/CoreComponents.h>
#include <DX3D/Game/ComponentStorage.h>
#include <Game/Kepler/OrbitSystem.h>
#include <functional>
#include <unordered_set>
#include <vector>

namespace dx3d {
    struct RuntimeWorld {
        Registry registry;
        TransformSystem transforms;
        RenderComponentSystem renderables;
        VisibilitySystem visibility;
        ComponentStorage<NameComponent> names;
        ComponentStorage<TagComponent> tags;
        ComponentStorage<ModelComponent> models;
        ComponentStorage<CelestialBodyComponent> celestialBodies;
        OrbitSystem orbitSystem;

        bool destroyEntity(Entity entity) {
            if (!registry.isValid(entity)) {
                return false;
            }

            std::vector<Entity> entitiesToDestroy;
            std::function<void(Entity)> collectTransformSubtree = [&](Entity current) {
                entitiesToDestroy.push_back(current);

                if (!transforms.hasTransform(current)) {
                    return;
                }

                Entity child = transforms.getHierarchy(current).firstChild;
                while (!child.isNull() && transforms.hasTransform(child)) {
                    const Entity nextSibling = transforms.getHierarchy(child).nextSibling;
                    collectTransformSubtree(child);
                    child = nextSibling;
                }
            };
            collectTransformSubtree(entity);

            std::unordered_set<uint32_t> destructionIds;
            destructionIds.reserve(entitiesToDestroy.size());
            for (Entity doomedEntity : entitiesToDestroy) {
                destructionIds.insert(doomedEntity.id);
            }

            orbitSystem.forEach([&](Entity orbitEntity, Simulator::OrbitData& orbit) {
                if (orbit.ParentEntity != Entity::Null
                    && destructionIds.contains(orbit.ParentEntity.id)
                    && !destructionIds.contains(orbitEntity.id)) {
                    // SOI/free-flight will decide the replacement attractor later.
                    orbit.ParentEntity = Entity::Null;
                    orbit.positionRelativeToAttractor = orbit.absoluteWorldPosition;
                    orbit.visualDirty = true;
                }
            });
            orbitSystem.markHierarchyDirty();

            // Children are removed before parents so TransformSystem can unlink safely.
            for (auto it = entitiesToDestroy.rbegin(); it != entitiesToDestroy.rend(); ++it) {
                const Entity doomedEntity = *it;

                if (orbitSystem.hasOrbit(doomedEntity)) orbitSystem.removeOrbit(doomedEntity);
                if (renderables.has(doomedEntity)) renderables.remove(doomedEntity);
                if (models.has(doomedEntity)) models.remove(doomedEntity);
                if (celestialBodies.has(doomedEntity)) celestialBodies.remove(doomedEntity);
                if (tags.has(doomedEntity)) tags.remove(doomedEntity);
                if (names.has(doomedEntity)) names.remove(doomedEntity);
                if (transforms.hasTransform(doomedEntity)) transforms.removeTransform(doomedEntity);

                registry.destroy(doomedEntity);
            }

            return true;
        }
    };
}
