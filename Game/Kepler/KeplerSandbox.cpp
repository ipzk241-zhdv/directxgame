#include <Game/Kepler/KeplerSandbox.h>
#include <DX3D/InputSystem/InputSystem.h>
#include <DX3D/Graphics/Rendering/GraphicsEngine.h>
#include <DX3D/Game/Display.h>
#include <DX3D/Core/Logger.h>
#include <DX3D/Math/Vec3d.h>
#include <Game/Editor/HierarchyPanel.h>
#include <Game/Editor/InspectorPanel.h>
#include <Game/Editor/TimelinePanel.h>
#include <Game/Editor/AssetBrowserPanel.h>
#include <Game/Components/OrbitComponent.h>
#include <Game/Components/OrbitVisualizerComponent.h>
#include <DX3D/Game/SceneSerializer.h>
#include <DX3D/Game/EntityPicker.h>
#include <imgui.h>
#include <algorithm>

namespace dx3d
{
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
		m_timeController.SetTimeWarpByIndex(2);
		// Start from the protected default scene; quicksave remains experimental.
		this->onKeyDown(VK_F7);
		auto lights = m_graphicsEngine->getLightManager();
		lights->clear();
		lights->addDirectional(DirectX::XMFLOAT3(0.f, -1.f, 0.2f), DirectX::XMFLOAT3(1.f, 1.f, 1.f), 1.2f, true);

		m_editor = std::make_unique<KeplerEditor>(*m_entityFactory, *m_celestialBodyFactory, m_world.names, m_world.tags, m_world.celestialBodies, m_world.transforms, m_world.renderables, m_world.visibility, m_world.orbitSystem, m_timeController, *m_camera, *m_assets, m_display.get(), *m_graphicsEngine);
		m_editor->init();
	}

	KeplerSandbox::~KeplerSandbox() = default;

	void KeplerSandbox::onWindowResized(int width, int height)
	{
		Game::onWindowResized(width, height);
		m_editor->onWindowResized(width, height);
	}

	void KeplerSandbox::onUpdate(double dt, double fdt)
	{
		auto simStart = std::chrono::high_resolution_clock::now();
		m_timeController.Update(dt);
		double scaledDt = m_timeController.GetScaledDeltaTime(dt);

		if (scaledDt > 0.0) {
			m_lastPhysicsStep = m_physicsModel.advance(m_world.orbitSystem, m_world.transforms,
				m_world.celestialBodies, scaledDt, m_timeController.Epoch);
			m_timeController.Epoch += m_lastPhysicsStep.advanced;
			if (!m_lastPhysicsStep.error.empty()) m_timeController.SetPaused(true);
		} else {
			m_world.orbitSystem.UpdateAll(0.0, &m_world.transforms);
		}

		m_world.orbitSystem.forEach([this](Entity e, Simulator::OrbitData& orbit) {
			if (m_world.transforms.hasTransform(e)) {
				m_world.transforms.getTransform(e).setPosition(orbit.absoluteWorldPosition);
				m_world.transforms.markTransformDirty(e);
			}
			auto [it, inserted] = m_orbitVisualizers.try_emplace(e.id);
			if (inserted) {
				it->second.init(m_graphicsEngine->getGraphicsDevice());
			}
			it->second.update(m_graphicsEngine->getGraphicsDevice(), orbit);
			});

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

	void dx3d::KeplerSandbox::onGUI()
	{
		if (m_showProfiler)
		{
			ImGui::SetNextWindowPos(ImVec2(300.0f, 100.0f), ImGuiCond_FirstUseEver);

			if (ImGui::Begin("Runtime Profiler", &m_showProfiler))
			{
				ImGui::Text("Active Entities: %zu", m_metrics.activeEntities);
				ImGui::Text("Active Orbits: %zu", m_metrics.orbitCount);
				ImGui::Text("Draw Calls (Orbits): %zu", m_metrics.drawCalls);
				ImGui::Separator();
				ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "Simulation Time: %.3f ms", m_metrics.simulationTimeMs);
				ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "Transform Sync: %.3f ms", m_metrics.transformTimeMs);
				ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "Render Dispatch: %.3f ms", m_metrics.renderBuildTimeMs);
			}
			ImGui::End();
		}

		m_editor->onGUI();
		ImGui::SetNextWindowSize(ImVec2(430, 240), ImGuiCond_FirstUseEver);
		if (ImGui::Begin("SOI Debug")) {
			ImGui::Checkbox("Show SOI spheres", &m_showSoi);
			ImGui::TextWrapped("F8 loads the paused encounter demo (save current work first). F7 restores default_scene.");
			ImGui::TextWrapped("Select a parentless gravity source as system root. For a traveller, disable Eligible gravity source and choose Automatic.");
			if (m_lastPhysicsStep.limited) ImGui::TextWrapped("Warp limited by encounter work budget; epoch tracks completed time only.");
			if (!m_lastPhysicsStep.error.empty()) ImGui::TextWrapped("%s", m_lastPhysicsStep.error.c_str());
			if (ImGui::Button("Clear transition history")) m_physicsModel.recentTransitions.clear();
			for (auto it = m_physicsModel.recentTransitions.rbegin(); it != m_physicsModel.recentTransitions.rend(); ++it) {
				auto name = [this](Entity e) { return m_world.names.has(e) ? m_world.names.get(e).name : std::string("None/deleted"); };
				ImGui::TextWrapped("%.6f: %s [%u]: %s -> %s", it->epoch, name(it->entity).c_str(), it->entity.id,
					name(it->from).c_str(), name(it->to).c_str());
			}
		}
		ImGui::End();
	}

	void KeplerSandbox::onDrawDebug(DeviceContext& ctx, const DirectX::XMFLOAT4X4& view, const DirectX::XMFLOAT4X4& proj)
	{
		auto renderStart = std::chrono::high_resolution_clock::now();
		m_metrics.drawCalls = 0;

		m_world.orbitSystem.forEach([this, &ctx, &view, &proj](Entity e, Simulator::OrbitData& orbit) {
			if (orbit.ParentEntity != dx3d::Entity::Null)
			{
				auto [it, inserted] = m_orbitVisualizers.try_emplace(e.id);
				if (inserted) {
					it->second.init(m_graphicsEngine->getGraphicsDevice());
				}
				it->second.update(m_graphicsEngine->getGraphicsDevice(), orbit);
				it->second.draw(ctx, view, proj, orbit, m_camera->getPosition());
				m_metrics.drawCalls++;
			}
			});

		m_graphicsEngine->beginSphereOfInfluenceDebugPass(ctx);
		m_world.orbitSystem.forEach([this, &ctx, &view, &proj](Entity e, Simulator::OrbitData& orbit) {
			if (m_showSoi && m_world.celestialBodies.has(e) && m_world.celestialBodies.get(e).providesGravity
				&& orbit.SphereOfInfluenceRadius > 0.0) {
				m_sphereOfInfluenceVisualizer.draw(
					ctx,
					view,
					proj,
					orbit.absoluteWorldPosition,
					m_camera->getPosition(),
					orbit.SphereOfInfluenceRadius,
					DirectX::XMFLOAT4(0.15f, 0.55f, 1.0f, 0.12f));
			}
			});

		m_graphicsEngine->beginLineDebugPass(ctx);
		auto renderEnd = std::chrono::high_resolution_clock::now();
		m_metrics.renderBuildTimeMs = std::chrono::duration<double, std::milli>(renderEnd - renderStart).count();

		m_editor->onDrawDebug(ctx, view, proj);
	}

	void KeplerSandbox::syncCameraOrbitTarget() {
		Entity selectedEntity = m_editor->getSelectedEntity();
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
		if (ImGui::GetIO().WantCaptureMouse) return;

		if (button == 0)
		{
			auto mouseState = InputSystem::get()->getMouseState();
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
				m_camera->getPosition());

			m_editor->setSelectedEntity(pickedEntity);
		}
	}

	void KeplerSandbox::onKeyDown(int key)
	{
		if (key == VK_INSERT && !ImGui::GetIO().WantCaptureKeyboard)
		{
			m_editor->openCelestialBodyCreationWindow();
		}

		if (key == VK_DELETE && !ImGui::GetIO().WantCaptureKeyboard)
		{
			const Entity selectedEntity = m_editor->getSelectedEntity();
			if (!selectedEntity.isNull() && m_world.destroyEntity(selectedEntity)) {
				m_editor->setSelectedEntity(Entity::Null);
				m_camera->setOrbitMode(false);

				for (auto it = m_orbitVisualizers.begin(); it != m_orbitVisualizers.end();) {
					if (!m_world.registry.isValid(Entity(it->first))) {
						it = m_orbitVisualizers.erase(it);
					}
					else {
						++it;
					}
				}
			}
		}

		if (key == 'F')
		{
			Entity selectedEntity = m_editor->getSelectedEntity();
			if (!selectedEntity.isNull())
			{
				bool isOrbiting = !m_camera->isOrbiting();
				m_camera->setOrbitMode(isOrbiting);

				if (isOrbiting) {
					syncCameraOrbitTarget();
				}
			}
			else
			{
				m_camera->setOrbitMode(false);
			}
		}
		if (key == VK_OEM_PERIOD)
		{
			m_timeController.IncreaseWarp();
		}
		if (key == VK_OEM_COMMA)
		{
			m_timeController.DecreaseWarp();
		}
		if (key == 'P')
		{
			m_timeController.SetPaused(!m_timeController.IsPaused());
		}

		if (key == VK_F5)
		{
			SceneSerializer serializer(m_world.registry, m_world.transforms, m_world.renderables, m_world.names, m_world.tags, m_world.models, m_world.celestialBodies, m_world.orbitSystem, m_timeController, *m_assets);
			if (serializer.Serialize("quicksave.json")) {
				DX3D_LOG_INFO("Quick saved to quicksave.json (V3 ECS format)");
			}
		}

		if (key == VK_F6 || key == VK_F7 || key == VK_F8)
		{
			SceneSerializer serializer(m_world.registry, m_world.transforms, m_world.renderables, m_world.names, m_world.tags, m_world.models, m_world.celestialBodies, m_world.orbitSystem, m_timeController, *m_assets);
			const char* saveFilePath = key == VK_F8 ? "Tests/Scenes/soi_encounter.json"
				: (key == VK_F6 ? "quicksave.json" : "default_scene.json");
			if (serializer.Deserialize(saveFilePath)) {
				m_physicsModel.recentTransitions.clear();
				m_lastPhysicsStep = {};
				DX3D_LOG_INFO("Scene loaded from {}", saveFilePath);

				m_orbitVisualizers.clear();
				m_world.orbitSystem.forEach([this](Entity e, Simulator::OrbitData& orbit) {
					m_orbitVisualizers[e.id].init(m_graphicsEngine->getGraphicsDevice());
					});
			}
			else {
				DX3D_LOG_ERROR("Failed to load {}. File may be missing or in the deprecated format.", saveFilePath);
			}
		}

		if (key == VK_F1)
		{
			m_showProfiler = !m_showProfiler;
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
			double G = 1.0;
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
