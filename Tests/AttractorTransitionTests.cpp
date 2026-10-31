#include <Game/Kepler/OrbitSystem.h>
#include <cassert>
#include <iostream>

using namespace dx3d;
static void near(const Vec3d& a, const Vec3d& b) {
    assert((a - b).magnitude() < 1e-7);
}

int main() {
    for (double e : {1.000001, 2.0, 1000.0}) {
        for (double mean : {-1e8, -1000.0, -0.001, 0.0, 0.001, 1000.0, 1e8}) {
            const double h = Simulator::Kepler::SolveKeplersEquationHyperbolic(mean, e);
            assert(std::isfinite(h));
            assert(std::abs(e * std::sinh(h) - h - mean) < 1e-7 * std::max(1.0, std::abs(mean)));
        }
    }
    TransformSystem transforms;
    OrbitSystem system;
    const Entity sun(0, 0), planet(1, 0), ship(2, 0);
    Simulator::OrbitData root;
    root.positionRelativeToAttractor = {100, 0, 0};
    root.velocityRelativeToAttractor = {0, 0, 3};
    system.assignOrbitToEntity(sun, root);
    Simulator::OrbitData p;
    p.ParentEntity = sun;
    p.AttractorMass = 10000;
    p.positionRelativeToAttractor = {100, 0, 0};
    p.velocityRelativeToAttractor = {0, 0, 10};
    system.assignOrbitToEntity(planet, p);
    Simulator::OrbitData s;
    s.ParentEntity = planet;
    s.AttractorMass = 10;
    s.positionRelativeToAttractor = {10, 0, 0};
    s.velocityRelativeToAttractor = {0, 0, 1};
    system.assignOrbitToEntity(ship, s);
    OrbitSystem::WorldState before, after;
    assert(system.getWorldState(ship, before, transforms));
    near(before.position, {210, 0, 0});
    near(before.velocity, {0, 0, 14});
    assert(system.changeAttractor(ship, sun, 10000, transforms));
    assert(system.getWorldState(ship, after, transforms));
    near(before.position, after.position);
    near(before.velocity, after.velocity);
    system.UpdateAll(0, &transforms);
    assert(system.getWorldState(ship, after, transforms));
    near(before.position, after.position);
    near(before.velocity, after.velocity);
    assert(!system.changeAttractor(sun, ship, 1, transforms));
    assert(!system.canUseAttractor(ship, ship));
    assert(!system.canUseAttractor(sun, ship));
    assert(system.canUseAttractor(ship, planet));
    assert(!system.changeAttractor(ship, planet, -1, transforms));
    assert(system.changeAttractor(ship, planet, 10, transforms));
    system.UpdateAll(0, &transforms);
    assert(system.getWorldState(ship, after, transforms));
    near(before.position, after.position);
    near(before.velocity, after.velocity);
    assert(system.changeAttractor(ship, Entity::Null, 0, transforms));
    system.UpdateAll(2, &transforms);
    near(system.getOrbit(ship).absoluteWorldPosition, before.position + before.velocity * 2);
    assert(system.getOrbit(ship).SphereOfInfluenceRadius == 0);
    assert(!system.hasOrbit(Entity(2, 1)));
    // Escape trajectory: switching must also survive reconstruction for e > 1.
    auto& escape = system.getOrbit(ship);
    escape.positionRelativeToAttractor = {210, 0, 0};
    escape.velocityRelativeToAttractor = {0, 0, 103};
    assert(system.getWorldState(ship, before, transforms));
    assert(system.changeAttractor(ship, sun, 10000, transforms));
    assert(system.getOrbit(ship).Eccentricity > 1.0);
    system.UpdateAll(0, &transforms);
    assert(system.getWorldState(ship, after, transforms));
    near(before.position, after.position);
    near(before.velocity, after.velocity);
    assert(system.getOrbit(ship).SphereOfInfluenceRadius == 0);
    system.UpdateAll(100000, &transforms);
    assert(!system.getOrbit(ship).isFrozen);
    assert(std::isfinite(system.getOrbit(ship).absoluteWorldPosition.x));
    const nlohmann::json serialized = system.getOrbit(ship);
    const auto restored = serialized.get<Simulator::OrbitData>();
    assert(restored.attractorPolicy == Simulator::AttractorPolicy::Manual);
    std::cout << "Attractor transition tests passed\n";
}
