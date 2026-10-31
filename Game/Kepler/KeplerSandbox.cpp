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
#include <cstdio>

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
		m_predictionVisualizer.init(m_graphicsEngine->getGraphicsDevice());
		m_predictionMarkers.init(m_graphicsEngine->getGraphicsDevice());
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
		if (!m_predictionEntity.isNull()) m_world.transforms.updateWorldTransforms();
		if (!m_predictionEntity.isNull() && (!m_timeController.IsPaused()
			|| m_editor->getSelectedEntity() != m_predictionEntity
			|| m_timeController.Epoch != m_predictionEpoch || predictionInputs() != m_predictionInputs)) {
			m_predictionEntity = Entity::Null;
			m_prediction = {};
		}
		ImGui::SetNextWindowSize(ImVec2(430, 240), ImGuiCond_FirstUseEver);
		if (ImGui::Begin("SOI Debug")) {
			ImGui::Checkbox("Show SOI spheres", &m_showSoi);
			ImGui::Separator();
			ImGui::TextWrapped("Future WORLD-space path: cyan -> orange -> violet, repeating at each attractor change. Crosses mark exact transition locations; colors distinguish segments, not bodies.");
			ImGui::InputDouble("Prediction horizon", &m_predictionHorizon, 1.0, 10.0, "%.3f");
			ImGui::InputDouble("Curve tolerance (world units)", &m_predictionTolerance, 0.001, 0.01, "%.6f");
			ImGui::SliderFloat("Encounter marker size", &m_predictionMarkerScale, 1.0f, 5.0f, "%.1fx");
			ImGui::Checkbox("Encounter labels", &m_showPredictionLabels);
			ImGui::TextWrapped("Smaller tolerance adds detail; 0 uses fixed-time sampling. Regenerate after changing settings.");
			const Entity predictionTarget = m_editor->getSelectedEntity();
			ImGui::BeginDisabled(!m_timeController.IsPaused() || !m_world.orbitSystem.hasOrbit(predictionTarget));
			if (ImGui::Button("Predict selected trajectory")) {
				m_world.transforms.updateWorldTransforms();
				Simulator::PatchedConicsSimulation snapshot(m_world.orbitSystem, m_world.transforms,
					m_world.celestialBodies, m_timeController.Epoch, 32);
				Simulator::PredictionRequest request;
				request.entity = predictionTarget;
				request.duration = m_predictionHorizon;
				request.sampleInterval = m_predictionHorizon / 200.0;
				request.curveTolerance = m_predictionTolerance;
				request.maxAdvanceCalls = 1024;
				m_prediction = Simulator::predictTrajectory(snapshot, request);
				m_predictionEpoch = m_timeController.Epoch;
				m_predictionEntity = predictionTarget;
				m_predictionInputs = predictionInputs();
				std::vector<Vec3d> points;
				std::vector<DirectX::XMFLOAT4> colors;
				const DirectX::XMFLOAT4 palette[] = {{0.1f,1.f,1.f,1.f},{1.f,0.6f,0.15f,1.f},{0.8f,0.35f,1.f,1.f}};
				m_predictionGeometry = Simulator::buildTrajectoryGeometry(m_prediction, predictionTarget);
				m_predictionFrame = {};
				if (!m_prediction.samples.empty()) {
					m_predictionFrame.absoluteWorldPosition = m_prediction.samples.front().position;
					for (const auto& edge : m_predictionGeometry.edges) {
						points.push_back(edge.from - m_predictionFrame.absoluteWorldPosition);
						points.push_back(edge.to - m_predictionFrame.absoluteWorldPosition);
						colors.push_back(palette[edge.segment%3]);
						colors.push_back(palette[edge.segment%3]);
					}
				}
				m_predictionVisualizer.updatePolyline(m_graphicsEngine->getGraphicsDevice(), points, {0.1f,1.f,1.f,1.f}, true, &colors);
			}
			ImGui::EndDisabled();
			if (!m_predictionEntity.isNull()) {
				ImGui::Text("Prediction: %s, %zu samples", m_prediction.complete ? "complete" : "partial", m_prediction.samples.size());
				ImGui::Text("Solver calls: %zu / 1024", m_prediction.advanceCalls);
				if (!m_prediction.samples.empty()) ImGui::Text("Covered: %.6f simulation units", m_prediction.samples.back().epoch-m_predictionEpoch);
				if (!m_prediction.error.empty()) ImGui::TextWrapped("%s", m_prediction.error.c_str());
				size_t encounterNumber = 0;
				for (const auto& event : m_prediction.events) {
					if (event.entity != m_predictionEntity) continue;
					auto name = [this](Entity e) { return m_world.names.has(e) ? m_world.names.get(e).name : std::string("None"); };
					ImGui::TextWrapped("#%zu in %.6f: %s -> %s", ++encounterNumber, event.epoch-m_predictionEpoch, name(event.from).c_str(), name(event.to).c_str());
				}
				if (ImGui::Button("Clear prediction")) { m_predictionEntity = Entity::Null; m_prediction = {}; }
			}
			ImGui::TextWrapped("Pause and select a traveller to predict. Resuming, selection changes, or physics edits clear the preview.");
			ImGui::Separator();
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
		if (!m_predictionEntity.isNull() && m_timeController.IsPaused()
			&& m_world.orbitSystem.hasOrbit(m_predictionEntity)) {
			m_predictionVisualizer.draw(ctx, view, proj, m_predictionFrame, m_camera->getPosition());
			std::vector<Vec3d> crosses;
			struct LabelRect { ImVec2 min, max; };
			std::vector<LabelRect> labelRects;
			size_t markerNumber = 0;
			for (const auto& marker : m_predictionGeometry.markers) {
				++markerNumber;
				const auto local = marker.position - m_predictionFrame.absoluteWorldPosition;
				// Camera-distance scaling keeps the dev markers readable when zooming.
				const double size = std::max(1e-6, (marker.position-m_camera->getPosition()).magnitude()*0.006*m_predictionMarkerScale);
				for (const auto axis : {Vec3d(size,0,0),Vec3d(0,size,0),Vec3d(0,0,size)}) {
					crosses.push_back(local-axis); crosses.push_back(local+axis);
				}
				if (m_showPredictionLabels) {
					const auto relative = marker.position-m_camera->getPosition();
					const auto vp = DirectX::XMMatrixMultiply(DirectX::XMLoadFloat4x4(&view), DirectX::XMLoadFloat4x4(&proj));
					DirectX::XMFLOAT4 clip;
					DirectX::XMStoreFloat4(&clip, DirectX::XMVector4Transform(
						DirectX::XMVectorSet(static_cast<float>(relative.x),static_cast<float>(relative.y),static_cast<float>(relative.z),1),vp));
					// Clip before dividing: behind-camera/offscreen markers have no label.
					if (!(clip.w>0 && clip.z>=0 && clip.z<=clip.w && std::abs(clip.x)<=clip.w && std::abs(clip.y)<=clip.w)) continue;
					const auto* viewport=ImGui::GetMainViewport();
					const ImVec2 anchor(viewport->Pos.x+(clip.x/clip.w+1)*0.5f*viewport->Size.x,
						viewport->Pos.y+(1-clip.y/clip.w)*0.5f*viewport->Size.y);
					const auto destination=m_world.names.has(marker.to) ? m_world.names.get(marker.to).name : std::string("None/deleted");
					char prefix[96];
					snprintf(prefix,sizeof(prefix),"#%zu  T+%.3f  -> ",markerNumber,marker.epoch-m_predictionEpoch);
					const std::string text=std::string(prefix)+destination;
					const ImVec2 measured=ImGui::CalcTextSize(text.c_str());
					const ImVec2 extent(measured.x+10,measured.y+8);
					if(extent.x>viewport->Size.x || extent.y>viewport->Size.y) continue;
					for(int slot=0;slot<8;++slot) {
						const ImVec2 top(std::clamp(anchor.x+18,viewport->Pos.x,viewport->Pos.x+viewport->Size.x-extent.x),
							std::clamp(anchor.y+18+slot*(extent.y+4),viewport->Pos.y,viewport->Pos.y+viewport->Size.y-extent.y));
						const ImVec2 bottom(top.x+extent.x,top.y+extent.y);
						bool overlaps=false;
						for(const auto& rect:labelRects)
							if(top.x<rect.max.x && bottom.x>rect.min.x && top.y<rect.max.y && bottom.y>rect.min.y) overlaps=true;
						if(overlaps) continue;
						labelRects.push_back({top,bottom});
						// Background list keeps editor windows above these world annotations.
						auto* draw=ImGui::GetBackgroundDrawList();
						draw->AddLine(anchor,top,IM_COL32(220,220,220,180));
						draw->AddRectFilled(top,bottom,IM_COL32(15,18,26,220),4);
						draw->AddText(ImVec2(top.x+5,top.y+4),IM_COL32(255,255,255,255),text.c_str());
						break;
					}
				}
			}
			m_predictionMarkers.updatePolyline(m_graphicsEngine->getGraphicsDevice(), crosses, {1.f,1.f,1.f,1.f}, true);
			m_predictionMarkers.draw(ctx, view, proj, m_predictionFrame, m_camera->getPosition());
		}
		auto renderEnd = std::chrono::high_resolution_clock::now();
		m_metrics.renderBuildTimeMs = std::chrono::duration<double, std::milli>(renderEnd - renderStart).count();

		m_editor->onDrawDebug(ctx, view, proj);
	}

	nlohmann::json KeplerSandbox::predictionInputs() const {
		// Only while a paused preview exists: correctness first for this dev UI.
		nlohmann::json input;
		input["orbits"] = m_world.orbitSystem.saveToJson();
		for (const Entity e : m_world.celestialBodies.getRawEntities()) {
			const auto& body = m_world.celestialBodies.get(e);
			input["bodies"].push_back({e.id, body.mass, body.providesGravity, body.systemRoot});
		}
		for (const Entity e : m_world.transforms.getRawEntities()) {
			if (m_world.orbitSystem.hasOrbit(e)) continue;
			const auto& p = m_world.transforms.getWorld(e).position;
			input["roots"].push_back({e.id,p.x,p.y,p.z});
		}
		return input;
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
				m_predictionEntity = Entity::Null;
				m_prediction = {};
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
