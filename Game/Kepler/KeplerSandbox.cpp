#include <Game/Kepler/KeplerSandbox.h>
#include <DX3D/InputSystem/InputSystem.h>
#include <DX3D/Graphics/Rendering/GraphicsEngine.h>
#include <DX3D/Game/Display.h>
#include <DX3D/Core/Logger.h>
#include <DX3D/Game/SceneSerializer.h>
#include <DX3D/Game/SceneEntityFactory.h>
#include <DX3D/Game/CelestialBodyFactory.h>
#include <DX3D/Game/EntityPicker.h>
#include <Game/Editor/KeplerEditor.h>
#include <Game/Editor/ManeuverEditor.h>
#include <imgui.h>
#include <algorithm>
#include <chrono>

namespace dx3d
{
	namespace {
		constexpr auto defaultScene = "default_scene.json";
		constexpr auto quicksave = "quicksave.json";
		constexpr auto encounterDemo = "Tests/Scenes/soi_encounter.json";
		constexpr auto solarDemo = "Tests/Scenes/solar_system_si.json";
	}

	KeplerSandbox::KeplerSandbox(const GameDesc& desc) : Game(desc)
	{
		m_entityFactory = std::make_unique<SceneEntityFactory>(
			m_world.registry,
			m_world.transforms,
			m_world.renderables,
			m_world.names,
			m_world.tags,
			m_world.models,
			m_world.celestialBodies);
		m_celestialBodyFactory = std::make_unique<CelestialBodyFactory>(
			*m_entityFactory,
			m_world.transforms,
			m_world.celestialBodies,
			m_world.orbitSystem);
		m_sphereOfInfluenceVisualizer.init(m_graphicsEngine->getGraphicsDevice());
		m_maneuverEditor = std::make_unique<ManeuverEditor>(m_world, *m_camera, *m_graphicsEngine,
			m_timeController, m_maneuverPlan, m_maneuverExecution);

		m_timeController.SetTimeWarpByIndex(2);
		loadScene(defaultScene);

		auto lights = m_graphicsEngine->getLightManager();
		lights->clear();
		// Editor lighting only for scenes without a star.
		lights->addDirectional({0.f, -1.f, 0.2f}, {1.f, 1.f, 1.f}, 1.2f, true, true);

		m_editor = std::make_unique<KeplerEditor>(*m_entityFactory, *m_celestialBodyFactory,
			m_world.names, m_world.tags, m_world.celestialBodies, m_world.transforms, m_world.renderables,
			m_world.visibility, m_world.orbitSystem, m_timeController, *m_camera, *m_assets,
			m_display.get(), *m_graphicsEngine);
		m_editor->setSolarMap(m_solarMap);
		m_editor->init();
	}

	KeplerSandbox::~KeplerSandbox() {
		m_display->onWindowResized = {};
	}

	void KeplerSandbox::onWindowResized(int width, int height)
	{
		Game::onWindowResized(width, height);
		if (m_editor) m_editor->onWindowResized(width, height);
	}

	void KeplerSandbox::onUpdate(double dt, double /*fdt*/)
	{
		pruneInvalidManeuvers();
		const auto simStart = std::chrono::high_resolution_clock::now();
		advanceSimulation(dt);
		syncOrbitTransforms();

		auto simEnd = std::chrono::high_resolution_clock::now();
		m_metrics.simulationTimeMs = std::chrono::duration<double, std::milli>(simEnd - simStart).count();

		auto transformStart = std::chrono::high_resolution_clock::now();
		m_world.transforms.updateWorldTransforms();
		auto transformEnd = std::chrono::high_resolution_clock::now();
		m_metrics.transformTimeMs = std::chrono::duration<double, std::milli>(transformEnd - transformStart).count();

		syncCameraOrbitTarget();

		m_metrics.activeEntities = m_world.registry.aliveCount();
		m_metrics.orbitCount = m_world.orbitSystem.getRawData().size();
	}

	void KeplerSandbox::pruneInvalidManeuvers()
	{
		if (m_maneuverExecution.status == Simulator::ManeuverExecution::Status::Armed
			&& !m_world.orbitSystem.hasOrbit(m_maneuverExecution.node.entity)) {
			m_maneuverExecution.cancel();
		}

		const auto removed = std::erase_if(m_maneuverPlan.nodes, [this](const auto& node) {
			return !m_world.orbitSystem.hasOrbit(node.entity);
		});
		if (!removed) return;

		if (m_maneuverPlan.armed) {
			m_maneuverPlan.cancel();
			m_timeController.SetPaused(true);
		}
		m_maneuverPlan.message = "Removed nodes whose targets no longer have an orbit. Review the remaining plan.";
		m_maneuverEditor->onPlanPruned();
	}

	void KeplerSandbox::advanceSimulation(double dt)
	{
		m_timeController.Update(dt);
		const double requested = m_timeController.GetScaledDeltaTime(dt);
		if (!(requested > 0.0)) {
			// Paused edits can still invalidate orbital elements and SOI radii.
			m_world.orbitSystem.UpdateAll(0.0, &m_world.transforms);
			return;
		}

		if (m_maneuverPlan.armed) {
			m_lastPhysicsStep = m_maneuverPlan.advance(m_physicsModel, m_world.orbitSystem,
				m_world.transforms, m_world.celestialBodies, requested, m_timeController.Epoch);
		} else {
			m_lastPhysicsStep = m_maneuverExecution.advance(m_physicsModel, m_world.orbitSystem,
				m_world.transforms, m_world.celestialBodies, requested, m_timeController.Epoch);
		}
		// Encounter and burn budgets may have advanced only part of the frame.
		m_timeController.Epoch += m_lastPhysicsStep.advanced;
		if (!m_lastPhysicsStep.error.empty()) m_timeController.SetPaused(true);
	}

	Simulator::OrbitVisualizer& KeplerSandbox::visualizerFor(Entity entity)
	{
		auto [it, inserted] = m_orbitVisualizers.try_emplace(entity.id);
		if (inserted) it->second.init(m_graphicsEngine->getGraphicsDevice());
		return it->second;
	}

	void KeplerSandbox::syncOrbitTransforms()
	{
		m_world.orbitSystem.forEach([this](Entity e, Simulator::OrbitData& orbit) {
			if (m_world.transforms.hasTransform(e)) {
				m_world.transforms.getTransform(e).setPosition(orbit.absoluteWorldPosition);
				m_world.transforms.markTransformDirty(e);
			}
		});
	}

	void KeplerSandbox::onGUI()
	{
		if (m_showProfiler) drawProfiler();
		m_editor->onGUI();
		m_maneuverEditor->onGUI(m_editor->getSelectedEntity(), m_physicsModel, m_lastPhysicsStep);
	}

	void KeplerSandbox::drawProfiler()
	{
		ImGui::SetNextWindowPos(ImVec2(300.0f, 100.0f), ImGuiCond_FirstUseEver);

		ImGui::SetNextWindowSizeConstraints(ImVec2(490, 270), ImVec2(FLT_MAX, FLT_MAX));
		if (ImGui::Begin("Runtime Profiler", &m_showProfiler) && ImGui::BeginTabBar("Profiler tabs"))
		{
			if (ImGui::BeginTabItem("Frame pacing"))
			{
				m_framePacingPanel.draw(m_framePacing, m_frameHistory);
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("Simulation"))
			{
				drawSimulationMetrics();
				ImGui::EndTabItem();
			}
			if (ImGui::BeginTabItem("Textures"))
			{
				auto& mode = m_graphicsEngine->getRenderSystem().mipMode;
				int index = static_cast<int>(mode);
				if (ImGui::Combo("Mip sampling", &index, "Automatic\0Force mip 0\0Show levels\0"))
					mode = static_cast<RenderSystem::MipMode>(index);
				ImGui::TextWrapped("Color map: blue 0 (full size), cyan 2, green 4, yellow 6, red 8+. Intermediate colors blend levels.");
				ImGui::EndTabItem();
			}
			ImGui::EndTabBar();
		}
		ImGui::End();
	}

	void KeplerSandbox::drawSimulationMetrics()
	{
		ImGui::Text("Active Entities: %zu", m_metrics.activeEntities);
		ImGui::Text("Active Orbits: %zu", m_metrics.orbitCount);
		ImGui::Text("Draw Calls (Orbits): %zu", m_metrics.drawCalls);
		ImGui::Separator();
		ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "Simulation Time: %.3f ms", m_metrics.simulationTimeMs);
		ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "Transform Sync: %.3f ms", m_metrics.transformTimeMs);
		ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "Render Dispatch: %.3f ms", m_metrics.renderBuildTimeMs);
	}

	void KeplerSandbox::onDrawDebug(DeviceContext& ctx, const DirectX::XMFLOAT4X4& view, const DirectX::XMFLOAT4X4& proj)
	{
		auto renderStart = std::chrono::high_resolution_clock::now();
		m_metrics.drawCalls = 0;
		if (m_camera->isFlight()) {
			// Keep asset previews, but no orbital overlays or maneuver handles.
			m_editor->onDrawDebug(ctx, view, proj);
			m_metrics.renderBuildTimeMs = 0;
			return;
		}

		m_world.orbitSystem.forEach([this, &ctx, &view, &proj](Entity e, Simulator::OrbitData& orbit) {
			if (orbit.ParentEntity.isNull()) return;
			auto& visualizer = visualizerFor(e);
			// GUI edits can mark an orbit dirty after the simulation update.
			const double pixel = m_camera->isMap()
				? m_camera->worldPerPixel(orbit.absoluteWorldPosition, ImGui::GetIO().DisplaySize.y) : 0;
			visualizer.update(m_graphicsEngine->getGraphicsDevice(), orbit, pixel);
			// Hide parent-scale paths once the chord error would dominate a close-up.
			if (m_camera->isMap() && orbit.Eccentricity < 1.0 &&
				pixel > 0 && orbit.SemiMajorAxis > pixel * Simulator::OrbitVisualizer::maxRadiusPixels) return;
			visualizer.draw(ctx, view, proj, orbit, m_camera->renderSpace());
			++m_metrics.drawCalls;
		});

		m_graphicsEngine->beginSphereOfInfluenceDebugPass(ctx);
		if (m_maneuverEditor->showSoi()) {
			m_world.orbitSystem.forEach([this, &ctx, &view, &proj](Entity e, Simulator::OrbitData& orbit) {
				if (!m_world.celestialBodies.has(e) || !m_world.celestialBodies.get(e).providesGravity
					|| !(orbit.SphereOfInfluenceRadius > 0.0)) return;
				// A surrounding debug shell would tint the entire close-up map.
				if (m_camera->isMap() && Vec3d::Distance(m_camera->getPosition(), orbit.absoluteWorldPosition)
					< orbit.SphereOfInfluenceRadius) return;
				m_sphereOfInfluenceVisualizer.draw(ctx, view, proj, orbit.absoluteWorldPosition,
					m_camera->renderSpace(), orbit.SphereOfInfluenceRadius, {0.15f, 0.55f, 1.0f, 0.12f});
			});
		}

		m_graphicsEngine->beginLineDebugPass(ctx);
		m_maneuverEditor->drawViewport(m_editor->getSelectedEntity(), ctx, view, proj);
		auto renderEnd = std::chrono::high_resolution_clock::now();
		m_metrics.renderBuildTimeMs = std::chrono::duration<double, std::milli>(renderEnd - renderStart).count();

		m_editor->onDrawDebug(ctx, view, proj);
		if (m_camera->isMap()) m_solarMap.drawMarkers(m_world, *m_camera, m_editor->getSelectedEntity());
	}

	void KeplerSandbox::syncCameraOrbitTarget() {
		Entity selectedEntity = m_editor->getSelectedEntity();
		if (m_camera->isFlight()) {
			const Entity target = m_solarMap.flightTarget();
			if (m_world.registry.isValid(target) && m_world.transforms.hasTransform(target))
				m_camera->setOrbitTarget(m_world.transforms.getWorld(target).position);
			else
				m_editor->setSelectedEntity(m_solarMap.returnFromFlight(m_world, *m_camera));
			return;
		}
		if (m_camera->isMap()) {
			if (m_camera->isOrbiting()) m_solarMap.follow(m_world, *m_camera, selectedEntity);
			return;
		}
		if (!selectedEntity.isNull() && m_camera->isOrbiting()) {
			if (m_world.orbitSystem.hasOrbit(selectedEntity) && m_world.transforms.hasTransform(selectedEntity)) {
				m_camera->setOrbitTarget(m_world.transforms.getWorld(selectedEntity).position);
			}
			else if (m_world.transforms.hasTransform(selectedEntity)) {
				m_camera->setOrbitTarget(m_world.transforms.getTransform(selectedEntity).getPosition());
			}
		}
	}

	void KeplerSandbox::onMouseDown(int button)
	{
		if (button != 0 || ImGui::GetIO().WantCaptureMouse || m_maneuverEditor->capturesMouse()) return;
		auto mouseState = InputSystem::get()->getMouseState();
		if (m_camera->isMap()) {
			const auto marker = m_solarMap.pickMarker(static_cast<float>(mouseState.coords.x), static_cast<float>(mouseState.coords.y));
			if (!marker.isNull() && m_world.registry.isValid(marker)) {
				m_editor->setSelectedEntity(marker);
				return;
			}
		}
		int width = m_display->getClientWidth();
		int height = m_display->getClientHeight();

		DirectX::XMVECTOR dir;
		dx3d::Vec3d origin;
		m_camera->screenPointToRay(mouseState.coords.x, mouseState.coords.y, width, height, origin, dir);

		const Entity pickedEntity = EntityPicker::pickEntity(
			m_world.transforms,
			m_world.renderables,
			origin,
			dir,
			m_camera->renderSpace());

		m_editor->setSelectedEntity(pickedEntity);
	}

	void KeplerSandbox::deleteSelection()
	{
		const auto selected = m_editor->getSelectedEntity();
		if (selected.isNull() || !m_world.destroyEntity(selected)) return;

		m_editor->setSelectedEntity(Entity::Null);
		if (m_camera->isFlight()) syncCameraOrbitTarget();
		else m_camera->setOrbitMode(false);
		std::erase_if(m_orbitVisualizers, [this](const auto& entry) {
			return !m_world.registry.isValid(Entity(entry.first));
		});
	}

	void KeplerSandbox::toggleOrbitCamera()
	{
		const bool orbit = !m_editor->getSelectedEntity().isNull() && !m_camera->isOrbiting();
		if (orbit && m_camera->isMap()) {
			m_solarMap.follow(m_world, *m_camera, m_editor->getSelectedEntity(), true);
			return;
		}
		m_camera->setOrbitMode(orbit);
		if (orbit) syncCameraOrbitTarget();
	}

	SceneSerializer KeplerSandbox::sceneSerializer()
	{
		SceneSerializer serializer(m_world.registry, m_world.transforms, m_world.renderables,
			m_world.names, m_world.tags, m_world.models, m_world.celestialBodies, m_world.orbitSystem,
			m_timeController, *m_assets);
		serializer.setManeuverPlan(m_maneuverPlan);
		return serializer;
	}

	void KeplerSandbox::loadScene(const char* path)
	{
		if (!sceneSerializer().Deserialize(path)) {
			DX3D_LOG_ERROR("Failed to load {}. File may be missing or in the deprecated format.", path);
			return;
		}

		// Startup runs before KeplerEditor exists. The loaded plan is retained,
		// but no execution, forecast, or viewport interaction crosses scenes.
		m_solarMap.reset();
		m_camera->leaveMap();
		Entity selected;
		if (m_world.orbitSystem.units() == Simulator::UnitSystem::SI) {
			selected = SolarMap::initialTarget(m_world);
			if (!selected.isNull()) m_solarMap.follow(m_world, *m_camera, selected);
			else m_camera->focusMap({}, 1);
		} else {
			m_camera->setOrbitMode(false);
		}
		if (m_editor) m_editor->setSelectedEntity(selected);
		m_maneuverEditor->resetScene();
		m_maneuverExecution = {};
		m_physicsModel.recentTransitions.clear();
		m_lastPhysicsStep = {};
		m_orbitVisualizers.clear();
		m_world.orbitSystem.forEach([this](Entity e, Simulator::OrbitData&) { visualizerFor(e); });
		DX3D_LOG_INFO("Scene loaded from {}", path);
	}

	void KeplerSandbox::onKeyDown(int key)
	{
		if (ImGui::GetIO().WantTextInput) return;
		switch (key) {
		case 'M':
			if (ImGui::GetDragDropPayload()) break;
			if (m_camera->isFlight()) {
				m_editor->setSelectedEntity(m_solarMap.returnFromFlight(m_world, *m_camera));
			} else if (m_solarMap.enterFlight(m_world, *m_camera, m_editor->getSelectedEntity())) {
				m_maneuverEditor->cancelViewportInteraction();
				m_editor->setSelectedEntity(m_solarMap.flightTarget());
			}
			break;
		case VK_HOME:
			if (m_camera->isFlight()) m_solarMap.focusFlight(m_world, *m_camera);
			if (m_camera->isMap())
				m_solarMap.follow(m_world, *m_camera, m_editor->getSelectedEntity(), true);
			break;
		case VK_END:
			if (m_camera->isMap()) {
				const Entity root = m_solarMap.overview(m_world, *m_camera);
				if (!root.isNull()) m_editor->setSelectedEntity(root);
			}
			break;
		case VK_BACK:
			if (m_camera->isMap() && m_world.orbitSystem.hasOrbit(m_editor->getSelectedEntity())) {
				const Entity parent = m_world.orbitSystem.getOrbit(m_editor->getSelectedEntity()).ParentEntity;
				if (!parent.isNull()) {
					m_editor->setSelectedEntity(parent);
					m_solarMap.follow(m_world, *m_camera, parent, true);
				}
			}
			break;
		case VK_INSERT:
			if (!ImGui::GetIO().WantCaptureKeyboard) m_editor->openCelestialBodyCreationWindow();
			break;
		case VK_DELETE:
			if (!ImGui::GetIO().WantCaptureKeyboard) deleteSelection();
			break;
		case 'F':
			if (!m_camera->isFlight()) toggleOrbitCamera();
			break;
		case 'P': m_timeController.SetPaused(!m_timeController.IsPaused()); break;
		case VK_OEM_PERIOD: m_timeController.IncreaseWarp(); break;
		case VK_OEM_COMMA: m_timeController.DecreaseWarp(); break;
		case VK_F1: m_showProfiler = !m_showProfiler; break;
		case VK_F5:
			if (sceneSerializer().Serialize(quicksave)) {
				DX3D_LOG_INFO("Quick saved to quicksave.json");
			}
			break;
		case VK_F6: loadScene(quicksave); break;
		case VK_F7: loadScene(defaultScene); break;
		case VK_F8: loadScene(encounterDemo); break;
		case VK_F9: loadScene(solarDemo); break;
		}
	}

	void KeplerSandbox::stressTest()
	{
		constexpr int NUM_PLANETS = 0;

		Entity sunEntity = Entity::Null;
		for (Entity entity : m_world.names.getRawEntities()) {
			if (m_world.names.get(entity).name == "Sun") {
				sunEntity = entity;
				break;
			}
		}
		auto planetModel = m_assets->getModel("sphere.obj");

		if (!sunEntity.isNull() && planetModel && NUM_PLANETS > 0)
		{
			DX3D_LOG_INFO("Spawning {} stress test planets...", NUM_PLANETS);
			const double G = Simulator::defaultGravityConstant(m_world.orbitSystem.units());
			double M = 1000000.0;

			for (int i = 0; i < NUM_PLANETS; ++i)
			{
				Transform transform;
				transform.setScale(DirectX::XMFLOAT3(2.0f, 2.0f, 2.0f));
				const Entity entity = m_entityFactory->createRenderableEntity(
					"StressPlanet_" + std::to_string(i),
					"sphere.obj",
					planetModel,
					transform);

				double R = 150.0 + (i * 8.0);
				double V = std::sqrt((G * M) / R);

				Simulator::OrbitData orbit;
				orbit.ParentEntity = sunEntity;
				orbit.AttractorMass = M;
				orbit.BodyMass = 1.0;
				orbit.GravConst = G;

				orbit.positionRelativeToAttractor = { R, 0.0, 0.0 };
				orbit.velocityRelativeToAttractor = { 0.0, 0.0, V };

				orbit.elementsDirty = true;
				orbit.visualDirty = true;

				m_world.orbitSystem.assignOrbitToEntity(entity, orbit);

				m_orbitVisualizers[entity.id].init(m_graphicsEngine->getGraphicsDevice());
			}
		}
	}
}
