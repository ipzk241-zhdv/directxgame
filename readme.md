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

## Materials and single-entity prefabs

The Asset Browser has **Models**, **Materials** and **Prefabs** tabs.
Try **Prefabs → Ocean World** for a ready-made body. It spawns without an orbit.

1. Drag a model into the viewport. Drop **Ocean** or **Rust** onto it, or drag
   the material into **Inspector → Render Component → Material override**.
   **Restore imported materials** removes the override for just that entity.
2. Select the entity, click **Save selected as prefab** in the Asset Browser
   and choose a unique name. This creates a file under `DX3D/Assets/Prefabs`.
3. Drag the new prefab into the viewport. Each drop creates an independent entity
   at the preview position. The preset includes the model, material reference,
   local rotation and scale, tag, visibility, shadow flag and optional body mass,
   radius and gravity flag. It does not copy children, parents, orbits, maneuvers,
   system-root status or the original position.

In **Inspector → Render Component**, create a white material with **New material**
or edit an assigned material. Changes preview on every object using that asset.
Switching selection keeps unsaved edits in memory. **Save shared** writes the
material file; **Revert** restores the last saved appearance. **Save as copy**
writes a new file, assigns it to the selected entity and rolls back the shared
preview everywhere else. F5 and prefab saves save references, not material edits.
Changing the shader of a material shared by multiple objects opens a choice:
name a copy to change just this object, or choose **Switch all (shared)**.
For centered, uniformly scaled planets, **Smooth sphere** uses radial normals
instead of the imported face normals. Turn it off on non-spherical models.

Standalone files in `DX3D/Assets/Materials/*.mat.json` use `albedo` (RGB values
from 0 to 1), optional `roughness` and `metallic` (0 to 1), and an optional
`texture` path relative to the material file. `unlit` bypasses scene lighting;
`emission` (0–16) adds self-illumination tinted by the base color. Neither
creates a light source or a halo. An override replaces all imported
material slots on that entity. The mesh and imported materials remain unchanged.
**Refresh** rescans filenames; restart to reload an edited material already in use.
Scene saves store the material filename, not a link to the source prefab.

## Planet surfaces

Drag **Verdant**, **Cinder** or **Amber** from the Prefabs tab. All three
use the same unit-radius `planet.obj` (96 longitude segments, 48 latitude
segments). Their 2048 × 1024 maps are baked assets, not terrain generated
during play. Verdant's second map makes the sea smoother than the land.

Verdant also uses **Atmosphere** under **Smooth sphere** on a lit Basic material.
Strength zero disables it. **Sky tint** colors the grazing-angle surface haze
and outer halo. **Halo width** is a fraction of the projected radius. Both
follow star and directional lighting; this is an artistic approximation, not
a volumetric atmosphere or an eclipse simulation.

Use **F1 → Textures** to check filtering. **Automatic** blends neighboring
mips according to the texture footprint of each pixel. **Show levels** displays
the color map's LOD (blue 0, cyan 2, green 4, yellow 6, red 8+).
**Force mip 0** samples the original color and roughness maps at all distances.
Switch back to Automatic after comparing shimmer during camera motion.

To use your own maps, put PNG or JPEG files directly in `DX3D/Assets/Textures`,
click **Refresh**, and select a Basic material in the Inspector. For a planet,
use a 2:1 longitude/latitude map and enable **Smooth sphere**. **Color map**
multiplies the albedo tint (white preserves the original colors). **Rough. map**
multiplies roughness by the image's red channel (black = smooth, white = full
slider value). Choose **None** to clear a slot. Save the material separately
from the scene. Paths in `texture` and `roughnessMap` are relative to the material.

The optional C++20 baker uses Windows Imaging Component. From an x64 Visual
Studio developer prompt in the repository root, run the following **only to
regenerate** the mesh and four supplied PNGs; it replaces those five files:

```bat
cl /std:c++20 /O2 /EHsc Tools\BakePlanets.cpp windowscodecs.lib ole32.lib
BakePlanets.exe
```

## Star surfaces and glow

Drag **Prefabs → Sun** into the viewport, or assign **Materials → Sun** to a
centered sphere with uniform scale. The prefab does not replace the existing
system root. The default scene is unchanged.

Every enabled render component with a Star material emits light from its world
position, even outside the camera view. Its albedo tints the light. Each star's
**Starlight** controls are independent of the shared material: **Intensity** sets
near-field strength and **Half distance** sets the distance in scene units at
which strength halves. The shader uses `intensity / (1 + (distance / halfDistance)²)`.
Defaults are 4 and 4000. Scenes and prefabs preserve custom values in `starLight`.
Emission and glow change appearance only. Setting intensity to zero leaves the
star visible but darkens its surroundings. Hiding it removes it as a source.

The sandbox uses its old directional light only when there are no enabled stars.
Multiple stars contribute together. Surface normals create day and night sides;
stars do not yet cast shadows through other objects (eclipses).

The **Star** shader replaces Basic lighting with three layers of animated
3D noise anchored to the mesh. It uses real time, independent of orbital time
warp. The shader fades fine detail at a distance and darkens the edge of the
disk. Albedo sets the tint and emission controls surface brightness. Star
materials ignore diffuse textures, roughness, metallic and the Basic unlit flag.

After the opaque objects and sky, each visible glowing star draws an additive,
depth-tested quad. **Glow** (0–2, zero disables it) sets halo brightness;
**Glow width** (0.1–3) controls how many projected star radii the halo extends
beyond the disk. This is a local halo, not full-screen bloom. In material JSON
the fields are `"shader": "Star"`, `glow`, and `glowWidth`. Omitting the shader
selects Basic.

## Starfield

The background is a procedural sky, not a real star catalog or a set of ECS entities.
On first launch, the engine generates 16,000 directions from seed 42. Six jobs each
paint one 2048 × 2048 cubemap face from that shared list. A star near an edge can
appear on both adjoining faces without either job writing to the other's pixels.

The six RGBA8 faces are cached in `Cache/Starfield/sky.bin` (96 MiB plus a header).
Missing, truncated or incompatible files are rebuilt automatically. Delete this file
with the game closed to force a fresh bake. When changing the generator's appearance,
bump the cache version in `StarfieldCache.cpp`.

At startup the renderer uploads the cube and generates smaller mip levels for filtering
(about 128 MiB total GPU memory). Each frame, `Skybox.hlsl` samples it with camera
rotation and projection, ignoring translation. One full-screen triangle fills untouched
depth behind opaque models, before orbit lines, SOI volumes and UI.

### Camera depth

The default camera uses infinite reversed-Z with a D32_FLOAT buffer. Depth is
0.1 divided by forward distance in render units: the near plane maps to 1 and
distant objects approach 0. The sky fills pixels still at zero. There is no far
cutoff when zooming in on a small object beside a planet. Finite projections
remain available, and shadow maps still use ordinary depth (clear to 1, keep
smaller depths). This does not change physical sizes or orbital precision.

## Physical units and scene compatibility

The scene determines the physical units. Map zoom, camera distance and UI formatting
must never rescale an orbital state. See [PhysicalUnits.h](Game/Simulation/PhysicalUnits.h).

- **V3** (default and F8): existing scene units, including per-orbit gravity
  constants. Saves remain V3. The timeline reports scene units, not Earth days.
- **V4**: `simulation.unitSystem` must be `"SI"`. Positions and physical radii
  are metres, mass is kg, velocity and maneuver delta-v are m/s, and angles are
  radians. Epochs, durations and periods are seconds from the scene's time origin;
  1× advances one simulated second per elapsed second. Days are a display conversion.
  Gravity uses one SI constant for all bodies, including creation previews and predictions.

A V4 orbit stores a parent ID, relative Cartesian position and velocity (world axes),
switching/freeze settings and display metadata. Parentless vectors are world-relative.
Physical masses and radii belong to the celestial body components. The loader rebuilds
orbital elements, SOIs and world positions. Changing a V3 version number is **not**
a unit conversion. No supplied gameplay scene is rescaled automatically.

### F9 — Solar map

Save any edits first. **F9** loads [a separate paused SI scene](Tests/Scenes/solar_system_si.json)
with the Sun, Earth, Moon and an automatic probe in a 400 km orbit. The radii and
distances are physical, but the orbits are idealized circular patched conics and
the surfaces use illustrative Verdant and Cinder materials, not geographic maps.

- Select a body in the hierarchy or click its ring or name to follow it.
  **Home** frames the selection, **Backspace** follows its orbital parent and
  **End** frames the system around its root. Overlapping bodies get separate labels.
  Drag with RMB to orbit and use the wheel to zoom. **F** toggles free movement
  and follow for the selected body. **P** resumes; comma/period change time warp.
- **F5/F6** save/load the active scene via quicksave. **F7** restores the default
  scene and **F8** loads the original SOI demo. Leaving the map restores the prior
  camera pose. F9 does not change the startup scene.

**M — Flight / Map** (SI scenes only). Try **F9 → M** to see the 2 m radius
Probe from 8 m away with Earth behind it. Select a specific traveller or model
on the map first to follow it. For a gravity source the camera prefers its first
directly orbiting traveller, falling back to the body itself.

- Hold RMB to orbit, scroll to zoom, or press **Home** to reset framing.
  **P** and time warp work as on the map. The camera follows translation, not
  spacecraft rotation. The initial view looks toward the parent, not continuously.
- Flight uses one render unit per metre and hides paths, encounter markers,
  SOI shells and map labels. Inspector clicks do not transfer the camera lock.
- Press **M** again to restore map selection, orientation, zoom and follow mode.
  A tracked map target is shown at its current position. Camera state is not saved
  in scene files. Switching views does not pause or rewind the simulation.

Drag a model or prefab into the viewport to place it at the focus plane or in
front of an object under the cursor. The map preserves the authored dimensions
and camera view, even for metre-sized assets. Press **Home** to inspect the new
selection. Material drops also accept small-object labels. Dropping over editor
panels does not spawn an object.

Closed map orbits use cached tiers of 64–8192 segments based on projected radius.
With zoom-aware tolerance on, a paused forecast resamples after a factor-of-two
change in tolerance and 150 ms of settled zoom. This changes drawing detail, not
the live simulation or stored maneuvers.

[RenderSpace](DX3D/Include/DX3D/Math/RenderSpace.h) subtracts the camera origin in
double precision before converting to render units. The follow camera keeps its
target 200 render units away by varying metres per unit. Models, trajectories,
light ranges, SOIs and picking use this scale; physical state never changes with
zoom. The map skips enclosing SOI shells and excessively large parent orbit lines
in close-up. Rings are UI indicators, not enlarged models or collision shapes.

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

- [✅] **Job system** — the game starts workers before graphics initialization and joins them on shutdown.
  Dispatch schedules one callback per group; the main thread helps drain the queue at `Wait()`.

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
  *(large non-instanced batches record on separate worker contexts)*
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
