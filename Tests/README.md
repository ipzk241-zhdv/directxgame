# Physical units

Build `PhysicalUnitsTests.cpp` as a standalone C++20 console test using the x64
Debug game objects except main and other test programs, as for MaterialEditorTests.
Run from the repository root. The scene round trip uses the actual D3D11 asset
manager, reads the default and F8 scenes and writes only to a new test directory
under Intermediate. It never opens quicksave.json.

The fixture uses [JPL astrodynamic parameters](https://ssd.jpl.nasa.gov/astro_par.html)
and circular orbits. The Moon is a test particle for its motion around Earth;
its period is not the observed lunar month. Checks cover:

- Sun/Earth, Earth/Moon and Earth/probe speeds, periods, direction at a quarter
  orbit and full-lap closure. The orbital radii are 1 AU, 384,400 km and 6,771 km.
- The first 1/60 second of Earth motion, when cosine alone loses angular precision.
- Laplace SOI size, automatic exit timing and position versus a manual coast,
  and velocity/position conversion when changing attractor.
- V4 SI → V3 → V4 loading, derived cache reconstruction, next-frame continuity,
  rejection of unknown units or missing parents and V3 save compatibility.

# Solar map

Build `RenderSpaceTests.cpp` the same way as PhysicalUnitsTests. It uses the F9
asset and checks reversed-Z endpoints, separation at 50,000 vs 50,001 render
units, finite and infinite culling, Earth visibility at prefab zoom, local precision at 1 AU, world/render conversion, star range,
picking the Sun, Earth and Moon, and leaving the map. For an interactive check,
press F9, zoom out to see the lunar orbit, select Probe and resume with P. Check
that the gold orbit follows Earth, the marker moves, and F7 restores the default
scene at its original camera scale. Do not overwrite a wanted quicksave.
Check End for the system view, then click the Probe label and use Backspace
to follow Earth. Drop a prefab and a model in empty space: each adds one entity
without changing zoom. Home should frame the latest drop. A drop over a panel
should add nothing. Check the D3D11 debug queue for font-atlas update warnings.

## Flight camera

RenderSpaceTests also checks the Probe lock, metre scale, map restoration
(follow and free) and scene exit during flight. In F9 press M from Earth:
check Probe at 8 m, Earth behind it and no orbit lines. Zoom, orbit with RMB,
press Home, then P to coast. Inspect another object without transferring the
lock. M should restore the previous map framing at the current epoch. Re-enter
flight and delete Probe; verify map fallback. Reload F9, enter flight then F7;
M must not activate flight in the legacy scene.

# Materials and prefabs

Run `MaterialEditorTests.cpp` from the project root after a Debug build.
Link the game's Debug objects except the application entry point and other test
programs. It uses D3D11 and an isolated asset directory in `Intermediate`.
It checks shared previews, duplicate rejection, independent copies, revert,
validation before replacement and persistence via a fresh asset manager.
The texture checks use the supplied Verdant maps, verify the mip chain,
and cover changing, reverting, copying and removing both maps.

For a visual check, spawn Cinder, Verdant and Amber under one star. Rotate
each by 180 degrees and check the longitude join. On Verdant, switch the
roughness map to None and back: the water highlight should change independently
of the color map. Duplicate Verdant to exercise instanced material binding.
In F1 → Textures, choose Show levels and move away: the center should change
from blue through cyan to green. Return to Automatic. With side lighting,
toggle Atmosphere between zero and 0.65. The haze and halo should fade on
the night side and disappear together at zero. Revert the material.

Build `EntityPrefabTests.cpp` as an independent C++20 console test with assertions
enabled, linking `EntityPrefab.obj`. It saves to a unique temporary directory.

In the editor, spawn four spheres. Apply Ocean to two, Rust to one, and leave
one untouched. Check that resetting Rust does not change Ocean. Save an Ocean
sphere as a prefab, drop two copies, then change only one copy. Verify placement,
materials and visibility after F5/F6 using a disposable quicksave.

Drop two Sun prefabs so they share one material. Change glow strength and width,
check that a foreground body hides both the surface and the halo, then turn
glow off and confirm the surface remains. Check shader selection and glow after
copying, reverting and reopening the material. The default scene is not the
star demo; its existing root remains unchanged.

For illumination, place a Sun next to an Ocean World. Move the Sun out of view:
the day side must still point toward the Sun. A second Sun on the other side
should light the opposite hemisphere. Change the intensity and half distance
of just one star and verify F5/F6 preserves both values. Set intensity to zero
to leave the glow intact. Hiding the last star should restore editor lighting.
Switch one of two shared Suns to Basic with a named copy and check that the
other remains a star. Check the shared-switch option separately.

# Worker and sky checks

Build these independent C++20 console tests with assertions enabled, using the
same include paths and runtime as the game. Both link against `JobSystem.obj`
and `Logger.obj` from the game build.

- `JobSystemTests.cpp` checks background execution before the main-thread barrier,
  grouped work, exception propagation, shutdown with queued jobs and restart.
- `StarfieldTests.cpp` also links `Starfield.obj` and `StarfieldCache.obj`. It checks
  all six faces, deterministic regeneration and cache recovery in a temporary directory.

In the game, rotate slowly across face boundaries to check for seams. Moving
without rotating should leave the stars fixed. Verify that solid planets hide
the sky and that orbit lines and translucent SOI overlays remain visible.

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

The suite also drives `ManeuverDraft` and `PredictionSession` without ImGui.
It checks draft vs stored values, duplicate times, target switches, refresh
throttling, reuse of pre-burn state, invalidation after earlier burns change,
and suppression of stale markers. Rendering and mouse hit testing still need
the viewport checks below.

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
attractor-change events. Optional reference-body metadata lets the dev UI draw
body-relative patches without changing the inertial physics or solver contract.
Advance-call and
sample budgets bound each request; the underlying solver also has an interval
budget. These are operation-count limits, not wall-clock deadlines. Samples can
be closer than the requested interval when the solver returns partial advancement.
The event list is separate from the 32-entry UI history and is not truncated by it.
Frozen bodies retain their authored velocity for existing frame conversions but
do not respond to gravity; a future N-body import must explicitly resolve this
debug-only convention. Manual is not a motion/freeze policy.

## Viewport scenario

Orbit/debug lines use geometry-shader expansion to 2-pixel-wide screen-space
quads; the planned solid maneuver path uses 3 pixels. The debug line pass tests
opaque depth but does not write it: later planned trajectories cover current
trajectory lines without drawing through planets. Check overlap during small
delta-v edits, camera zoom, viewport resize, and near-plane crossings visually.
Other pipelines explicitly unbind the optional geometry shader.

Save experimental work first. F8 loads `Tests/Scenes/soi_encounter.json` into the
current scene and starts paused at 0.1x. Select Encounter Planet or Test Traveller
in the hierarchy and use the existing camera controls to frame the encounter.
Resume: the yellow traveller enters the planet's blue sphere and then exits.
SOI Debug records both attractor changes. F8 resets the scenario; F7 loads
`default_scene.json`. Neither key overwrites a scene file. F5 still writes quicksave.

While paused, select Test Traveller, leave Automatic prediction horizon on, and click
Predict selected trajectory in SOI Debug. Colored body-relative patches should appear;
the panel lists the upcoming Sun -> planet -> Sun transitions and elapsed times.
The escape ends in a limited preview, not a repeated orbit. To reproduce the
fixed-duration test, turn off Automatic prediction horizon and set the duration to 2.
The path cycles cyan -> orange -> violet at each transition. White 3-axis crosses
mark the exact predicted event locations in each displayed frame, scaling with camera
distance for readability. Segment colors indicate chronological segments, not
body identity. Markers now default to twice their original size; Encounter marker
size adjusts them from 1x to 5x without regenerating the prediction. Encounter
labels show the matching list number, time from prediction start (T+), and new
attractor. Labels hide behind the camera/outside the viewport and stay behind
editor windows. They are screen annotations, not depth-tested against planets;
crowded labels may be omitted, while the complete event list remains available.
Use the Encounter labels checkbox to hide them. Marker locations use the solver's event state, not interpolation
between samples. Each sample subtracts its attractor's position at sample time,
then adds that attractor's present scene position. Transition markers are paired:
old-frame departure and new-frame arrival share one encounter number/time. These
positions and their adjacent patches need not connect on screen; no false bridging
line is drawn. The new-frame marker for planet entry lies on that planet's SOI,
while its old-frame counterpart describes the same event relative to the Sun.
A partial result
is explicitly labeled and reports its covered duration. The preview is on demand,
not continuously regenerated; resuming, selection changes, scene loading or edits
to physics inputs clear it. Curve tolerance (world units) enables adaptive
sampling; the default is 0.01 and zero disables adaptive subdivision. Changing
this setting refreshes the active forecast. Smaller tolerance requests more detail.
The panel reports solver calls including rejected trials and confirmation work.
Adaptive trials compare their actual midpoint, velocity change and event positions
against the endpoint chord, then subdivide when necessary. Accepted intervals
include their midpoint. Unaccepted trial states/events are discarded on budget
exhaustion, so a partial preview ends at its last accepted interval.
This is a local geometric heuristic, not a guaranteed global error bound:
rapid repeated loops can alias samples. The time-interval cap is still necessary;
very long horizons may need shorter windows.
The initial dev implementation compares captured physics inputs while a paused
preview is visible; replace this with revision tracking when profiling warrants it.

Geometry regression checks cover multiple transitions within one sample interval,
events exactly at interval endpoints, unrelated-body events, empty paths, segment
continuity, and event positions against independently advanced simulation copies.
Adaptive tests cover straight and curved analytic paths, tolerance refinement,
mid-trial budget exhaustion, sample limits, invalid tolerance, and agreement with
the existing moving-SOI prediction. Prediction never advances the live world.

### Automatic horizon

UI jobs default to automatic; the C++ PredictionJob constructor defaults to manual.
The automatic mode chooses checkpoints using the current period, ignoring the manual
duration and sampling interval. It requires two returns to the same relative position
and velocity around the same attractor (relative tolerance 1e-6), with an excursion
of more than 10% of the initial radius between returns. Only one lap is pickable.
The verification lap runs on an isolated copy without extra drawing refinement.
If the orbit changes, that copy is discarded and the interval is sampled at normal
detail. An SOI transition or impulse for this body resets the check. Later scheduled
burns on the selected body take precedence over a repeat. Two returns cannot rule
out a future encounter; use manual duration to examine later laps.

Without a usable period or pending burn the preview spans four local travel times
(distance / speed, falling back to a total of 2 time units if unusable).
Regression cases cover F8 escape and capture, second-lap encounters, a burn beyond
two periods, stationary and reversed states, a dirty 8000-unit orbit and both limits.
For a large scene check, press F7 and select Outer Rim Debris. The Sun should be
the system root without a finite sphere; the debris should show one closed orbit.

## Maneuver preview (one node)

F8 -> select Test Traveller -> enable Preview maneuver draft. Use automatic horizon,
set Node epoch 0.5, and try Prograde delta-v 1 (normal/radial-out zero). Press
Predict selected trajectory. The original segmented path remains the no-burn
comparison, a yellow cross marks the future node, and magenta shows the path
after the instantaneous velocity change. Post-burn SOI events are listed as
After burn; the existing white encounter crosses/labels belong to the no-burn path.
Both baseline and post-burn paths use each segment's attracting body as display
frame. A bound, nondegenerate post-burn orbit also has a dim dashed full ellipse
around its body, independent of the short prediction horizon. This is the
osculating two-body orbit, not a guarantee of staying inside that SOI. Solid magenta
is the propagated result; the panel identifies bound/open/radial states and body.
For the F8 fixture, epoch 0.5 and prograde -38 produce a bound planetary ellipse.
Expect a limited baseline and a post-burn repeat with one visible lap.

Node time is absolute simulation epoch and must be strictly in the future.
Only manual mode requires it to be inside the chosen horizon.
The copied simulation coasts through SOI events before
constructing the node frame. Prograde follows attractor-relative velocity,
normal follows r cross v, and radial-out is prograde cross normal (orthogonal
to velocity, not normalized r on an eccentric orbit). Negative values reverse
direction. Values use scene velocity units. Undefined directions, frozen bodies,
gravity sources and parentless bodies are rejected explicitly.

Editing node controls queues a live preview refresh while paused. Updates are
throttled to at most 60 requests per second; pending edits disable arming until validated.
The unchanged no-burn prediction and pre-burn node state are reused during delta-v edits.
Selection changes reset the draft; scene loading clears it. Previewing leaves the
live world unchanged. Interactive node validation has an 8192-call total coast budget;
baseline and post-burn jobs each have their own budgets: 16384 calls / 12289
samples in automatic mode, 1024 calls / 1024 samples in manual mode.
Partial post-burn predictions are labeled. The synchronous reference helper retains
its separate default 128-call coast budget.
Regression tests cover zero impulse, position continuity, velocity changes,
future-relative basis, input rejection, source isolation and undefined planes.

### Viewport node editing

Generate a prediction while paused, then enable Edit node in viewport. Click near
a colored no-burn arc to place/move the node at that arc's time. Picking uses the
rendered body-relative edges and perspective-correct interpolation; the exact
node state is then recomputed by coasting the physics copy to that time. This is
approximate time selection along a sampled chord, not snapping to a spatial point.

The yellow node has green P+/P-, blue N+/N-, and red R+/R- handles. Drag a tip
along its screen direction to adjust that velocity component. The trajectory and
orbit outline update during the drag (up to 60 requests/sec); release requests a final
refresh. Predictions progress cooperatively across frames with a shared adjustable soft
solver budget (0.5 ms/frame by default, configurable from 0.1 to 4 ms). Lower values
favor rendering responsiveness at the cost of forecast completion time. This is a
solver-work target, retaining uncommitted trial state between slices. A solver call
cannot be interrupted, so this is not a hard frame-time guarantee. Snapshot capture,
input invalidation, geometry generation and GPU uploads are outside this timing.
Baseline and planned curves update independently. Intermediate geometry uploads
are throttled to 60 Hz; first and final changes are published immediately.
Paused input invalidation compares reusable numeric snapshots rather than rebuilding
scene JSON each frame. Marker vertex buffers are reused when their data is unchanged.
Runtime check: compare idle FPS before prediction, after completion, and after Clear;
then switch bodies through the hierarchy and viewport and verify the displayed target
name/ID and trajectory. Camera motion should still resize markers correctly.
Zoom-aware drawing tolerance defaults on: at request time it relaxes the user tolerance
to approximately half a pixel at the selected body's camera distance. This affects
curve sampling, not the physics solver or SOI event tolerances. Zero still selects
fixed-time sampling within a patch. In manual mode, use Horizon: one current
orbit for a bound orbit's period.
Regression tests compare sliced and synchronous results, varying per-tick call budgets,
uncommitted samples, work exhaustion, invalid settings and reuse of cached node states.
Handle delta-v per pixel controls sensitivity. Nearly edge-on handles are hidden
(rotate the camera or use numeric fields); undefined radial-plane axes are omitted.
While editing, clicks near a trajectory or handle are reserved for node editing;
clicks elsewhere can select scene objects. Use the hierarchy if an object overlaps
an editing control. Predictions are also gated against the current selection at draw time.
UI windows still receive mouse input. Armed nodes cannot be edited through handles;
cancel first. Draft editing does not arm or execute a maneuver. Store the draft
explicitly to include it in the saved plan.

Frame-display tests cover moving source positions, paired markers, disconnected
patches, transitions exactly at the start, a bound capture outline, and the
perspective time interpolation used for node placement.

### Scheduled execution

After validating the node and impulse while paused, click Arm maneuver
(executes on resume), then resume. Arming locks a copy of the epoch and components;
editing the draft or selecting a different body does not change the armed node.
The panel shows the target ID, remaining time, locked values and execution status.
Cancel armed maneuver prevents execution; cancel before replacing an armed node.
An unfinished or budget-limited forecast does not block a valid node; the panel warns
that later encounters/impacts may be unknown. Pending edits, failed node validation
and reported forecast errors still block arming with a reason.

The live step coasts only as far as the node, allowing SOI events to resolve,
then uses the same basis and impulse helpers as prediction, and advances the
remaining requested time. Partial coast work does not trigger an early burn.
Execution occurs once even at a frame endpoint; a later propagation failure cannot
repeat it. A frame containing the burn can use two bounded solver calls (before
and after); only completed time advances epoch. Failed conversions pause with an
explicit status. Deleting the target cancels the schedule; loading clears it.
There is still no continuous thrust or fuel consumption.

### Saved multi-node plans

Use Store / update draft in plan, New draft, and the selected body's node list.
Edits are drafts until stored; F5 saves only stored pending nodes in the scene's
optional `maneuvers` array. Targets use `targetFileId`, remapped to live entities
on F6 load. Epoch and P/N/R components are retained. Missing plan data means empty.
Malformed plan entries, unknown/non-orbit targets, duplicate body/epoch pairs and
more than 256 nodes reject loading before the current world is cleared. Loaded
plans are always disarmed; scenes containing plans load paused. Existing scene
files and the default-scene startup policy remain unchanged.

Previewing a draft coasts through earlier stored burns on that body before resolving
its frame, then predicts later stored burns after the draft impulse. Selecting a
stored node substitutes its draft (does not double-apply it). Earlier edits therefore
change downstream prediction states. The colored baseline remains no-burn; both
baseline and planned arcs support time picking. Only the active draft has a viewport
handle set; reached stored nodes also have numbered clickable viewport rings in edit
mode. Numbers match their plan-list indices (not persistent IDs). Selecting a ring
loads stored values, replacing unstored edits, and must not also move the draft along
an arc. Handles take priority over rings, which take priority over arcs. Rings are
screen overlays, not depth-tested; unknown/unreached nodes remain list-only. Cross-body planned
burns do not enter this body's preview: maneuver targets cannot be gravity sources.

Arm stored plan explicitly schedules all bodies in chronological order. Arming
validates finite/future unique node data, not a complete forecast; each burn's physical
frame and target are checked at execution. Failure pauses/disarms without consuming
the failed node. Disarming retains pending nodes. Executed nodes are removed and
cannot replay after a mid-plan save. Live work processes at most eight node iterations
per frame, yielding with partial simulation time when necessary. Single-draft arming
is disabled while a stored plan exists, preventing competing schedules. Past nodes
remain editable/deletable and must be rescheduled or removed before arming.

Regression tests compare two-burn prediction/live results with normal and one-step
budgets, and test scene-ID remapping, invalid persistence data and disarming.
Predicted `ManeuverApplied` events preserve exact burn positions and moving reference
origins. Geometry tests verify burn kinks do not create SOI markers or recolor patches;
tests also cover initial-epoch events, clone isolation and horizons ending before burns.
Viewport check: select the earliest stored node, enable Edit node in viewport, wait
for later rings, and click one. Verify the list selection/epoch changes without moving
the node; drag its handles, Store, switch back, and test ImGui capture and offscreen rings.
Runtime check: create/store nodes at 0.5 and 1.2 in F8; edit the first and inspect the
second preview; F5, F6, reselect traveller and verify values; explicitly arm, resume
through both nodes, and verify the pending list empties. Also save after the first
burn, reload, and ensure only the remaining node exists. Check failure/deletion and
close/reopen behavior; the default scene must not be overwritten.

Execution tests compare large-frame, fine-frame and one-interval-budget runs to
the preview, and cover exact node endpoints, cancellation, missing targets and
protection against re-arming an already armed node.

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
limited to prevent crossing the centre. Both Manual-only and Automatic scenes
subdivide these intervals with the same work budget. Manual-only scenes do not
need a designated system root. Budget exhaustion returns partial completed time;
approaching the singularity can eventually produce a numerical-limit pause.
This is not collision detection or impact handling.
Invalid/nonconvergent propagation retains the previous valid state and pauses.
Reverse time is removed. Transition history is diagnostic only
and is cleared on scene load; it is not a replay system.
