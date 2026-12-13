#pragma once

#include <memory>
#include <string>
#include <DX3D/Game/Registry.h>
#include <DX3D/Game/TransformSystem.h>
#include <DX3D/Game/RenderComponentSystem.h>
#include <DX3D/Game/ComponentStorage.h>
#include <DX3D/Game/CoreComponents.h>

namespace dx3d {

    class SceneEntityFactory {
    public:
        SceneEntityFactory(
            Registry& registry,
            TransformSystem& transforms,
            RenderComponentSystem& renderables,
            ComponentStorage<NameComponent>& names,
            ComponentStorage<TagComponent>& tags,
            ComponentStorage<ModelComponent>& models,
            ComponentStorage<CelestialBodyComponent>& celestialBodies)
            : m_registry(registry),
              m_transforms(transforms),
              m_renderables(renderables),
              m_names(names),
              m_tags(tags),
              m_models(models),
              m_celestialBodies(celestialBodies)
        {
        }

        Entity createEntity(const std::string& name, const Transform& transform = Transform{}, const std::string& tag = "")
        {
            const Entity entity = m_registry.create();
            m_transforms.assignTransform(entity, transform);
            m_names.add(entity, NameComponent{ name });
            m_tags.add(entity, TagComponent{ tag });
            return entity;
        }

        std::string modelName(Entity entity) const
        {
            return m_models.has(entity) ? m_models.get(entity).modelName : "";
        }

        Entity createCelestialBody(
            const std::string& name,
            double mass,
            double radius,
            const std::string& modelName = "",
            const std::shared_ptr<ModelGPU>& model = nullptr,
            const Transform& transform = Transform{},
            const std::string& tag = "")
        {
            const Entity entity = createRenderableEntity(name, modelName, model, transform, tag);
            m_celestialBodies.add(entity, CelestialBodyComponent{ mass, radius });
            return entity;
        }

        Entity createRenderableEntity(
            const std::string& name,
            const std::string& modelName,
            const std::shared_ptr<ModelGPU>& model,
            const Transform& transform = Transform{},
            const std::string& tag = "")
        {
            const Entity entity = createEntity(name, transform, tag);
            m_models.add(entity, ModelComponent{ modelName, model });

            if (model) {
                RenderComponent renderable;
                renderable.model = model.get();
                m_renderables.add(entity, renderable);
            }

            return entity;
        }

    private:
        Registry& m_registry;
        TransformSystem& m_transforms;
        RenderComponentSystem& m_renderables;
        ComponentStorage<NameComponent>& m_names;
        ComponentStorage<TagComponent>& m_tags;
        ComponentStorage<ModelComponent>& m_models;
        ComponentStorage<CelestialBodyComponent>& m_celestialBodies;
    };

}
