#include <Game/Editor/EntityPrefab.h>
#include <DX3D/Game/StarLightJson.h>
#include <json.hpp>
#include <fstream>
#include <cmath>

namespace dx3d
{
    using nlohmann::json;
    namespace fs = std::filesystem;

    namespace
    {
        fs::path utf8Path(const std::string& name)
        {
            return fs::path(std::u8string(name.begin(), name.end()));
        }

        void validate(const EntityPrefab& prefab)
        {
            if (prefab.name.empty() || prefab.name.size() > 80 ||
                prefab.name.find_first_of("\\/:*?\"<>|") != std::string::npos ||
                prefab.name.find_first_not_of(" .") == std::string::npos ||
                prefab.name.find_first_of("\r\n\t") != std::string::npos)
                throw std::runtime_error("Choose a short, valid prefab name.");
            if (!prefab.model.ends_with(".obj") || fs::path(prefab.model).filename() != prefab.model)
                throw std::runtime_error("A model from the Models folder is required.");
            if (!prefab.material.empty() && (!prefab.material.ends_with(".mat.json") ||
                fs::path(prefab.material).filename() != prefab.material))
                throw std::runtime_error("Invalid material filename.");
            const auto s = prefab.transform.getScale();
            const auto q = prefab.transform.getQuaternion();
            const float norm = q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w;
            if (!std::isfinite(s.x) || !std::isfinite(s.y) || !std::isfinite(s.z) ||
                !std::isfinite(norm) || std::abs(norm - 1.0f) > 0.001f)
                throw std::runtime_error("Invalid prefab scale or rotation.");
            if (prefab.body && (!(prefab.body->radius > 0) || !(prefab.body->mass > 0) ||
                !std::isfinite(prefab.body->radius) || !std::isfinite(prefab.body->mass)))
                throw std::runtime_error("Body mass and radius must be positive.");
        }
    }

    void EntityPrefab::save(const fs::path& directory) const
    {
        validate(*this);
        const auto scale = transform.getScale();
        const auto q = transform.getQuaternion();
        json data = {
            {"name", name}, {"model", model}, {"tag", tag},
            {"scale", {scale.x, scale.y, scale.z}}, {"rotation", {q.x, q.y, q.z, q.w}},
            {"visible", visible}, {"castsShadow", castsShadow}
        };
        if (!material.empty()) data["material"] = material;
        saveStarLight(data, starLight);
        if (body) data["body"] = {
            {"mass", body->mass}, {"radius", body->radius}, {"providesGravity", body->providesGravity}
        };

        fs::create_directories(directory);
        const auto path = directory / utf8Path(name + ".prefab.json");
        if (fs::exists(path)) throw std::runtime_error("That prefab already exists. Choose a new name.");
        std::ofstream file(path);
        file.exceptions(std::ios::failbit | std::ios::badbit);
        file << data.dump(4) << '\n';
        file.close();
    }

    EntityPrefab EntityPrefab::load(const fs::path& directory, const std::string& file)
    {
        const auto filename = utf8Path(file);
        if (!file.ends_with(".prefab.json") || filename.filename() != filename)
            throw std::runtime_error("Invalid prefab filename.");
        std::ifstream stream(directory / filename);
        const auto data = json::parse(stream);
        EntityPrefab prefab;
        prefab.name = data.at("name").get<std::string>();
        prefab.model = data.at("model").get<std::string>();
        prefab.tag = data.value("tag", "");
        prefab.material = data.value("material", "");
        prefab.visible = data.value("visible", true);
        prefab.castsShadow = data.value("castsShadow", true);
        prefab.starLight = loadStarLight(data);
        const auto& scale = data.at("scale");
        prefab.transform.setScale(DirectX::XMFLOAT3{scale.at(0), scale.at(1), scale.at(2)});
        const auto& q = data.at("rotation");
        prefab.transform.setQuaternion(q.at(0), q.at(1), q.at(2), q.at(3));
        if (data.contains("body"))
        {
            const auto& body = data.at("body");
            prefab.body = CelestialBodyComponent{body.at("mass"), body.at("radius"),
                body.value("providesGravity", true), false};
        }
        validate(prefab);
        return prefab;
    }
}
