#include <Game/Kepler/PatchedConicsSimulation.h>
#include <cassert>
#include <iostream>

using namespace dx3d;
using namespace Simulator;
int main() {
    for (double speed : {0.5, 1.0, std::sqrt(2.0)*(1-1e-10), std::sqrt(2.0), std::sqrt(2.0)*(1+1e-10), 3.0}) {
        Vec3d r{1,0,0}, v{0,speed,0};
        const double energy = v.sqrMagnitude()/2-1/r.magnitude();
        const auto angular = Vec3d::Cross(r,v);
        auto fineR=r, fineV=v;
        assert(Kepler::propagateUniversal(r,v,1,2));
        for (int i=0;i<200;++i) assert(Kepler::propagateUniversal(fineR,fineV,1,0.01));
        assert((r-fineR).magnitude()<1e-9);
        assert((v-fineV).magnitude()<1e-9);
        assert(std::abs(v.sqrMagnitude()/2-1/r.magnitude()-energy)<1e-10);
        assert((Vec3d::Cross(r,v)-angular).magnitude()<1e-10);
    }
    // Barker's equation: q=1, mu=1, D=1 gives r=(0,2), t=4sqrt(2)/3.
    Vec3d parabola{1,0,0}, pv{0,std::sqrt(2.0),0};
    assert(Kepler::propagateUniversal(parabola,pv,1,4*std::sqrt(2.0)/3));
    assert((parabola-Vec3d(0,2,0)).magnitude()<1e-10);
    for (double speed : {-0.5,0.0,0.5}) {
        Vec3d r{1,0,0}, v{speed,0,0};
        const auto originalR=r, originalV=v;
        assert(!Kepler::propagateUniversal(r,v,1,10)); // no centre traversal
        assert((r-originalR).magnitude()==0 && (v-originalV).magnitude()==0);
        assert(Kepler::propagateUniversal(r,v,1,0.01));
        assert(r.y==0 && r.z==0 && v.x<speed);
    }
    // Exercise frame conversion and actual runtime dispatch, not just the helper.
    OrbitSystem orbits;
    TransformSystem transforms;
    ComponentStorage<CelestialBodyComponent> bodies;
    const Entity sun(0,0), ship(1,0);
    OrbitData root; root.isFrozen=true;
    orbits.assignOrbitToEntity(sun,root);
    bodies.add(sun,{1,0.1,true,true});
    OrbitData flight;
    flight.positionRelativeToAttractor={1,0,0};
    flight.velocityRelativeToAttractor={0,std::sqrt(2.0),0};
    orbits.assignOrbitToEntity(ship,flight);
    assert(orbits.changeAttractor(ship,sun,1,transforms));
    assert(orbits.getOrbit(ship).vectorPropagation);
    std::vector<Vec3d> points;
    Kepler::GetOrbitPoints(orbits.getOrbit(ship),points,151,{},10);
    assert(points.size()==151);
    for (const auto& point:points) assert(Kepler::finiteVector(point));
    assert((points[75]-Vec3d(1,0,0)).magnitude()<1e-10);
    PatchedConicsPhysicsModel solver;
    const auto result=solver.advance(orbits,transforms,bodies,4*std::sqrt(2.0)/3,0);
    assert(result.error.empty());
    assert((orbits.getOrbit(ship).positionRelativeToAttractor-Vec3d(0,2,0)).magnitude()<1e-10);
    assert(orbits.changeAttractor(ship,Entity::Null,0,transforms));
    auto& radial=orbits.getOrbit(ship);
    radial.positionRelativeToAttractor={1,0,0}; radial.velocityRelativeToAttractor={0,0,0};
    assert(orbits.changeAttractor(ship,sun,1,transforms));
    Kepler::GetOrbitPoints(orbits.getOrbit(ship),points,151,{},10);
    assert(points.empty());
    const auto initialRadial = orbits;
    // Manual radial motion needs neither Automatic travellers nor a root flag.
    bodies.get(sun).systemRoot=false;
    const auto manual=solver.advance(orbits,transforms,bodies,0.8,0);
    assert(manual.error.empty() && manual.advanced==0.8);
    auto fine = initialRadial;
    for(int i=0;i<80;++i) {
        const auto step=solver.advance(fine,transforms,bodies,0.01,i*0.01);
        assert(step.error.empty());
    }
    assert((fine.getOrbit(ship).positionRelativeToAttractor-orbits.getOrbit(ship).positionRelativeToAttractor).magnitude()<1e-9);
    orbits=initialRadial;
    solver.maxSteps=1;
    const auto limited=solver.advance(orbits,transforms,bodies,0.8,0);
    assert(limited.error.empty() && limited.limited && limited.advanced>0 && limited.advanced<0.8);
    solver.maxSteps=128;
    orbits=initialRadial;
    const auto impact=solver.advance(orbits,transforms,bodies,10,0);
    assert(impact.advanced<1.12); // cannot cross the finite-time centre singularity
    assert(!orbits.getOrbit(ship).isFrozen && orbits.getOrbit(ship).positionRelativeToAttractor.x>0);
    orbits=initialRadial;
    bodies.get(sun).systemRoot=true;
    orbits.getOrbit(ship).attractorPolicy=AttractorPolicy::Automatic;
    const auto automatic=solver.advance(orbits,transforms,bodies,0.1,0);
    assert(automatic.error.empty() && automatic.advanced>0);
    std::cout << "Universal propagation tests passed\n";
}
