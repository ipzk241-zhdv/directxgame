# Orbital regression checks

`AttractorTransitionTests.cpp`, `SoiEncounterTests.cpp`, and `UniversalKeplerTests.cpp` are independent console
test programs, not sources for the game executable. Compile each with C++20,
`NOMINMAX`, and assertions enabled. Use the same MSVC/Windows SDK as the game and
include the repository root, `DX3D/Include`, `DX3D/Source`, and
`DX3D/Source/ThirdParty/json`. No graphics device is created by these tests.

The transition test covers state-vector continuity, round trips, cycle rejection,
free flight and large hyperbolic anomalies. The encounter test covers a moving
planet, entry and exit within one requested interval, agreement with smaller
frames, nested SOIs, overlapping siblings, source eligibility, budget limiting,
missing root configuration and orbit JSON round trips.

The same encounter suite tests the prediction backend: a captured session and its
clones are isolated from the live ECS, prediction matches live event times and
final state, repeated predictions are deterministic, and invalid requests or
exhausted budgets return explicit errors or incomplete results. A separate linear
test model exercises the predictor without any conic/attractor API.

## Solver boundary

`PhysicsModel` now represents an independent, clonable simulation session. Its
public contract uses double-precision world-space position/velocity, body identity,
mass, gravity participation, epoch, completed time and events. Units are the
existing scene's consistent length/mass/time units, not implicitly SI. The world
axes form the common inertial frame; rendering coordinates are not simulation data.

`PatchedConicsSimulation` captures value-owned copies of orbital, transform and
body stores. It delegates to the same `PatchedConicsPhysicsModel` kernel that the
live game uses. Attractor policy and orbital elements stay inside this adapter;
the shared interface and `TrajectoryPredictor` do not depend on them. The live ECS
remains authoritative for now; replacing its storage or enabling solver switching
is not part of this milestone. Captures include all current orbital bodies and
retain transform-only roots at their captured positions. Capture between updates,
after world transforms are resolved; concurrent mutation is not supported.

Prediction is synchronous and returns timestamped world positions/velocities and
attractor-change events. It is not yet drawn in the viewport. Advance-call and
sample budgets bound each request; the underlying solver also has an interval
budget. These are operation-count limits, not wall-clock deadlines. Samples can
be closer than the requested interval when the solver returns partial advancement.
The event list is separate from the 32-entry UI history and is not truncated by it.
Frozen bodies retain their authored velocity for existing frame conversions but
do not respond to gravity; a future N-body import must explicitly resolve this
debug-only convention. Manual is not a motion/freeze policy.

## Viewport scenario

Save experimental work first. F8 loads `Tests/Scenes/soi_encounter.json` into the
current scene and starts paused at 0.1x. Select Encounter Planet or Test Traveller
in the hierarchy and use the existing camera controls to frame the encounter.
Resume: the yellow traveller enters the planet's blue sphere and then exits.
SOI Debug records both attractor changes. F8 resets the scenario; F7 loads
`default_scene.json`. Neither key overwrites a scene file. F5 still writes quicksave.

## Model limits

There is one explicitly designated parentless system root. Gravity sources are
Manual; Automatic travellers cannot themselves provide gravity in this milestone.
Non-root sources require a valid bound orbit in the designated root's hierarchy.
The largest nested containing SOI depth wins. Among sibling overlaps, retain the
current valid attractor, then compare normalized distance and entity ID.

Forward stepping uses conservative conic speed bounds and adaptive intervals,
then bisects detected crossings. A relative boundary deadband of 1e-7 prevents
jitter. Tangencies within this numerical tolerance are not guaranteed encounters.
The 128-interval frame budget reduces achieved warp instead of skipping physics;
the epoch advances only by completed time. Large scenes with many travellers and
sources will need a spatial broad phase and more efficient prediction snapshots.

Near-parabolic and radial frame conversions now use Cartesian universal-variable
propagation. Ordinary conics keep the existing analytic anomaly solver. The new
suite checks conservation, step-size agreement, Barker's analytic parabolic case,
radial motion, conversion and failure rollback. Near-parabolic lines use the polar
conic equation; radial lines are hidden because they have no unique orbital plane.
Degenerate trajectories do not provide a derived SOI.

Point-mass centre impacts remain singular: radial intervals are conservatively
limited to prevent crossing the centre. Automatic encounter stepping subdivides
these intervals; a Manual-only scene currently pauses on an oversized radial step
(reduce warp to continue). This is not collision detection or impact handling.
Invalid/nonconvergent propagation retains the previous valid state and pauses.
Reverse time is removed. Transition history is diagnostic only
and is cleared on scene load; it is not a replay system.
