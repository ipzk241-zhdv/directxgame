#pragma once

#include <limits>
#include <DirectXMath.h>
#include <DX3D/Game/Entity.h>
#include <DX3D/Game/RenderComponentSystem.h>
#include <DX3D/Game/TransformSystem.h>
#include <DX3D/Math/Vec3d.h>
#include <DX3D/Math/RenderSpace.h>

namespace dx3d {

    class EntityPicker {
    public:
        static Entity pickEntity(
            const TransformSystem& transforms,
            const RenderComponentSystem& renderables,
            const Vec3d& rayOrigin,
            const DirectX::XMVECTOR& rayDirection,
            const RenderSpace& space,
            double* outDistance = nullptr)
        {
            Entity pickedEntity = Entity::Null;
            float closestDistance = std::numeric_limits<float>::max();

            const Vec3d relativeRayOrigin = space.position(rayOrigin);
            const DirectX::XMVECTOR rayOriginFloat = relativeRayOrigin.toVector();

            for (Entity entity : renderables.getRawEntities()) {
                if (!transforms.hasTransform(entity)) {
                    continue;
                }

                const RenderComponent& renderable = renderables.get(entity);
                if (!renderable.model || !renderable.visible) {
                    continue;
                }

                const WorldTransform& world = transforms.getWorld(entity);
                const AABB bounds = renderable.model->boundingBox.transform(
                    space.modelMatrix(world.position, world.rotation, world.scale));
                float distance = 0.0f;

                if (bounds.intersectRay(rayOriginFloat, rayDirection, distance)
                    && distance >= 0.0f
                    && distance < closestDistance) {
                    closestDistance = distance;
                    pickedEntity = entity;
                }
            }

            if (!pickedEntity.isNull() && outDistance) {
                *outDistance = space.worldLength(closestDistance);
            }

            return pickedEntity;
        }
    };

}
