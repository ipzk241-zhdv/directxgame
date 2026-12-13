#include <DX3D/Game/RuntimeWorld.h>
#include <DX3D/Game/CelestialBodyFactory.h>
#include <DX3D/Game/SceneSerializer.h>
#include <Game/Kepler/PatchedConicsSimulation.h>
#include <Game/Kepler/TimeController.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace dx3d;
using namespace Simulator;
namespace fs = std::filesystem;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

namespace {
    // Circular, coplanar test cases, not historical ephemerides. Masses chosen
    // from JPL DE440 GM / CODATA G: https://ssd.jpl.nasa.gov/astro_par.html
    struct System {
        RuntimeWorld world;
        SceneEntityFactory entities{world.registry, world.transforms, world.renderables,
            world.names, world.tags, world.models, world.celestialBodies};
        CelestialBodyFactory factory{entities, world.transforms, world.celestialBodies, world.orbitSystem};
        Entity sun, earth, moon, probe;

        Entity circular(const char* name, Entity parent, double distance, double mass, double radius) {
            CelestialBodyDesc desc;
            desc.name = name;
            desc.mass = mass;
            desc.radius = radius;
            desc.orbitParent = parent;
            desc.circularOrbitRadius = distance;
            auto body = factory.create(desc);
            CHECK(!body.isNull());
            return body;
        }

        System() {
            world.orbitSystem.resetScene(UnitSystem::SI);
            sun = circular("Sun", Entity::Null, 0, 1.988409871316534e30, 695700000);
            world.celestialBodies.get(sun).systemRoot = true;
            world.transforms.updateWorldTransforms();
            earth = circular("Earth", sun, SI::metresPerAU, 5.972168399787245e24, 6371000);
            moon = circular("Moon", earth, 384400000, 7.3458e22, 1737400);
            probe = circular("Probe", earth, 6771000, 1000, 1);
            world.celestialBodies.get(probe).providesGravity = false;
            world.transforms.updateWorldTransforms();
            world.orbitSystem.refreshState(world.transforms);
        }
    };

    void circularOrbits() {
        System s;
        auto& w = s.world;
        CHECK(SI::days(86400) == 1);
        CHECK(SI::metresPerKilometre == 1000);
        const auto& earth = w.orbitSystem.getOrbit(s.earth);
        CHECK(std::abs(earth.SphereOfInfluenceRadius - 924646789.2) < 1);
        // At 60 Hz Earth advances by only ~3e-9 radians. Resolving that
        // angle matters for the radial component of its velocity.
        PatchedConicsSimulation frame(w.orbitSystem, w.transforms, w.celestialBodies, 0);
        CHECK(frame.advance(1.0 / 60).error.empty());
        const double vx = frame.orbitState(s.earth).velocityRelativeToAttractor.x;
        std::cout << "Earth first frame vx: " << vx << " m/s\n";
        CHECK(std::abs(vx + 0.0000988347) < 1e-9);

        auto checkOrbit = [&](Entity e, double speed, double period) {
            const auto& orbit = w.orbitSystem.getOrbit(e);
            CHECK(std::abs(orbit.velocityRelativeToAttractor.magnitude() - speed) < 1e-5);
            CHECK(std::abs(orbit.Period - period) < 1e-4);
            PatchedConicsSimulation simulation(w.orbitSystem, w.transforms, w.celestialBodies, 0);
            for (int step = 0; step < 4; ++step) {
                auto result = simulation.advance(orbit.Period / 4);
                CHECK(result.error.empty() && !result.limited);
                if (step == 0) {
                    const auto& quarter = simulation.orbitState(e);
                    CHECK(std::abs(quarter.positionRelativeToAttractor.z - orbit.AttractorDistance) < 0.001);
                }
            }
            const auto& end = simulation.orbitState(e);
            CHECK((end.positionRelativeToAttractor - orbit.positionRelativeToAttractor).magnitude() < 0.001);
            CHECK((end.velocityRelativeToAttractor - orbit.velocityRelativeToAttractor).magnitude() < 1e-5);
            std::cout << w.names.get(e).name << ": " << std::fixed << orbit.Period << " s, " << speed << " m/s\n";
        };
        checkOrbit(s.earth, 29784.691834, 31558196.015473);
        checkOrbit(s.moon, 1018.303403, 2371843.623348);
        checkOrbit(s.probe, 7672.598588, 5544.855140);
    }

    void sphereExit() {
        System s;
        auto& w = s.world;
        auto& orbits = w.orbitSystem;
        auto& probe = orbits.getOrbit(s.probe);
        const double soi = orbits.getOrbit(s.earth).SphereOfInfluenceRadius;
        probe.positionRelativeToAttractor = {soi - 1000000, 0, 0};
        probe.velocityRelativeToAttractor = {5000, 0, 1000};
        probe.elementsDirty = true;
        orbits.refreshState(w.transforms);
        PatchedConicsSimulation manual(orbits, w.transforms, w.celestialBodies, 0);
        probe.attractorPolicy = AttractorPolicy::Automatic;
        PatchedConicsSimulation automatic(orbits, w.transforms, w.celestialBodies, 0, 4096);
        const auto step = automatic.advance(240);
        CHECK(step.error.empty() && !step.limited && step.events.size() == 1);
        const auto& exit = step.events.front();
        CHECK(exit.from == s.earth && exit.to == s.sun && exit.epoch > 199 && exit.epoch < 201);
        CHECK(std::abs((exit.position - exit.fromOrigin).magnitude() - soi) < 200);
        CHECK(manual.advance(exit.epoch).error.empty());
        PhysicsBodyState before;
        CHECK(manual.bodyState(s.probe, before));
        CHECK((before.position - exit.position).magnitude() < 0.01);
        CHECK(orbits.changeAttractor(s.probe, s.sun, w.celestialBodies.get(s.sun).mass, w.transforms));
        const auto& converted = orbits.getOrbit(s.probe);
        const auto& earth = orbits.getOrbit(s.earth);
        CHECK(std::abs(converted.velocityRelativeToAttractor.z - earth.velocityRelativeToAttractor.z - 1000) < 1e-6);
        CHECK(std::abs(converted.positionRelativeToAttractor.x - SI::metresPerAU - soi + 1000000) < 0.001);
        std::cout << "Earth SOI exit: " << exit.epoch << " s\n";
    }

    void sceneRoundTrip() {
        System s;
        auto& w = s.world;
        TimeController time;
        time.Epoch = 12345678.125;
        time.SetTimeWarpByIndex(2);
        AssetManagerDesc desc{};
        desc.graphicsDevice = std::make_shared<GraphicsDevice>(GraphicsDeviceDesc{});
        desc.assetsRoot = "DX3D/Assets/Models";
        AssetManager assets(desc);
        SceneSerializer io(w.registry, w.transforms, w.renderables, w.names, w.tags, w.models,
            w.celestialBodies, w.orbitSystem, time, assets);
        const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto dir = fs::path("Intermediate") / ("si-test-" + std::to_string(id));
        CHECK(fs::create_directory(dir));
        const auto path = (dir / "scene.json").string();
        w.orbitSystem.UpdateAll(1.0 / 60, &w.transforms);
        const auto saved = w.orbitSystem.getOrbit(s.probe);
        const auto expected = saved.absoluteWorldPosition;
        CHECK(io.Serialize(path));
        w.orbitSystem.UpdateAll(1.0 / 60, &w.transforms);
        const auto nextEarth = w.orbitSystem.getOrbit(s.earth).absoluteWorldPosition;
        auto json = nlohmann::json::parse(std::ifstream(path));
        CHECK(json.at("version") == 4 && json.at("simulation").at("unitSystem") == "SI");
        auto& orbit = json["runtime"]["entities"][1]["orbit"];
        CHECK(!orbit.contains("gravConst") && !orbit.contains("period"));
        orbit["gravConst"] = 1;
        orbit["period"] = 123;
        std::ofstream(path) << json;
        CHECK(io.Deserialize("Tests/Scenes/soi_encounter.json"));
        CHECK(w.orbitSystem.units() == UnitSystem::Legacy);
        CHECK(io.Deserialize(path));
        CHECK(w.orbitSystem.units() == UnitSystem::SI && time.Epoch == 12345678.125);
        int count = 0;
        w.orbitSystem.forEach([&](Entity entity, const OrbitData& data) {
            ++count;
            CHECK(data.GravConst == SI::gravitationalConstant);
            CHECK(data.Period > 5000);
            if (w.names.get(entity).name == "Probe") {
                CHECK((w.transforms.getWorld(entity).position - expected).magnitude() < 0.001);
                CHECK((data.velocityRelativeToAttractor - saved.velocityRelativeToAttractor).magnitude() < 1e-9);
            }
        });
        CHECK(count == 3);
        w.orbitSystem.UpdateAll(1.0 / 60, &w.transforms);
        w.orbitSystem.forEach([&](Entity e, const OrbitData& state) {
            if (w.names.get(e).name == "Earth")
                CHECK((state.absoluteWorldPosition - nextEarth).magnitude() < 0.001);
        });
        json["simulation"]["unitSystem"] = "unknown";
        std::ofstream(path) << json;
        CHECK(!io.Deserialize(path));
        json["simulation"]["unitSystem"] = "SI";
        orbit["parentFileId"] = 999;
        std::ofstream(path) << json;
        CHECK(!io.Deserialize(path));
        CHECK(w.orbitSystem.getRawEntities().size() == 3 && time.Epoch == 12345678.125);
        CHECK(io.Deserialize("default_scene.json"));
        CHECK(w.orbitSystem.units() == UnitSystem::Legacy);
        CHECK(io.Serialize(path));
        CHECK(nlohmann::json::parse(std::ifstream(path)).at("version") == 3);
        fs::remove(path);
        fs::remove(dir);
    }
}

int main() try {
    circularOrbits();
    sphereExit();
    sceneRoundTrip();
    std::cout << "SI tests passed\n";
} catch (const std::exception& error) {
    std::cerr << "SI test failed: " << error.what() << '\n';
    return 1;
}
