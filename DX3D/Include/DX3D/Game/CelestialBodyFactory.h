#pragma once

#include <DX3D/Game/SceneEntityFactory.h>
#include <DX3D/Game/ComponentStorage.h>
#include <DX3D/Game/CoreComponents.h>
#include <Game/Kepler/OrbitSystem.h>
#include <Game/Kepler/KeplerPhysics.h>

#include <cmath>
#include <memory>
#include <optional>
#include <string>

namespace dx3d {

    struct CelestialBodyDesc {
        std::string name = "Celestial Body";
        double mass = 1.0;
        double radius = 1.0;
        std::string modelName;
        std::shared_ptr<ModelGPU> model;
        Entity orbitParent = Entity::Null;
        double circularOrbitRadius = 0.0;
        double gravitationalConstant = 1.0;
    };

    // Creates physical bodies and, when requested, initializes a circular
    // patched-conic orbit. UI and scene tools use this factory; they do not
    // construct OrbitData themselves.
    class CelestialBodyFactory {
    public:
        CelestialBodyFactory(
            SceneEntityFactory& entities,
            TransformSystem& transforms,
            ComponentStorage<CelestialBodyComponent>& celestialBodies,
            OrbitSystem& orbitSystem)
            : m_entities(entities),
              m_transforms(transforms),
              m_celestialBodies(celestialBodies),
              m_orbitSystem(orbitSystem)
        {
        }

        std::optional<Simulator::OrbitData> buildCircularOrbit(const CelestialBodyDesc& desc) const {
            if (desc.orbitParent.isNull()
                || !m_celestialBodies.has(desc.orbitParent)
                || !m_celestialBodies.get(desc.orbitParent).providesGravity
                || desc.mass <= 0.0
                || desc.circularOrbitRadius <= 0.0
                || desc.gravitationalConstant <= 0.0) {
                return std::nullopt;
            }

            const double attractorMass = m_celestialBodies.get(desc.orbitParent).mass;
            if (attractorMass <= 0.0) {
                return std::nullopt;
            }

            Simulator::OrbitData orbit;
            orbit.ParentEntity = desc.orbitParent;
            orbit.AttractorMass = attractorMass;
            orbit.BodyMass = desc.mass;
            orbit.GravConst = desc.gravitationalConstant;
            orbit.positionRelativeToAttractor = Vec3d(desc.circularOrbitRadius, 0.0, 0.0);
            orbit.velocityRelativeToAttractor = Vec3d(
                0.0,
                0.0,
                std::sqrt((orbit.GravConst * attractorMass) / desc.circularOrbitRadius));
            orbit.absoluteWorldPosition = getAbsolutePosition(desc.orbitParent) + orbit.positionRelativeToAttractor;
            Simulator::Kepler::CalculateOrbitStateFromOrbitalVectors(orbit);
            return orbit;
        }

        Entity create(const CelestialBodyDesc& desc) {
            if (desc.name.empty() || desc.mass <= 0.0 || desc.radius <= 0.0) {
                return Entity::Null;
            }

            Transform transform;
            transform.setScale(DirectX::XMFLOAT3(
                static_cast<float>(desc.radius),
                static_cast<float>(desc.radius),
                static_cast<float>(desc.radius)));

            const auto orbit = buildCircularOrbit(desc);
            if (!desc.orbitParent.isNull() && !orbit.has_value()) {
                return Entity::Null;
            }
            if (orbit.has_value()) {
                transform.setPosition(orbit->absoluteWorldPosition);
            }

            const Entity entity = m_entities.createCelestialBody(
                desc.name,
                desc.mass,
                desc.radius,
                desc.modelName,
                desc.model,
                transform);

            if (!orbit.has_value()) {
                return entity;
            }

            m_orbitSystem.assignOrbitToEntity(entity, *orbit);
            return entity;
        }

    private:
        Vec3d getAbsolutePosition(Entity entity) const {
            if (m_orbitSystem.hasOrbit(entity)) {
                return m_orbitSystem.getOrbit(entity).absoluteWorldPosition;
            }
            return m_transforms.getWorld(entity).position;
        }

        SceneEntityFactory& m_entities;
        TransformSystem& m_transforms;
        ComponentStorage<CelestialBodyComponent>& m_celestialBodies;
        OrbitSystem& m_orbitSystem;
    };
}
