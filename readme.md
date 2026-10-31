# 🛰️ DX3D Engine — Development Roadmap

## 🚀 Simulator Goals

- [✅] **Initial Sphere of Influence System** — derived radii, translucent debug spheres, and forward-time automatic attractor switching with state-vector conversion. Numerical edge cases and large-scene optimization remain follow-up work.
- [⏳] **Physics & Collisions** — add collision detection and define gameplay/simulation responses for impacts.
- [⏳] **Maneuver Nodes & Trajectory Prediction** — calculate the resulting orbit when thrust is applied at a chosen position and time, in the style of Kerbal Space Program.
- [⏳] **Visual Presentation** — improve planet models, shaders, lighting, the Sun, visual effects, and the overall appearance of the simulation.

## Orbital simulation milestone

The simulation uses two-body patched conics. Manual bodies keep their assigned
attractor while continuing to orbit; Automatic travellers switch at moving SOI
boundaries. Gravity sources remain Manual. To enable automatic travel, designate
one parentless gravity source as the system root, then disable **Eligible gravity
source** on the traveller and select **Automatic** in its Inspector.

Transitions preserve world position and velocity. Adaptive stepping limits
achieved time warp when its work budget is exhausted; the epoch advances only by
completed simulation time. Reverse time is no longer supported. The `PhysicsModel`
session interface exposes world-space states rather than orbital elements, leaving
room for a future N-body solver, which is not implemented yet. An isolated
prediction backend uses the same patched-conic kernel as live simulation and is
regression-tested against it. While paused, select a traveller and use **Predict
selected trajectory** in SOI Debug to draw its segmented world-space path and list
upcoming attractor changes. Partial results are labeled; resuming or changing
physics inputs clears the preview. Cyan/orange/violet segments meet at exact
transition positions, marked by white crosses. **Curve tolerance** controls
adaptive sampling detail (zero selects fixed-time sampling); solver-call and
sample budgets keep predictions bounded. Numbered encounter labels show the
destination and time from prediction start; marker size and labels are adjustable.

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
