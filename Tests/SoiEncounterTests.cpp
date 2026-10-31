#include <Game/Kepler/PatchedConicsPhysicsModel.h>
#include <Game/Kepler/TimeController.h>
#include <Game/Kepler/PatchedConicsSimulation.h>
#include <Game/Kepler/TrajectoryPredictor.h>
#include <Game/Kepler/TrajectoryGeometry.h>
#include <cassert>
#include <iostream>

using namespace dx3d;
using namespace Simulator;
// A non-conic model proves the predictor does not require an orbital parent,
// orbital elements, transforms or SOI-specific advancement methods.
class LinearSimulation : public PhysicsModel {
public:
    double time = 10;
    std::unique_ptr<PhysicsModel> clone() const override { return std::make_unique<LinearSimulation>(*this); }
    double epoch() const override { return time; }
    bool bodyState(Entity e, PhysicsBodyState& state) const override {
        if (e != Entity(0,0)) return false;
        state = {};
        state.entity = e;
        state.position = {2*time,0,0};
        state.velocity = {2,0,0};
        return true;
    }
    PhysicsStepResult advance(double dt) override {
        PhysicsStepResult result;
        result.advanced = dt;
        time += dt;
        return result;
    }
};
struct Fixture {
    OrbitSystem orbits;
    TransformSystem transforms;
    ComponentStorage<CelestialBodyComponent> bodies;
    PatchedConicsPhysicsModel physics;
    Entity sun{0,0}, planet{1,0}, ship{2,0};
    Fixture() {
        OrbitData root;
        root.isFrozen = true;
        orbits.assignOrbitToEntity(sun, root);
        bodies.add(sun, {10000, 1, true, true});
        OrbitData p;
        p.ParentEntity = sun;
        p.BodyMass = 10;
        p.AttractorMass = 10000;
        p.positionRelativeToAttractor = {100,0,0};
        p.velocityRelativeToAttractor = {0,0,10};
        orbits.assignOrbitToEntity(planet, p);
        bodies.add(planet, {10,1,true,false});
        OrbitData s;
        s.ParentEntity = sun;
        s.AttractorMass = 10000;
        s.positionRelativeToAttractor = {80,0,3};
        s.velocityRelativeToAttractor = {40,0,10};
        s.attractorPolicy = AttractorPolicy::Automatic;
        orbits.assignOrbitToEntity(ship, s);
        bodies.add(ship, {0.001,0.1,false,false});
    }
    void run(double total, double frame) {
        double epoch = 0;
        for (int i = 0; epoch < total && i < 10000; ++i) {
            auto result = physics.advance(orbits, transforms, bodies, std::min(frame,total-epoch),epoch);
            if (!result.error.empty()) std::cerr << result.error << '\n';
            assert(result.error.empty());
            assert(result.advanced > 0);
            epoch += result.advanced;
        }
        assert(std::abs(epoch-total) < 1e-9);
    }
};

int main() {
    class CurvedSimulation final : public LinearSimulation {
    public:
        std::unique_ptr<PhysicsModel> clone() const override { return std::make_unique<CurvedSimulation>(*this); }
        bool bodyState(Entity e,PhysicsBodyState& state) const override {
            if(!LinearSimulation::bodyState(e,state)) return false;
            const double t=time-10;
            state.position={t,t*t,0}; state.velocity={1,2*t,0}; return true;
        }
    } curved;
    PredictionRequest adaptive;
    adaptive.entity=Entity(0,0); adaptive.duration=2; adaptive.sampleInterval=1;
    adaptive.curveTolerance=0.5;
    const auto coarse=predictTrajectory(curved,adaptive);
    adaptive.curveTolerance=0.001;
    const auto refined=predictTrajectory(curved,adaptive);
    assert(coarse.complete && refined.complete && refined.error.empty());
    assert(refined.samples.size()>coarse.samples.size());
    assert(curved.epoch()==10);
    for(size_t i=1;i<refined.samples.size();++i) {
        const auto& a=refined.samples[i-1]; const auto& b=refined.samples[i];
        const double t=(a.epoch+b.epoch)*0.5-10;
        assert((Vec3d(t,t*t,0)-(a.position+b.position)*0.5).magnitude()<=adaptive.curveTolerance);
    }
    LinearSimulation straight;
    const auto straightPath=predictTrajectory(straight,adaptive);
    assert(straightPath.complete && straightPath.samples.size()==5 && straightPath.advanceCalls==4);
    adaptive.maxAdvanceCalls=1;
    const auto interrupted=predictTrajectory(curved,adaptive);
    assert(!interrupted.complete && interrupted.samples.size()==1 && interrupted.events.empty());
    assert(interrupted.advanceCalls==1 && interrupted.error.empty());
    adaptive.maxAdvanceCalls=256; adaptive.maxSamples=2;
    assert(predictTrajectory(curved,adaptive).samples.size()==1);
    adaptive.curveTolerance=-1;
    assert(!predictTrajectory(curved,adaptive).error.empty());
    LinearSimulation linear;
    PredictionRequest linearRequest;
    linearRequest.entity = Entity(0,0);
    linearRequest.duration = 2;
    const auto linearPrediction = predictTrajectory(linear, linearRequest);
    assert(linearPrediction.complete && linearPrediction.error.empty());
    assert(std::abs(linearPrediction.samples.back().position.x - 24) < 1e-12);
    assert(linear.epoch() == 10);
    Fixture predictionFixture;
    const auto original = predictionFixture.orbits.saveToJson();
    PatchedConicsSimulation snapshot(predictionFixture.orbits, predictionFixture.transforms,
        predictionFixture.bodies, 0);
    PredictionRequest request;
    request.entity = predictionFixture.ship;
    request.duration = 2;
    request.sampleInterval = 0.01;
    const auto prediction = predictTrajectory(snapshot, request);
    assert(prediction.error.empty() && prediction.complete);
    assert(prediction.events.size() == 2);
    auto adaptiveEncounter=request;
    adaptiveEncounter.curveTolerance=0.01; adaptiveEncounter.maxAdvanceCalls=1024;
    const auto refinedEncounter=predictTrajectory(snapshot,adaptiveEncounter);
    assert(refinedEncounter.complete && refinedEncounter.error.empty() && refinedEncounter.events.size()==2);
    for(size_t i=0;i<2;++i) {
        assert(std::abs(refinedEncounter.events[i].epoch-prediction.events[i].epoch)<1e-5);
        assert((refinedEncounter.events[i].position-prediction.events[i].position).magnitude()<1e-4);
    }
    const auto geometry = buildTrajectoryGeometry(prediction, predictionFixture.ship);
    assert(geometry.markers.size()==2);
    for(size_t i=0;i<2;++i) {
        assert((geometry.markers[i].position-prediction.events[i].position).magnitude()==0);
        assert(geometry.markers[i].from==prediction.events[i].from);
        assert(geometry.markers[i].to==prediction.events[i].to);
        auto checkpoint=snapshot.clone();
        for(int step=0; checkpoint->epoch()<prediction.events[i].epoch && step<256; ++step) {
            const auto progress=checkpoint->advance(prediction.events[i].epoch-checkpoint->epoch());
            assert(progress.error.empty() && progress.advanced>0);
        }
        PhysicsBodyState atEvent;
        assert(checkpoint->bodyState(predictionFixture.ship,atEvent));
        assert((atEvent.position-prediction.events[i].position).magnitude()<1e-5);
    }
    // Two transitions between samples must yield three continuous colored edges.
    TrajectoryPrediction sparse;
    sparse.samples={{0,{0,0,0},{}},{3,{3,0,0},{}}};
    sparse.events={
        {PhysicsEvent::Kind::AttractorChanged,predictionFixture.ship,{}, {},1,{1,1,0}},
        {PhysicsEvent::Kind::AttractorChanged,predictionFixture.planet,{}, {},1.5,{100,100,0}},
        {PhysicsEvent::Kind::AttractorChanged,predictionFixture.ship,{}, {},2,{2,1,0}}};
    const auto split=buildTrajectoryGeometry(sparse,predictionFixture.ship);
    assert(split.edges.size()==3 && split.markers.size()==2);
    for(size_t i=0;i<3;++i) assert(split.edges[i].segment==i);
    assert((split.edges[0].to-split.edges[1].from).magnitude()==0);
    assert((split.edges[1].to-split.edges[2].from).magnitude()==0);
    sparse.samples={{1,{1,1,0},{}},{2,{2,1,0},{}}};
    const auto endpoints=buildTrajectoryGeometry(sparse,predictionFixture.ship);
    assert(endpoints.edges.size()==1 && endpoints.edges[0].segment==1 && endpoints.markers.size()==2);
    sparse.samples.clear();
    assert(buildTrajectoryGeometry(sparse,predictionFixture.ship).edges.empty());
    assert(snapshot.epoch() == 0);
    assert(predictionFixture.orbits.saveToJson() == original);
    assert(predictionFixture.physics.recentTransitions.empty());
    predictionFixture.run(2, 0.01);
    OrbitSystem::WorldState predictedLive;
    assert(predictionFixture.orbits.getWorldState(predictionFixture.ship, predictedLive, predictionFixture.transforms));
    assert((predictedLive.position - prediction.samples.back().position).magnitude() < 1e-8);
    assert((predictedLive.velocity - prediction.samples.back().velocity).magnitude() < 1e-8);
    for (size_t i = 0; i < prediction.events.size(); ++i) {
        assert(prediction.events[i].to == predictionFixture.physics.recentTransitions[i].to);
        assert(std::abs(prediction.events[i].epoch - predictionFixture.physics.recentTransitions[i].epoch) < 1e-10);
    }
    // Both clone and source survive mutations to the original live world.
    predictionFixture.orbits.clear();
    predictionFixture.bodies.clear();
    const auto repeated = predictTrajectory(snapshot, request);
    assert(repeated.complete && repeated.samples.back().position.x == prediction.samples.back().position.x);
    request.maxAdvanceCalls = 1;
    const auto partial = predictTrajectory(snapshot, request);
    assert(!partial.complete && partial.error.empty() && partial.samples.size() == 2);
    request.maxSamples = 1;
    assert(predictTrajectory(snapshot, request).samples.size() == 1);
    request.entity = Entity(2, 1); // reused index, wrong generation
    assert(!predictTrajectory(snapshot, request).error.empty());
    request.entity = predictionFixture.ship;
    request.duration = -1;
    assert(!predictTrajectory(snapshot, request).error.empty());
    assert(!snapshot.advance(-1).error.empty() && snapshot.epoch() == 0);
    PhysicsBodyState capturedShip;
    assert(snapshot.bodyState(predictionFixture.ship, capturedShip));
    assert(capturedShip.respondsToGravity && !capturedShip.providesGravity);
    request.duration = 0;
    assert(predictTrajectory(snapshot, request).complete);

    Fixture large;
    large.run(2,2);
    assert(large.physics.recentTransitions.size() == 2);
    assert(large.physics.recentTransitions[0].to == large.planet);
    assert(large.physics.recentTransitions[1].to == large.sun);
    assert(large.orbits.getOrbit(large.planet).ParentEntity == large.sun);
    Fixture fineSteps;
    fineSteps.run(2,0.01);
    assert(fineSteps.physics.recentTransitions.size() == 2);
    for (int i = 0; i < 2; ++i)
        assert(std::abs(large.physics.recentTransitions[i].epoch - fineSteps.physics.recentTransitions[i].epoch) < 1e-5);
    OrbitSystem::WorldState a,b;
    large.orbits.getWorldState(large.ship,a,large.transforms);
    fineSteps.orbits.getWorldState(fineSteps.ship,b,fineSteps.transforms);
    assert((a.position-b.position).magnitude() < 1e-4);
    assert((a.velocity-b.velocity).magnitude() < 1e-4);

    Fixture manual;
    manual.orbits.getOrbit(manual.ship).attractorPolicy = AttractorPolicy::Manual;
    manual.run(2,2);
    assert(manual.physics.recentTransitions.empty());
    Fixture limited;
    limited.physics.maxSteps = 1;
    auto result = limited.physics.advance(limited.orbits,limited.transforms,limited.bodies,1000,0);
    assert(result.limited && result.advanced > 0 && result.advanced < 1000);
    Fixture missing;
    missing.bodies.get(missing.sun).systemRoot = false;
    result = missing.physics.advance(missing.orbits,missing.transforms,missing.bodies,2,0);
    assert(!result.error.empty() && result.advanced == 0);

    Fixture nested;
    const Entity moon(3,0);
    OrbitData moonOrbit;
    moonOrbit.ParentEntity = nested.planet;
    moonOrbit.AttractorMass = 10;
    moonOrbit.BodyMass = 0.01;
    moonOrbit.positionRelativeToAttractor = {2,0,0};
    moonOrbit.velocityRelativeToAttractor = {0,0,std::sqrt(5.0)};
    nested.orbits.assignOrbitToEntity(moon, moonOrbit);
    nested.bodies.add(moon, {0.01,0.01,true,false});
    auto& nestedShip = nested.orbits.getOrbit(nested.ship);
    nestedShip.positionRelativeToAttractor = {102,0.05,0};
    nestedShip.velocityRelativeToAttractor = {0.5,0,10+std::sqrt(5.0)};
    result = nested.physics.advance(nested.orbits,nested.transforms,nested.bodies,1e-6,0);
    assert(result.error.empty());
    assert(nested.orbits.getOrbit(nested.ship).ParentEntity == moon);

    Fixture overlap;
    const Entity twin(3,0);
    overlap.orbits.assignOrbitToEntity(twin, overlap.orbits.getOrbit(overlap.planet));
    overlap.bodies.add(twin, {10,1,true,false});
    auto& overlapShip = overlap.orbits.getOrbit(overlap.ship);
    overlapShip.positionRelativeToAttractor = {100,0,3};
    overlapShip.velocityRelativeToAttractor = {1,0,10};
    result = overlap.physics.advance(overlap.orbits,overlap.transforms,overlap.bodies,1e-6,0);
    assert(result.error.empty());
    assert(overlap.orbits.getOrbit(overlap.ship).ParentEntity == overlap.planet); // stable ID tie
    assert(overlap.orbits.changeAttractor(overlap.ship,twin,10,overlap.transforms));
    result = overlap.physics.advance(overlap.orbits,overlap.transforms,overlap.bodies,1e-6,1e-6);
    assert(result.error.empty());
    assert(overlap.orbits.getOrbit(overlap.ship).ParentEntity == twin); // retain eligible sibling

    Fixture disabled;
    disabled.bodies.get(disabled.planet).providesGravity = false;
    disabled.run(2,2);
    assert(disabled.physics.recentTransitions.empty());
    const nlohmann::json savedOrbit = large.orbits.getOrbit(large.ship);
    auto restoredOrbit = savedOrbit.get<OrbitData>();
    assert(restoredOrbit.attractorPolicy == AttractorPolicy::Automatic);
    assert(restoredOrbit.ParentEntity == large.sun);
    assert((restoredOrbit.velocityRelativeToAttractor - large.orbits.getOrbit(large.ship).velocityRelativeToAttractor).magnitude() < 1e-12);
    TimeController time;
    time.Epoch = 42;
    time.Update(1);
    assert(time.Epoch == 42); // Only completed physics steps advance epoch.
    time.StopTimeWarp();
    assert(time.GetCurrentWarpScale() == 1);
    std::cout << "SOI and prediction tests passed (encounters, isolation, live agreement, generic solver, budgets, validation, orbit JSON, time)\n";
}
