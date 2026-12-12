#pragma once
#include <Game/Kepler/OrbitData.h>
#include <json.hpp>
#include <unordered_map>

namespace dx3d::scene_orbit {
    using Orbit = Simulator::OrbitData;

    // V3 scene keys are distinct from OrbitData's standalone JSON format.
    // Keep the plain fields in one table so load and save cannot drift apart.
    struct ScalarField { const char* key; double Orbit::*member; };
    struct VectorField { const char* key; Vec3d Orbit::*member; };

    inline constexpr ScalarField scalars[] = {
        {"attractorMass", &Orbit::AttractorMass},
        {"bodyMass", &Orbit::BodyMass},
        {"gravConst", &Orbit::GravConst},
        {"mg", &Orbit::MG},
        {"semiMajorAxis", &Orbit::SemiMajorAxis},
        {"semiMinorAxis", &Orbit::SemiMinorAxis},
        {"eccentricity", &Orbit::Eccentricity},
        {"focalParameter", &Orbit::FocalParameter},
        {"period", &Orbit::Period},
        {"meanMotion", &Orbit::MeanMotion},
        {"trueAnomaly", &Orbit::TrueAnomaly},
        {"meanAnomalyEpoch", &Orbit::MeanAnomaly},
        {"eccentricAnomaly", &Orbit::EccentricAnomaly},
        {"periapsisDistance", &Orbit::PeriapsisDistance},
        {"apoapsisDistance", &Orbit::ApoapsisDistance},
        {"attractorDistance", &Orbit::AttractorDistance},
        {"orbitCompressionRatio", &Orbit::OrbitCompressionRatio},
        {"orbitNormalDotEclipticNormal", &Orbit::OrbitNormalDotEclipticNormal}
    };

    inline constexpr VectorField vectors[] = {
        {"centerPoint", &Orbit::CenterPoint},
        {"orbitNormal", &Orbit::OrbitNormal},
        {"semiMajorAxisBasis", &Orbit::SemiMajorAxisBasis},
        {"semiMinorAxisBasis", &Orbit::SemiMinorAxisBasis},
        {"periapsis", &Orbit::Periapsis},
        {"apoapsis", &Orbit::Apoapsis},
        {"positionRelativeToAttractor", &Orbit::positionRelativeToAttractor},
        {"absoluteWorldPosition", &Orbit::absoluteWorldPosition},
        {"orbitalVelocity", &Orbit::velocityRelativeToAttractor}
    };

    inline nlohmann::json encode(const Orbit& orbit, const std::unordered_map<uint32_t, uint32_t>& sceneIds) {
        const auto& color = orbit.orbitColor;
        nlohmann::json result = {
            {"parentFileId", orbit.ParentEntity.isNull() ? UINT32_MAX : sceneIds.at(orbit.ParentEntity.id)},
            {"isFrozen", orbit.isFrozen},
            {"automaticAttractor", orbit.attractorPolicy == Simulator::AttractorPolicy::Automatic},
            {"freezeColor", orbit.freezeColor},
            {"orbitColor", {color.x, color.y, color.z, color.w}}
        };
        for (const auto& field : scalars) result[field.key] = orbit.*field.member;
        for (const auto& field : vectors) {
            const auto& value = orbit.*field.member;
            result[field.key] = {value.x, value.y, value.z};
        }
        return result;
    }

    // Infinite orbital quantities (e.g. an escape's period) serialize as null.
    inline double component(const nlohmann::json& array, size_t index, double fallback) {
        if (!array.is_array() || index >= array.size() || !array[index].is_number()) return fallback;
        return array[index].get<double>();
    }

    inline Orbit decode(const nlohmann::json& json, const std::unordered_map<uint32_t, Entity>& entities) {
        Orbit orbit;
        for (const auto& field : scalars) {
            const auto value = json.find(field.key);
            orbit.*field.member = value != json.end() && value->is_number() ? value->get<double>() : 0.0;
        }
        for (const auto& field : vectors) {
            const auto v = json.find(field.key);
            orbit.*field.member = v == json.end() ? Vec3d{} :
                Vec3d{component(*v, 0, 0), component(*v, 1, 0), component(*v, 2, 0)};
        }

        orbit.isFrozen = json.value("isFrozen", false);
        orbit.attractorPolicy = json.value("automaticAttractor", false)
            ? Simulator::AttractorPolicy::Automatic : Simulator::AttractorPolicy::Manual;
        orbit.freezeColor = json.value("freezeColor", false);
        if (json.contains("orbitColor") && json["orbitColor"].is_array()) {
            const auto& color = json["orbitColor"];
            auto channel = [&](size_t i) { return static_cast<float>(component(color, i, 1)); };
            orbit.orbitColor = {channel(0), channel(1), channel(2), channel(3)};
        }
        const auto parentId = json.value("parentFileId", UINT32_MAX);
        const auto parent = entities.find(parentId);
        orbit.ParentEntity = parentId != UINT32_MAX && parent != entities.end() ? parent->second : Entity::Null;
        orbit.visualDirty = true;
        return orbit;
    }
}
