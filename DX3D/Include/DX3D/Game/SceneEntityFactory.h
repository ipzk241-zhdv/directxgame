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
            ComponentStorage<ModelComponent>& models)
            : m_registry(registry),
              m_transforms(transforms),
              m_renderables(renderables),
              m_names(names),
              m_tags(tags),
              m_models(models)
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
    };

}
