#pragma once
#include <DX3D/Graphics/Resources/Light.h>
#include <json.hpp>
#include <algorithm>

namespace dx3d
{
    inline void saveStarLight(nlohmann::json& object, const StarLightSettings& light)
    {
        const StarLightSettings defaults;
        if (light.intensity == defaults.intensity && light.halfDistance == defaults.halfDistance) return;
        object["starLight"] = {{"intensity", light.intensity}, {"halfDistance", light.halfDistance}};
    }

    inline StarLightSettings loadStarLight(const nlohmann::json& object)
    {
        StarLightSettings light;
        const auto it = object.find("starLight");
        if (it == object.end() || !it->is_object()) return light;
        auto read = [&](const char* key, float& field, float minValue, float maxValue) {
            const auto value = it->find(key);
            if (value != it->end() && value->is_number())
                field = std::clamp(value->get<float>(), minValue, maxValue);
        };
        read("intensity", light.intensity, 0.0f, 50.0f);
        read("halfDistance", light.halfDistance, 0.01f, StarLightSettings::maxHalfDistance);
        return light;
    }
}
