#include <Game/Kepler/PatchedConicsPhysicsModel.h>
#include <Game/Kepler/TimeController.h>
#include <Game/Kepler/PatchedConicsSimulation.h>
#include <Game/Kepler/TrajectoryPredictor.h>
#include <Game/Kepler/TrajectoryGeometry.h>
#include <Game/Kepler/ManeuverPreview.h>
#include <Game/Kepler/ManeuverExecution.h>
#include <Game/Kepler/PredictionJob.h>
#include <Game/Kepler/PredictionSession.h>
#include <Game/Editor/ManeuverDraft.h>
#include <DX3D/Game/SceneOrbitJson.h>
#include <Game/Kepler/ManeuverPlan.h>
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

static void testSceneOrbitMapping() {
    const Entity original(3, 2), restored(7, 4);
    OrbitData orbit;
    orbit.ParentEntity = original;
    orbit.attractorPolicy = AttractorPolicy::Automatic;
    orbit.MeanAnomaly = 1.25;
    orbit.velocityRelativeToAttractor = {2, -3, 4};
    orbit.Period = std::numeric_limits<double>::infinity();
    orbit.orbitColor = {0.25f, 0.5f, 0.75f, 1};
    const auto json = nlohmann::json::parse(scene_orbit::encode(orbit, {{original.id, 42}}).dump());
    assert(json.size() == 32 && json.at("parentFileId") == 42);
    assert(json.at("period").is_null() && json.at("meanAnomalyEpoch") == 1.25);
    assert(json.at("orbitalVelocity").at(1) == -3);
    const auto copy = scene_orbit::decode(json, {{42, restored}});
    assert(copy.ParentEntity == restored && copy.Period == 0 && copy.MeanAnomaly == 1.25);
    assert(copy.attractorPolicy == AttractorPolicy::Automatic && copy.orbitColor.z == 0.75f);
    assert((copy.velocityRelativeToAttractor - orbit.velocityRelativeToAttractor).sqrMagnitude() == 0);
    assert(scene_orbit::decode(json, {}).ParentEntity.isNull());
    assert(scene_orbit::encode(OrbitData{}, {}).at("parentFileId") == UINT32_MAX);
}

static void testManeuverDraft() {
    Fixture scene;
    ManeuverPlan plan;
    ManeuverDraft draft;
    draft.setTarget(scene.ship, 3);
    draft.newDraft(3, plan);
    assert(draft.previewEnabled && draft.node.epoch == 3.5);
    draft.store(plan, 3, true);
    assert(draft.planIndex == 0 && plan.nodes.size() == 1 && !plan.armed);

    draft.newDraft(3, plan);
    assert(draft.planIndex == -1 && draft.node.epoch == 4);
    draft.moveTo(3.5);
    draft.store(plan, 3, true);
    assert(plan.nodes.size() == 1 && draft.planIndex == -1); // Duplicate time.
    draft.moveTo(4.5);
    draft.store(plan, 3, true);
    draft.selectStored(0, plan.nodes.front());
    draft.node.prograde = 3;
    assert(plan.nodes.front().prograde == 0); // Editing is not storing.
    draft.store(plan, 3, true);
    assert(plan.nodes.size() == 2 && plan.nodes.front().prograde == 3);
    draft.eraseSelected(plan);
    assert(plan.nodes.size() == 1 && plan.nodes.front().epoch == 4.5 && draft.planIndex == -1);

    draft.markRefreshed(10);
    draft.requestRefresh();
    assert(!draft.refreshDue(10.001) && draft.refreshDue(10.02));
    draft.requestRefresh(true); // Drag release bypasses the throttle.
    assert(draft.refreshDue(10.001));
    draft.setTarget(scene.planet, 5);
    assert(!draft.refreshPending && draft.node.epoch == 5.5 && draft.node.prograde == 0);
    assert(plan.nodes.front().entity == scene.ship);
}

static void testPredictionSession() {
    Fixture scene;
    PatchedConicsSimulation source(scene.orbits, scene.transforms, scene.bodies, 0, 1);
    PredictionSession session;
    PredictionRequest request;
    request.entity = scene.ship;
    request.duration = 2;
    request.sampleInterval = 0.01;
    request.maxAdvanceCalls = 1024;
    std::vector<ManeuverNode> stored{
        {scene.ship, 1.2, -0.5}, {scene.ship, 0.5, 1.0}, {scene.ship, 0.1}, {scene.planet, 0.2}
    };
    auto draft = stored[1];
    auto finish = [&] {
        for (int i = 0; i < 1024; ++i) {
            session.tick(100);
            if (!session.preparing() && session.baseline()->done()
                && session.postBurn() && session.postBurn()->done()) break;
        }
        assert(session.baseline()->result().complete);
        assert(session.preview().applied && session.postBurn() && session.postBurn()->result().complete);
    };

    assert(session.start(source, request, HorizonMode::Manual, false));
    session.previewDraft(source, draft, stored, 1);
    assert(session.preparing() && !session.postBurn());
    finish();
    assert(source.epoch() == 0 && session.priorBurnEvents().size() == 1);
    assert(session.priorBurnEvents().front().epoch == 0.1);
    const auto& after = session.postBurn()->result();
    assert(after.samples.front().epoch == draft.epoch && after.samples.back().epoch == request.duration);
    const auto geometry = buildTrajectoryGeometry(after, scene.ship);
    assert(geometry.maneuverMarkers.size() == 1 && geometry.maneuverMarkers.front().epoch == 1.2);
    assert(buildTrajectoryGeometry(session.baseline()->result(), scene.ship).maneuverMarkers.empty());

    const auto before = session.preview().before;
    const auto calls = session.coastCalls();
    draft.normal = 0.3;
    assert(!session.start(source, request, HorizonMode::Manual, false));
    session.previewDraft(source, draft, stored, 1);
    assert(session.baseline()->done() && session.coastCalls() == calls && calls > 0);
    session.tick(100);
    assert(session.preview().applied && session.coastCalls() == calls);
    assert((session.preview().before.velocity - before.velocity).magnitude() == 0);

    stored[2].prograde = 0.1; // Same target and epoch, different earlier burn.
    assert(!session.start(source, request, HorizonMode::Manual, false));
    session.previewDraft(source, draft, stored, 1);
    assert(session.coastCalls() == 0 && session.priorBurnEvents().empty());
    finish();
    assert((session.preview().before.velocity - before.velocity).magnitude() > 1e-5);

    session.previewDraft(source, draft, stored, -1); // Collides with the unselected stored node.
    assert(!session.preview().error.empty() && !session.postBurn() && !session.preparing());
    assert(session.priorBurnEvents().empty()); // No stale rings from the previous draft.
    draft.epoch = 3;
    session.previewDraft(source, draft, stored, 1);
    assert(!session.preview().error.empty() && !session.preparing());
    assert(session.start(source, request, HorizonMode::Automatic, false));
    session.previewDraft(source, draft, stored, 1);
    assert(session.preparing() && session.preview().error.empty());
    session.clearDraft();
    assert(session.baseline() && !session.postBurn() && !session.preparing());
    request.entity = scene.planet;
    assert(session.start(source, request, HorizonMode::Automatic, false));
    assert(session.entity() == scene.planet && session.priorBurnEvents().empty());
}

static void testOrbitReturnChecks() {
    AutomaticHorizon horizon;
    PhysicsBodyState start;
    start.referenceBody = Entity(0, 0);
    start.respondsToGravity = true;
    start.position = {10, 0, 0};
    start.velocity = {0, 0, 1};
    start.orbitalPeriod = 10;
    horizon.startPatch(0, start);
    // A stale period hint must not turn a stationary sample into a loop.
    assert(horizon.accept(10, start, false) == PredictionStop::Running);
    assert(!horizon.firstLapComplete());

    auto away = start;
    away.position = {-10, 0, 0};
    auto reversed = start;
    reversed.velocity = {0, 0, -1};
    assert(horizon.accept(15, away, false) == PredictionStop::Running);
    assert(horizon.accept(20, reversed, false) == PredictionStop::Running);
    assert(!horizon.firstLapComplete());

    // A burn, or even a quick SOI visit ending back at the same attractor,
    // invalidates a pending second return.
    assert(horizon.accept(25, away, false) == PredictionStop::Running);
    assert(horizon.accept(30, reversed, false) == PredictionStop::Running);
    assert(horizon.firstLapComplete());
    assert(horizon.accept(35, away, false) == PredictionStop::Running);
    assert(horizon.accept(40, reversed, true) == PredictionStop::Running);
    assert(!horizon.firstLapComplete() && horizon.target() == 50);
}

static void testEncounterOnSecondLap() {
    // A moving sphere only reaches the orbit a quarter of the way into lap
    // two. Its event must survive exactly once, at normal drawing precision.
    class LateEncounter final : public LinearSimulation {
    public:
        std::unique_ptr<PhysicsModel> clone() const override {
            return std::make_unique<LateEncounter>(*this);
        }
        bool bodyState(Entity e, PhysicsBodyState& state) const override {
            if (!LinearSimulation::bodyState(e, state)) return false;
            const double angle = Kepler::PI_2 * (time - 10.0);
            state.position = {std::cos(angle), 0, std::sin(angle)};
            state.velocity = {-Kepler::PI_2 * std::sin(angle), 0, Kepler::PI_2 * std::cos(angle)};
            state.respondsToGravity = true;
            state.referenceBody = time < 11.25 ? Entity(1, 0) : Entity(2, 0);
            state.orbitalPeriod = time < 11.25 ? 1.0 : 0.0;
            return true;
        }
        PhysicsStepResult advance(double dt) override {
            const double before = time;
            auto result = LinearSimulation::advance(dt);
            if (before < 11.25 && time >= 11.25)
                result.events.push_back({PhysicsEvent::Kind::AttractorChanged,
                    Entity(0, 0), Entity(1, 0), Entity(2, 0), 11.25, {0, 0, 1}});
            return result;
        }
    } source;

    PredictionRequest request;
    request.entity = Entity(0, 0);
    request.curveTolerance = 0.0001;
    request.maxAdvanceCalls = automaticCallLimit;
    request.maxSamples = automaticSampleLimit;
    PredictionJob job(source, request, HorizonMode::Automatic);
    bool checkedReturn = false;
    while (!job.done()) {
        job.tick(100, 1);
        if (job.checkingReturn()) {
            checkedReturn = true;
            assert(job.result().samples.back().epoch == 11 && job.result().events.empty());
        }
    }
    assert(checkedReturn && job.stopReason() == PredictionStop::OpenWindow);
    assert(job.result().events.size() == 1 && job.result().events.front().epoch == 11.25);
    assert(job.visibleSamples() == job.result().samples.size());
    const auto geometry = buildTrajectoryGeometry(job.result(), request.entity, {}, job.visibleSamples());
    assert(geometry.markers.size() == 1 && geometry.edges.back().toEpoch > 11.25);
    for (const auto& edge : geometry.edges)
        if (edge.fromEpoch >= 11 && edge.toEpoch <= 11.25) assert(edge.toEpoch - edge.fromEpoch < 0.01);
}

static void testAutomaticHorizon() {
    Fixture fixture;
    PredictionRequest request;
    request.entity = fixture.ship;
    request.duration = 0.01; // Only a manual job should stop here.
    request.curveTolerance = 0.01;
    request.maxSamples = automaticSampleLimit;
    request.maxAdvanceCalls = automaticCallLimit;
    auto run = [&](const PhysicsModel& source, size_t slice = 8) {
        PredictionJob job(source, request, HorizonMode::Automatic);
        for (size_t i = 0; !job.done() && i <= request.maxAdvanceCalls; ++i) job.tick(100, slice);
        assert(job.done() && job.result().error.empty());
        return job;
    };

    // The F8 flyby changes frame twice and then escapes. No finite period
    // exists here, so neither the encounter nor the end may be called a lap.
    PatchedConicsSimulation flyby(fixture.orbits, fixture.transforms, fixture.bodies, 0, 1);
    auto open = run(flyby);
    assert(open.stopReason() == PredictionStop::OpenWindow && open.result().complete);
    assert(open.result().events.size() == 2 && open.result().events.back().to == fixture.sun);
    assert(open.result().samples.back().epoch > open.result().events.back().epoch);
    assert(flyby.epoch() == 0);

    // A burn in the planet's moving SOI converts the same escape to a capture.
    // Compare relative velocity too: the planet moves while the ship loops.
    ManeuverNode capture{fixture.ship, 0.5, -38.0};
    PlannedSimulation captured(flyby, {capture});
    auto bound = run(captured, 1);
    assert(bound.stopReason() == PredictionStop::RepeatedOrbit);
    assert(bound.result().samples.back().referenceBody == fixture.planet);
    assert(bound.visibleSamples() < bound.result().samples.size());
    assert(captured.epoch() == 0 && captured.maneuverEvents().empty());
    const auto geometry = buildTrajectoryGeometry(bound.result(), fixture.ship, {}, bound.visibleSamples());
    assert(geometry.maneuverMarkers.size() == 1 && geometry.markers.size() == 1);
    const double firstLapEnd = bound.result().samples[bound.visibleSamples() - 1].epoch;
    assert(geometry.edges.back().toEpoch == firstLapEnd);
    assert(trajectoryEpochAtScreenFraction(geometry.edges.back(), 1.0, 1, 1) == firstLapEnd);
    assert(std::abs(2 * (firstLapEnd - capture.epoch) -
        (bound.result().samples.back().epoch - capture.epoch)) < 1e-7);

    // Do not finish early if a later maneuver is beyond two full returns.
    ManeuverNode another{fixture.ship, bound.result().samples.back().epoch + 0.25, 0.01};
    PlannedSimulation chained(flyby, {another, capture});
    auto plan = run(chained);
    assert(plan.stopReason() == PredictionStop::RepeatedOrbit);
    assert(plan.result().samples.back().epoch > another.epoch);
    assert(buildTrajectoryGeometry(plan.result(), fixture.ship).maneuverMarkers.size() == 2);

    // Large circular orbit at a nonzero epoch. The dirty element cache must
    // not constrain automatic prediction to the old period or a manual input.
    auto& ship = fixture.orbits.getOrbit(fixture.ship);
    ship.attractorPolicy = AttractorPolicy::Manual;
    ship.AttractorMass = 1e6;
    ship.positionRelativeToAttractor = {8000, 0, 0};
    ship.velocityRelativeToAttractor = {0, 0, std::sqrt(ship.AttractorMass / 8000)};
    ship.Period = 1;
    const double period = Kepler::PI_2 * std::sqrt(std::pow(8000.0, 3) / ship.AttractorMass);
    PatchedConicsSimulation distant(fixture.orbits, fixture.transforms, fixture.bodies, 12345, 1);
    request.curveTolerance = 1.0;
    auto large = run(distant);
    assert(large.stopReason() == PredictionStop::RepeatedOrbit);
    assert(std::abs(large.result().samples.back().epoch - distant.epoch() - 2 * period) < 1e-7);
    assert(std::abs(large.result().samples[large.visibleSamples()-1].epoch - distant.epoch() - period) < 1e-7);
    assert(ship.elementsDirty && ship.Period == 1); // live state unchanged

    request.curveTolerance = 0.01;
    auto detailed = run(distant, 16);
    assert(detailed.stopReason() == PredictionStop::RepeatedOrbit);
    assert(detailed.result().samples.size() > large.result().samples.size());
    assert(detailed.result().samples.size() - detailed.visibleSamples() <= 65);
    assert(std::abs(detailed.result().samples.back().epoch - large.result().samples.back().epoch) < 1e-7);

    PredictionJob manual(distant, request);
    while (!manual.done()) manual.tick(100);
    assert(manual.stopReason() == PredictionStop::ManualEnd);
    assert(manual.result().samples.back().epoch == distant.epoch() + request.duration);

    request.maxAdvanceCalls = 1;
    auto limited = run(distant);
    assert(!limited.result().complete && limited.stopReason() == PredictionStop::CallLimit);
    request.maxAdvanceCalls = automaticCallLimit;
    request.maxSamples = 3;
    assert(run(distant).stopReason() == PredictionStop::SampleLimit);
}

int main() {
    testSceneOrbitMapping();
    testManeuverDraft();
    testPredictionSession();
    testOrbitReturnChecks();
    testEncounterOnSecondLap();
    testAutomaticHorizon();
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
    auto jobRequest=request; jobRequest.curveTolerance=0.01; jobRequest.maxAdvanceCalls=4096;
    PredictionJob sliced(snapshot,jobRequest);
    for(int tick=0;!sliced.done() && tick<10000;++tick) sliced.tick(100,1);
    assert(sliced.done() && sliced.result().complete && sliced.result().error.empty());
    const auto synchronous=predictTrajectory(snapshot,jobRequest);
    assert(synchronous.complete && sliced.result().events.size()==synchronous.events.size());
    assert((sliced.result().samples.back().position-synchronous.samples.back().position).magnitude()<1e-8);
    for(size_t i=0;i<synchronous.events.size();++i)
        assert(std::abs(sliced.result().events[i].epoch-synchronous.events[i].epoch)<1e-9);
    PredictionJob cancelledJob(snapshot,jobRequest);
    cancelledJob.tick(0,8);
    cancelledJob.tick(100,0);
    assert(cancelledJob.result().advanceCalls==0);
    cancelledJob.tick(100,1);
    assert(cancelledJob.result().samples.size()==1 && cancelledJob.result().events.empty());
    auto limitedRequest=jobRequest; limitedRequest.maxAdvanceCalls=1;
    PredictionJob partialJob(snapshot,limitedRequest);
    partialJob.tick(100,8);
    assert(partialJob.done() && !partialJob.result().complete && partialJob.result().error.empty());
    auto invalidRequest=jobRequest; invalidRequest.duration=-1;
    PredictionJob invalidJob(snapshot,invalidRequest);
    assert(invalidJob.done() && !invalidJob.result().error.empty());
    auto emptyRequest=jobRequest; emptyRequest.duration=0;
    PredictionJob emptyJob(snapshot,emptyRequest);
    assert(emptyJob.done() && emptyJob.result().complete && emptyJob.result().samples.size()==1);
    PredictionJob variedJob(snapshot,jobRequest);
    for(int tick=0;!variedJob.done() && tick<10000;++tick) variedJob.tick(100,1+tick%7);
    assert(variedJob.result().complete && variedJob.result().samples.size()==sliced.result().samples.size());
    assert((variedJob.result().samples.back().position-sliced.result().samples.back().position).magnitude()<1e-10);
    ManeuverNode node;
    node.entity=predictionFixture.ship; node.epoch=0.5;
    auto zeroBurn=previewManeuver(snapshot,node,request);
    assert(zeroBurn.applied && zeroBurn.error.empty() && zeroBurn.trajectory.complete);
    assert((zeroBurn.before.position-zeroBurn.after.position).magnitude()<1e-10);
    assert((zeroBurn.trajectory.samples.back().position-prediction.samples.back().position).magnitude()<1e-4);
    auto captureNode=node; captureNode.prograde=-38;
    const auto capture=previewManeuver(snapshot,captureNode,request);
    assert(capture.applied && capture.postOrbit.ParentEntity==predictionFixture.planet);
    assert(capture.postOrbit.Eccentricity<1 && capture.postOrbit.SemiMajorAxis>0);
    std::vector<Vec3d> captureOutline;
    Kepler::GetOrbitPoints(capture.postOrbit,captureOutline,241,{});
    assert(captureOutline.size()==241);
    assert((captureOutline.front()-captureOutline.back()).magnitude()<1e-8);
    node.prograde=1; node.normal=0.3; node.radialOut=-0.2;
    const auto maneuver=previewManeuver(snapshot,node,request);
    assert(maneuver.applied && maneuver.error.empty() && maneuver.trajectory.complete);
    assert((maneuver.before.position-maneuver.after.position).magnitude()<1e-10);
    assert((maneuver.after.velocity-maneuver.before.velocity-maneuver.deltaVelocity).magnitude()<1e-10);
    assert(std::abs(maneuver.deltaVelocity.magnitude()-std::sqrt(1.13))<1e-10);
    assert((maneuver.trajectory.samples.back().position-prediction.samples.back().position).magnitude()>0.01);
    auto execute=[&](double frame,size_t budget) {
        Fixture live;
        live.physics.maxSteps=budget;
        ManeuverExecution scheduled;
        assert(scheduled.arm(node,0));
        assert(!scheduled.arm(node,0)); // no silent overwrite
        double epoch=0;
        for(int i=0;i<10000 && epoch<2;++i) {
            const auto step=scheduled.advance(live.physics,live.orbits,live.transforms,live.bodies,std::min(frame,2-epoch),epoch);
            assert(step.error.empty() && step.advanced>0);
            epoch+=step.advanced;
        }
        assert(epoch==2 && scheduled.status==ManeuverExecution::Status::Executed);
        OrbitSystem::WorldState state;
        assert(live.orbits.getWorldState(live.ship,state,live.transforms));
        assert((state.position-maneuver.trajectory.samples.back().position).magnitude()<1e-4);
        assert((state.velocity-maneuver.trajectory.samples.back().velocity).magnitude()<1e-4);
        const auto before=live.orbits.saveToJson();
        scheduled.advance(live.physics,live.orbits,live.transforms,live.bodies,0,epoch);
        assert((live.orbits.getOrbit(live.ship).velocityRelativeToAttractor
            -before[2]["orbit"]["velocityRelativeToAttractor"].get<Vec3d>()).magnitude()<1e-8);
    };
    execute(2,128); execute(0.01,128); execute(2,1);
    // Chained preview and live sequence must resolve the second burn's frame
    // after the first burn, including intervening moving SOI transitions.
    ManeuverNode second=node; second.epoch=1.2; second.prograde=-0.5;
    PlannedSimulation chain(snapshot,{second,node});
    PredictionJob chainJob(chain,jobRequest);
    for(int i=0;i<10000 && !chainJob.done();++i) chainJob.tick(100,3);
    assert(chainJob.result().complete && chainJob.result().error.empty());
    const auto chainGeometry=buildTrajectoryGeometry(chainJob.result(),node.entity);
    assert(chainGeometry.maneuverMarkers.size()==2);
    assert(chainGeometry.maneuverMarkers[0].epoch==node.epoch && chainGeometry.maneuverMarkers[1].epoch==second.epoch);
    PlannedSimulation checkpoints(snapshot,{node,second});
    for(const auto& marker:chainGeometry.maneuverMarkers) {
        for(int i=0;checkpoints.epoch()<marker.epoch && i<10000;++i) {
            auto step=checkpoints.advance(marker.epoch-checkpoints.epoch());
            assert(step.error.empty() && step.advanced>0);
        }
        PhysicsBodyState state; assert(checkpoints.bodyState(node.entity,state));
        assert((marker.position-state.position).magnitude()<1e-4);
    }
    assert(checkpoints.maneuverEvents().size()==2 && chain.maneuverEvents().empty());
    // A burn at the initial epoch is published, even when advance also coasts.
    auto immediate=node; immediate.epoch=snapshot.epoch();
    PlannedSimulation atStart(snapshot,{immediate});
    const auto startStep=atStart.advance(0.01);
    assert(startStep.error.empty());
    assert(std::count_if(startStep.events.begin(),startStep.events.end(),[](const auto& e){
        return e.kind==PhysicsEvent::Kind::ManeuverApplied;
    })==1);
    auto beforeBurnRequest=jobRequest; beforeBurnRequest.duration=0.4;
    PredictionJob beforeBurn(chain,beforeBurnRequest);
    for(int i=0;i<10000 && !beforeBurn.done();++i) beforeBurn.tick(100,2);
    assert(beforeBurn.result().complete);
    assert(buildTrajectoryGeometry(beforeBurn.result(),node.entity).maneuverMarkers.empty());
    for(const size_t budget:{size_t(1),size_t(128)}) {
        Fixture live; live.physics.maxSteps=budget;
        ManeuverPlan plan; plan.nodes={second,node}; assert(plan.arm(0));
        assert(!plan.arm(0));
        double time=0;
        for(int i=0;i<10000 && time<2;++i) {
            auto step=plan.advance(live.physics,live.orbits,live.transforms,live.bodies,2-time,time);
            assert(step.error.empty() && step.advanced>0); time+=step.advanced;
        }
        assert(time==2 && plan.nodes.empty() && !plan.armed);
        OrbitSystem::WorldState actual; assert(live.orbits.getWorldState(live.ship,actual,live.transforms));
        assert((actual.position-chainJob.result().samples.back().position).magnitude()<1e-4);
        assert((actual.velocity-chainJob.result().samples.back().velocity).magnitude()<1e-4);
    }
    const auto savedPlan=saveManeuvers({node,second},{{node.entity.id,42}});
    const Entity remapped(17,3);
    std::vector<ManeuverNode> loaded;
    assert(loadManeuvers(savedPlan,{{42,remapped}},loaded));
    assert(loaded.size()==2 && loaded[0].entity==remapped && loaded[1].epoch==second.epoch);
    assert(loaded[0].normal==node.normal && loaded[0].radialOut==node.radialOut);
    assert(!loadManeuvers(savedPlan,{},loaded) && loaded.size()==2);
    auto malformed=savedPlan; malformed[0]["epoch"]="bad";
    assert(!loadManeuvers(malformed,{{42,remapped}},loaded));
    auto duplicate=savedPlan; duplicate.push_back(savedPlan[0]);
    assert(!loadManeuvers(duplicate,{{42,remapped}},loaded));
    ManeuverPlan expired; expired.nodes={node}; assert(!expired.arm(node.epoch));
    ManeuverPlan stopped; stopped.nodes={node,second}; assert(stopped.arm(0)); stopped.cancel();
    assert(!stopped.armed && stopped.nodes.size()==2);
    {
        // Saving midway contains only remaining burns, including after disarm.
        Fixture live; ManeuverPlan plan; plan.nodes={node,second}; assert(plan.arm(0));
        double time=0;
        while(time<node.epoch) {
            const auto step=plan.advance(live.physics,live.orbits,live.transforms,live.bodies,node.epoch-time,time);
            assert(step.error.empty() && step.advanced>0); time+=step.advanced;
        }
        assert(plan.nodes.size()==1 && plan.nodes[0].epoch==second.epoch);
        plan.cancel();
        const auto remaining=saveManeuvers(plan.nodes,{{node.entity.id,42}});
        assert(remaining.size()==1 && remaining[0]["epoch"]==second.epoch);
    }
    {
        Fixture live; ManeuverPlan plan;
        auto invalid=node; invalid.entity=live.planet; // a gravity source cannot burn
        plan.nodes={invalid,second}; assert(plan.arm(0));
        double time=0;
        for(int i=0;i<1000 && plan.armed;++i) {
            const auto step=plan.advance(live.physics,live.orbits,live.transforms,live.bodies,2-time,time);
            time+=step.advanced;
        }
        assert(!plan.armed && plan.nodes.size()==2 && time==node.epoch);
    }
    {
        // Two different bodies can burn at exactly the same epoch, including
        // a frame ending at that epoch; neither burn may advance past the other.
        Fixture live;
        Entity other(3,0); live.orbits.assignOrbitToEntity(other,live.orbits.getOrbit(live.ship));
        live.bodies.add(other,{0.001,0.1,false,false});
        auto simultaneous=node; simultaneous.entity=other;
        ManeuverPlan plan; plan.nodes={node,simultaneous,second}; assert(plan.arm(0));
        double time=0;
        for(int i=0;i<10000 && time<2;++i) {
            const double end=time<node.epoch ? node.epoch : 2;
            const auto step=plan.advance(live.physics,live.orbits,live.transforms,live.bodies,end-time,time);
            assert(step.error.empty()); time+=step.advanced;
        }
        assert(time==2 && plan.nodes.empty());
    }
    {
        Fixture live; ManeuverPlan plan;
        for(int i=0;i<12;++i) { auto n=node; n.epoch=0.05*(i+1); n.prograde=0; n.normal=0; n.radialOut=0; plan.nodes.push_back(n); }
        assert(plan.arm(0));
        const auto limited=plan.advance(live.physics,live.orbits,live.transforms,live.bodies,2,0);
        assert(limited.error.empty() && limited.limited && limited.advanced<2 && !plan.nodes.empty());
    }
    Fixture boundary;
    ManeuverExecution atBoundary;
    assert(atBoundary.arm(node,0));
    double boundaryEpoch=0;
    while(boundaryEpoch<node.epoch) {
        const auto step=atBoundary.advance(boundary.physics,boundary.orbits,boundary.transforms,boundary.bodies,node.epoch-boundaryEpoch,boundaryEpoch);
        assert(step.error.empty() && step.advanced>0); boundaryEpoch+=step.advanced;
    }
    assert(atBoundary.status==ManeuverExecution::Status::Executed);
    Fixture cancelled;
    ManeuverExecution cancellation;
    assert(cancellation.arm(node,0)); cancellation.cancel();
    const auto cancelledStep=cancellation.advance(cancelled.physics,cancelled.orbits,cancelled.transforms,cancelled.bodies,0.1,0);
    assert(cancelledStep.error.empty() && cancellation.status==ManeuverExecution::Status::Cancelled);
    Fixture missingTarget;
    ManeuverExecution missingExecution;
    assert(missingExecution.arm(node,0)); missingTarget.orbits.removeOrbit(node.entity);
    assert(!missingExecution.advance(missingTarget.physics,missingTarget.orbits,missingTarget.transforms,missingTarget.bodies,1,0).error.empty());
    assert(missingExecution.status==ManeuverExecution::Status::Failed);
    auto atNode=snapshot;
    while(atNode.epoch()<node.epoch) {
        const auto step=atNode.advance(node.epoch-atNode.epoch());
        assert(step.error.empty() && step.advanced>0);
    }
    OrbitSystem::WorldState relativeAtNode;
    assert(atNode.relativeState(node.entity,relativeAtNode));
    ManeuverPreview cachedBurn;
    const auto prepared=prepareManeuver(atNode,node,cachedBurn);
    assert(prepared && cachedBurn.applied && cachedBurn.error.empty());
    assert((cachedBurn.after.velocity-maneuver.after.velocity).magnitude()<1e-10);
    assert(atNode.epoch()==node.epoch); // cached pre-burn state remains reusable
    auto editedNode=node; editedNode.prograde+=2;
    assert(prepareManeuver(atNode,editedNode,cachedBurn));
    assert((cachedBurn.after.velocity-maneuver.after.velocity).magnitude()>1);
    auto wrongEpoch=node; wrongEpoch.epoch+=1;
    assert(!prepareManeuver(atNode,wrongEpoch,cachedBurn) && !cachedBurn.applied);
    const auto p=relativeAtNode.velocity.normalized();
    const auto n=Vec3d::Cross(relativeAtNode.position,relativeAtNode.velocity).normalized();
    assert((maneuver.deltaVelocity-(p+ n*0.3-Vec3d::Cross(p,n)*0.2)).magnitude()<1e-10);
    assert(!previewManeuver(snapshot,node,request,0).error.empty());
    node.epoch=-1;
    assert(!previewManeuver(snapshot,node,request).error.empty());
    node.epoch=3;
    assert(!previewManeuver(snapshot,node,request).error.empty());
    node.epoch=0.5; node.entity=predictionFixture.planet;
    auto planetRequest=request; planetRequest.entity=node.entity;
    assert(!previewManeuver(snapshot,node,planetRequest).error.empty());
    // Undefined orbital plane is rejected rather than choosing an arbitrary normal.
    Fixture radialFixture;
    auto& radialShip=radialFixture.orbits.getOrbit(radialFixture.ship);
    radialShip.velocityRelativeToAttractor={0,0,0};
    radialShip.attractorPolicy=AttractorPolicy::Manual;
    PatchedConicsSimulation radialSnapshot(radialFixture.orbits,radialFixture.transforms,radialFixture.bodies,0);
    node.entity=radialFixture.ship; node.epoch=0.01;
    assert(!previewManeuver(radialSnapshot,node,request).error.empty());
    assert(snapshot.epoch()==0 && predictionFixture.orbits.saveToJson()==original);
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
    TrajectoryPrediction kink;
    kink.samples={{0,{10,0,0},{},node.entity,{5,0,0}},{2,{12,0,0},{},node.entity,{7,0,0}}};
    kink.events={{PhysicsEvent::Kind::ManeuverApplied,node.entity,node.entity,node.entity,1,{11,3,0},{6,0,0},{6,0,0}}};
    const auto kinkGeometry=buildTrajectoryGeometry(kink,node.entity,[](Entity){ return Vec3d(100,0,0); });
    assert(kinkGeometry.markers.empty() && kinkGeometry.maneuverMarkers.size()==1 && kinkGeometry.edges.size()==2);
    assert((kinkGeometry.maneuverMarkers[0].position-Vec3d(105,3,0)).magnitude()<1e-10);
    assert(kinkGeometry.edges[0].segment==0 && kinkGeometry.edges[1].segment==0);
    assert((kinkGeometry.edges[0].to-kinkGeometry.maneuverMarkers[0].position).magnitude()<1e-10);
    assert((kinkGeometry.edges[1].from-kinkGeometry.maneuverMarkers[0].position).magnitude()<1e-10);
    assert(buildTrajectoryGeometry(kink,predictionFixture.planet).maneuverMarkers.empty());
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
    // Independent moving reference frames must not be connected by a fake edge.
    const Entity frameA(10,0),frameB(11,0);
    TrajectoryPrediction relative;
    relative.samples={{0,{100,0,0},{},frameA,{90,0,0}}, {2,{220,0,0},{},frameB,{200,0,0}}};
    relative.events={{PhysicsEvent::Kind::AttractorChanged,predictionFixture.ship,frameA,frameB,1,{150,0,0},{100,0,0},{140,0,0}}};
    const auto patches=buildTrajectoryGeometry(relative,predictionFixture.ship,[&](Entity body) { return Vec3d(body==frameA?10:1000,0,0); });
    assert(patches.edges.size()==2 && patches.markers.size()==2);
    assert(patches.edges[0].from.x==20 && patches.edges[0].to.x==60);
    assert(patches.edges[1].from.x==1010 && patches.edges[1].to.x==1020);
    assert(patches.edges[0].toEpoch==1 && patches.edges[1].fromEpoch==1);
    assert(patches.markers[0].departure && !patches.markers[1].departure);
    assert(patches.markers[0].segment==patches.markers[1].segment);
    assert(trajectoryEpochAtScreenFraction(patches.edges[0],0,2,4)==0);
    assert(trajectoryEpochAtScreenFraction(patches.edges[0],1,2,4)==1);
    assert(std::abs(trajectoryEpochAtScreenFraction(patches.edges[0],0.5,2,4)-1.0/3)<1e-12);
    // A prediction starting on a transition must not connect its two frames.
    relative.samples.erase(relative.samples.begin());
    relative.samples.insert(relative.samples.begin(),{1,{150,0,0},{},frameB,{140,0,0}});
    const auto startsAtEvent=buildTrajectoryGeometry(relative,predictionFixture.ship,[&](Entity body) { return Vec3d(body==frameA?10:1000,0,0); });
    assert(startsAtEvent.edges.size()==1 && startsAtEvent.edges.front().from.x==1010);
    assert((prediction.samples[1].position-prediction.samples[1].referencePosition).magnitude()>0);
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
