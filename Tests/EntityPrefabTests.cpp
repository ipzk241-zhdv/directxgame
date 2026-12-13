#include <Game/Editor/EntityPrefab.h>
#include <chrono>
#include <cassert>
#include <iostream>

int main()
{
    using namespace dx3d;
    namespace fs = std::filesystem;
    const auto sample = EntityPrefab::load("DX3D/Assets/Prefabs", "Ocean World.prefab.json");
    assert(sample.body && !sample.body->systemRoot);
    assert(sample.starLight.halfDistance == 4000);
    assert(fs::is_regular_file(fs::path("DX3D/Assets/Models") / sample.model));
    assert(fs::is_regular_file(fs::path("DX3D/Assets/Materials") / sample.material));
    for (const std::string name : {"Amber", "Cinder", "Verdant"}) {
        const auto world = EntityPrefab::load("DX3D/Assets/Prefabs", name + ".prefab.json");
        assert(world.body && world.body->radius == world.transform.getScale().x);
        assert(world.model == "planet.obj" && world.material == name + ".mat.json");
        assert(fs::is_regular_file(fs::path("DX3D/Assets/Models") / world.model));
        assert(fs::is_regular_file(fs::path("DX3D/Assets/Materials") / world.material));
    }

    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = fs::temp_directory_path() / ("dx3d-prefab-" + std::to_string(id));
    if (!fs::create_directory(dir)) return 1;

    EntityPrefab source;
    source.name = "Ocean World";
    source.model = "sphere.obj";
    source.tag = "planet";
    source.material = "Ocean.mat.json";
    source.transform.setPosition(100, 200, 300);
    source.transform.setScale(DirectX::XMFLOAT3{4, 5, 6});
    source.transform.setQuaternion(0, 0, 1, 0);
    source.castsShadow = false;
    source.starLight = {2.5f, 1234};
    source.body = CelestialBodyComponent{42, 6, false, true};
    source.save(dir);

    auto copy = EntityPrefab::load(dir, "Ocean World.prefab.json");
    assert(copy.name == source.name && copy.model == source.model && copy.tag == source.tag);
    assert(copy.material == source.material && !copy.castsShadow && copy.visible);
    assert(copy.starLight.intensity == 2.5f && copy.starLight.halfDistance == 1234);
    assert(copy.transform.getPosition().x == 0 && copy.transform.getScale().y == 5);
    assert(copy.transform.getQuaternion().z == 1);
    assert(copy.body && copy.body->mass == 42 && copy.body->radius == 6);
    assert(!copy.body->systemRoot && !copy.body->providesGravity);

    copy.body->mass = 1;
    try { copy.save(dir); assert(false); } catch (const std::runtime_error&) {}
    assert(EntityPrefab::load(dir, "Ocean World.prefab.json").body->mass == 42);
    copy.name = "../invalid";
    try { copy.save(dir); assert(false); } catch (const std::runtime_error&) {}
    copy.name = "Plain";
    copy.body.reset();
    copy.material.clear();
    copy.save(dir);
    const auto plain = EntityPrefab::load(dir, "Plain.prefab.json");
    assert(!plain.body && plain.material.empty());
    fs::remove(dir / "Ocean World.prefab.json");
    fs::remove(dir / "Plain.prefab.json");
    fs::remove(dir);
    std::cout << "Prefab round trip, independent instances, exclusions and invalid names passed.\n";
}
