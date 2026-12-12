# 🛰️ DX3D Engine — Development Roadmap

## 🚀 Simulator Goals

- [✅] **Initial Sphere of Influence System** — derived radii, translucent debug spheres, and forward-time automatic attractor switching with state-vector conversion. Numerical edge cases and large-scene optimization remain follow-up work.
- [⏳] **Physics & Collisions** — add collision detection and define gameplay/simulation responses for impacts.
- [✅] **Maneuver Nodes & Trajectory Prediction** — preview, store and execute multi-node plans with instantaneous burns and automatic prediction horizons. Continuous thrust and fuel use are future work.
- [⏳] **Visual Presentation** — improve planet models, shaders, lighting, the Sun, visual effects, and the overall appearance of the simulation.

## Camera and frame pacing

Press **F1 → Frame pacing** to compare VSync, the software FPS cap and raw
right-button mouse look. Defaults: VSync off, unlimited FPS, raw mouse off.
With VSync on and the cap set to Unlimited, **Direct VBlank**
waits for the active display before polling input. Uncheck it for standard
DXGI VSync. A software cap or unavailable output also selects standard VSync.
The profiler shows the active path and the average time spent waiting for
DXGI and presenting, excluding the software limiter. For a timer-paced comparison,
disable VSync, uncheck Allow tearing, and set the FPS cap to your refresh rate.
This requests a windowed flip without the tearing flag, not display synchronization.
These are session settings and do not change scene files.
For uncapped benchmarking, turn VSync off and select Unlimited. The Simulation
tab retains the entity counts and CPU timings.

The graph shows the longest frame in each interval over the last three seconds.
It measures time between game-loop iterations, including waits, not GPU time
or display latency. At 180 Hz, one refresh is 5.56 ms. The 1% low is calculated
from the mean duration of the slowest 1% of sampled frames. Changing a setting
resets the history; let it fill before comparing runs.

## Orbital simulation milestone

The simulation uses two-body patched conics. Manual bodies keep their assigned
attractor while continuing to orbit; Automatic travellers switch at moving SOI
boundaries. Gravity sources remain Manual. In the default scene the Sun is the
system root: outside all local spheres, it is the fallback attractor. It has no
parent orbit and therefore no finite SOI sphere to draw. To enable automatic travel,
disable **Eligible gravity source** on the traveller and select **Automatic** in its Inspector.
Other scenes need exactly one parentless gravity source designated as root.

Transitions preserve world position and velocity. Adaptive stepping limits
achieved time warp when its work budget is exhausted; the epoch advances only by
completed simulation time. Reverse time is no longer supported. The `PhysicsModel`
session interface exposes world-space states rather than orbital elements, leaving
room for a future N-body solver, which is not implemented yet. An isolated
prediction backend uses the same patched-conic kernel as live simulation and is
regression-tested against it. While paused, select a traveller and use **Predict
selected trajectory** in SOI Debug to draw its body-relative orbital patches and list
upcoming attractor changes. Partial results are labeled; resuming or changing
physics inputs clears the preview. Cyan/orange/violet segments are anchored around
their attracting bodies at the current scene positions. Paired white transition
markers share an event time, but patches in different frames need not connect.

**Automatic prediction horizon** is on by default. The predictor checks for two
returns to the same position and velocity relative to the same body, drawing just
one clickable lap. An encounter or burn restarts the check. The maneuver preview
looks ahead to later stored burns for this traveller before declaring a repeat.
Open paths get a finite preview. Two returns cannot rule out a later encounter:
turn off automatic horizon to set a specific duration or inspect more revolutions.

**Curve tolerance** controls
adaptive sampling detail (zero selects fixed-time sampling); solver-call and
sample budgets keep predictions bounded. Numbered encounter labels show the
destination and time from prediction start; marker size and labels are adjustable.

**Preview maneuver draft** adds an absolute future node epoch and prograde/normal/
radial-out velocity changes. The original path remains visible; a yellow node and
magenta post-burn path show the alternative. Bound orbits also get a dashed full
ellipse outline (not a promise of remaining inside the SOI). Directions use the attractor-relative
frame at node time. After a successful preview, **Arm maneuver** explicitly
schedules one instantaneous live burn on resume. Time-warp steps split at the node
epoch; **Cancel armed maneuver** prevents execution. Scene loading clears the
single-burn schedule. Continuous thrust and fuel consumption are not implemented yet.

**Store / update draft in plan** commits the draft to a multi-node list for F5/F6
save/load. Select a stored node to edit it, or use **New draft** to add another.
Later-node previews include earlier stored burns; the magenta path also includes
later stored burns for that traveller. The colored baseline remains no-burn.
Use **Arm stored plan (all bodies)** to execute the stored sequence in epoch order,
or select a reached stored node using its **M-numbered viewport ring** while editing.
Only the active draft has direction handles. Ring selection reloads stored values,
so store draft edits before switching nodes. Use **Disarm plan**
to retain its remaining nodes without executing them. Executed
nodes are removed so saving midway cannot replay them. Loading remaps scene-local
target IDs, disarms the plan and pauses scenes containing nodes. Unsaved draft edits
are not part of the plan: store them before saving or arming. F7/startup still use
the protected default scene, not quicksave.

Enable **Edit node in viewport** after prediction to click an arc and place/move
the node, then drag its P/N/R direction handles. The preview updates during dragging
and numeric maneuver edits (up to 60 requests/sec), with a final refresh on release;
numeric controls remain available. Cancel an armed node before viewport editing.
Prediction work is spread across frames with an adjustable soft solver budget
(default 0.5 ms/frame), reusing the
pre-burn state for delta-v edits. Individual solver calls can exceed this target;
it is not a guaranteed frame rate. Zoom-aware drawing tolerance adapts sampling to
scene scale, and manual mode offers a one-orbit preset for bound orbits. The panel
shows solver timing, ongoing work and exhausted budgets. A validated node can be
armed before its entire forecast finishes; partial forecasts explicitly warn that
later encounters may be unknown. Physics/settings errors still block arming.

F8 loads a separate paused encounter demo (save current work first); SOI Debug
shows transitions and failures. F7 restores `default_scene.json`, F6 loads
quicksave, and F5 saves quicksave. Startup still uses the default scene.
See [orbital regression checks and known limits](Tests/README.md).

## 🧱 Core Systems

- [✅] **Logger** — formatted runtime logging used across the engine  
  *(will gain colored console output and file logging later)*  
- [✅] **Base / Common Utilities** — shared engine types, macros, and initialization helpers  
- [✅] **Math Library** — `Vec2`, `Vec3`, `Vec4`, `Matrix4x4`, `Transform` for all math operations  
  *(will expand with quaternions, AABB, frustum, and tangent utilities)*  
- [✅] **Core Framework** — time system and base lifecycle management  
  *(will expose frame stats and fixed-update sync)*  
- [✅] **Input System** — keyboard & mouse via `InputListener`/`InputSystem`  
  *(controller support and key mapping planned)*  

## 🧩 Graphics Backend

- [✅] **Graphics Device** — D3D11 device, swap chain, shader compilation, resource creation  
  *(D3D12 abstraction planned later)*  
- [✅] **Device Context** — rendering commands via deferred contexts  
  *(multi-thread recording later)*  
- [✅] **Swap Chain** — back buffer management and presentation  
- [✅] **Constant Buffers & Pipeline States** — encapsulated shader/pipeline setup  

## 🎨 Rendering Layer

- [✅] **Model Importer (OBJ + MTL)** — parses geometry & materials, generates normals, bounding boxes, and material groups  
  *(later: tangent generation, import settings, binary cache, GLTF/FBX)*  
- [✅] **Material System** — diffuse color + texture loading  
  *(normal/specular/opacity maps planned)*  
- [✅] **Mesh System** — GPU buffers for vertices and indices  
  *(will expand for per-material meshes & instancing)*  
- [✅] **Render System** — frame begin/end, draw submission, per-object rendering  
  *(later: RenderQueue, batching, and post-process passes)*  
- [✅] **Graphics Engine** — orchestrates device, scene, and render system  
  *(multi-camera and settings later)*  
- [✅] **Camera** — free-fly camera handling input & FOV  
  *(zoom, orbit, and cinematic modes planned)*  

## 🌍 Scene & Game Layer

- [✅] **Runtime ECS World** — registry-owned entity lifetime, transforms/hierarchy, rendering, visibility, and orbital simulation data
- [✅] **ECS Scene Serialization** — scene-local IDs, component-based save/load, and simulation-time persistence
- [✅] **ImGui Editor** — ECS hierarchy, inspector, entity picking, drag/drop creation, and deletion
- [✅] **Game Loop** — frame timing and system update orchestration  

## 🧠 Asset Management & Caching (next stage)

- [⏳] **Model Cache** — prevent re-parsing duplicate `.obj` files  
- [⏳] **GPU Mesh Creation** — build vertex/index buffers per material group  
- [⏳] **Asset Manager** — centralized resource registry (links CPU/GPU data)  
- [⏳] **Binary Cache** — store parsed model data as binary blobs for faster reloads  

## ⚙️ Rendering Improvements

- [⏳] **Render Queue / Sorting** — organize draw calls by material & transparency  
- [⏳] **Lighting System** — directional, point, and spot lights with Blinn-Phong shading  
- [⏳] **Frustum Culling** — use AABBs to skip off-screen objects  
- [⏳] **Texture & Sampler Manager** — central texture reuse and sampler caching  
- [⏳] **Deferred / Forward+ Renderer** — G-Buffer, lighting pass, tone mapping  

## 🧱 Importer / Asset Pipeline Extensions

- [⏳] **Tangent Generation** — required for normal maps  
- [⏳] **Import Settings Struct** — per-asset flags (flip UVs, generate normals, etc.)  
- [⏳] **GLTF / FBX Importers** — modern animated & PBR model support  
- [⏳] **Binary Scene Format** — serialized layout for levels and editor use  

## 🧰 Tools & Debugging

- [⏳] **Debug Draw** — wireframe AABB & transform visualization  
- [⏳] **Profiler Overlay** — GPU/CPU timing display & logging  

## 🎮 Game Integration

- [✅] **Component System (ECS)** — entities and ECS-owned scene/runtime state
- [⏳] **Physics Integration** — collision detection and simulation responses
- [✅] **UI Layer / ImGui** — hierarchy, inspector, timeline, asset browser, and profiler overlay
- [⏳] **Game Logic Layer** — scene loading, prefabs, and gameplay scripting  
