#include <DX3D/Game/EntityPicker.h>
#include <DX3D/Math/Frustrum.h>
#include <DX3D/Game/SceneSerializer.h>
#include <Game/Editor/SolarMap.h>
#include <Game/Kepler/OrbitVisualizer.h>
#include <Game/Kepler/TimeController.h>
#include <iostream>
#include <stdexcept>

using namespace dx3d;
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

static void checkCameraDepth(Camera& camera) {
    const auto& p = camera.getProjectionMatrix();
    const auto depth = [&](float z) { return (z * p._33 + p._43) / (z * p._34 + p._44); };
    CHECK(std::abs(depth(0.1f) - 1.f) < 1e-6f);
    CHECK(depth(100000.f) > depth(1e14f) && depth(1e14f) > 0);
    CHECK(depth(1) > depth(50000));
    CHECK(depth(50000) > depth(50001));
    CHECK(depth(50001) > 0);

    Frustum frustum;
    frustum.constructFromViewProj(camera.getViewMatrix(), p);
    const auto visible = [&](float z) {
        // Default camera looks along world -Z.
        return frustum.checkAABB({{-0.01f, -0.01f, -z}, {0.01f, 0.01f, -z}});
    };
    CHECK(!visible(-1) && !visible(0.09f) && visible(0.11f));
    CHECK(visible(100001) && visible(1e14f));
    camera.setPerspective(Camera::degToRad(90), 16.f / 9, 0.1f, 100000.f);
    frustum.constructFromViewProj(camera.getViewMatrix(), p);
    CHECK(visible(99999) && !visible(100001));
    camera.setScreenSize(1920, 1080);
}

int main() try {
    // Subtract before rounding; a centimetre must survive even at 1 AU.
    const RenderSpace space{{Simulator::SI::metresPerAU, 0, 0}, 1000000};
    const auto point = space.origin + Vec3d{0.01, 50, -30};
    CHECK(std::abs(space.position(point).x * 1e6 - 0.01) < 0.00002);
    CHECK((space.worldPosition(space.position(point)) - point).magnitude() < 0.00002);

    AssetManagerDesc desc{};
    desc.graphicsDevice = std::make_shared<GraphicsDevice>(GraphicsDeviceDesc{});
    desc.assetsRoot = "DX3D/Assets/Models";
    AssetManager assets(desc);
    RuntimeWorld w;
    Simulator::TimeController time;
    SceneSerializer io(w.registry, w.transforms, w.renderables, w.names, w.tags, w.models,
        w.celestialBodies, w.orbitSystem, time, assets);
    CHECK(io.Deserialize("Tests/Scenes/solar_system_si.json"));
    CHECK(time.IsPaused() && w.renderables.getRawEntities().size() == 4);
    const auto earth = SolarMap::initialTarget(w);
    CHECK(w.names.get(earth).name == "Earth");
    const auto center = w.transforms.getWorld(earth).position;
    CHECK(center.x == Simulator::SI::metresPerAU);
    Camera camera;
    camera.setScreenSize(1920, 1080);
    checkCameraDepth(camera);
    camera.setPosition(10, 20, 30);
    SolarMap map;
    for (const auto e : w.celestialBodies.getRawEntities()) {
        if (!w.celestialBodies.get(e).providesGravity) continue;
        map.follow(w, camera, e);
        w.visibility.update(w.transforms, w.renderables, camera);
        CHECK(w.visibility.getStarLights().size() == 1);
        const auto& star = w.visibility.getStarLights().front();
        CHECK(std::abs(star.settings.halfDistance / Simulator::SI::metresPerAU - 1.0) < 1e-6);
        Vec3d origin;
        DirectX::XMVECTOR direction;
        camera.screenPointToRay(960, 540, 1920, 1080, origin, direction);
        double hit = 0;
        CHECK(EntityPicker::pickEntity(w.transforms, w.renderables, origin, direction, camera.renderSpace(), &hit) == e);
        const double radius = w.celestialBodies.get(e).radius;
        CHECK(hit > 2 * radius && hit < 4 * radius);
        CHECK(std::abs(camera.renderSpace().length(radius) - 50) < 0.001);
        CHECK(w.transforms.getWorld(earth).position.x == center.x);
    }
    // Look past a 10 m prefab towards Earth from 10,000 km out.
    // At this zoom the old far plane was just 20 km away.
    Vec3d eye;
    DirectX::XMVECTOR ray;
    camera.screenPointToRay(960, 540, 1920, 1080, eye, ray);
    const Vec3d forward{DirectX::XMVectorGetX(ray), DirectX::XMVectorGetY(ray), DirectX::XMVectorGetZ(ray)};
    camera.focusMap(center - forward * 1e7, 10);
    w.visibility.update(w.transforms, w.renderables, camera);
    const auto expected = camera.renderSpace().position(center);
    bool earthVisible = false;
    for (const auto& proxy : w.visibility.getVisibleProxies())
        if (proxy.world._41 == expected.x && proxy.world._42 == expected.y && proxy.world._43 == expected.z)
            earthVisible = true;
    CHECK(earthVisible);

    const auto root = map.overview(w, camera);
    CHECK(w.celestialBodies.get(root).systemRoot);
    CHECK(camera.renderSpace().length(Simulator::SI::metresPerAU) < 100);
    const auto overviewOrigin = camera.getPosition();
    map.keepViewAfterDrop(earth);
    map.follow(w, camera, earth);
    CHECK((camera.getPosition() - overviewOrigin).magnitude() == 0);
    map.follow(w, camera, earth, true);
    CHECK(std::abs(camera.renderSpace().length(6371000) - 50) < 0.001);
    CHECK(camera.worldPerPixel(center, 1080) > 0);

    const auto mapPosition = camera.getPosition();
    const auto mapScale = camera.renderSpace().worldUnitsPerUnit;
    CHECK(map.enterFlight(w, camera, earth));
    const auto probe = map.flightTarget();
    CHECK(w.names.get(probe).name == "Probe");
    CHECK(camera.isFlight() && !camera.isMap() && camera.isOrbiting());
    CHECK(camera.renderSpace().worldUnitsPerUnit == 1);
    const auto craft = w.transforms.getWorld(probe).position;
    CHECK(std::abs(Vec3d::Distance(craft, camera.getPosition()) - 8) < 0.0001);
    CHECK(Vec3d::Distance(camera.getPosition(), center) > Vec3d::Distance(craft, center));
    w.visibility.update(w.transforms, w.renderables, camera);
    CHECK(w.visibility.getVisibleProxies().size() >= 2);
    auto moved = craft + Vec3d{7500, 0, 0};
    camera.setOrbitTarget(moved);
    CHECK(std::abs(Vec3d::Distance(moved, camera.getPosition()) - 8) < 0.0001);
    CHECK(map.returnFromFlight(w, camera) == earth);
    CHECK(camera.isMap() && camera.renderSpace().worldUnitsPerUnit == mapScale);
    CHECK(Vec3d::Distance(camera.getPosition(), mapPosition) < 0.0001);

    // A free map must not start following when flight ends.
    camera.setOrbitMode(false);
    CHECK(map.enterFlight(w, camera, probe));
    CHECK(map.returnFromFlight(w, camera) == probe);
    CHECK(!camera.isOrbiting() && camera.isMap());
    CHECK(Vec3d::Distance(camera.getPosition(), mapPosition) < 0.0001);
    CHECK(map.enterFlight(w, camera, probe));

    using Simulator::OrbitVisualizer;
    CHECK(OrbitVisualizer::mapSegments(10) == 64);
    CHECK(OrbitVisualizer::mapSegments(10000) > OrbitVisualizer::mapSegments(100));
    CHECK(OrbitVisualizer::mapSegments(1e12) == OrbitVisualizer::maxMapSegments);
    for (double pixels : {50., 500., 5000., 50000., 500000.}) {
        const int n = OrbitVisualizer::mapSegments(pixels);
        CHECK(pixels * (1 - std::cos(std::numbers::pi / n)) <= 0.5);
    }
    camera.leaveMap();
    CHECK(!camera.isFlight() && !camera.isMap() && camera.renderSpace().worldUnitsPerUnit == 1 && !camera.isOrbiting());
    CHECK((camera.getPosition() - Vec3d{10,20,30}).magnitude() == 0);
    std::cout << "F9 scene, precision, picking, lighting, flight and camera restoration passed.\n";
} catch (const std::exception& error) {
    std::cerr << "Render space test failed: " << error.what() << '\n';
    return 1;
}
