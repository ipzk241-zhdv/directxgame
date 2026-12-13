#include <DX3D/Game/SceneSerializer.h>
#include "SceneOrbitJson.h"
#include "StarLightJson.h"
#include <Game/Kepler/TimeController.h>
#include <DX3D/Core/Logger.h>
#include <fstream>
#include <algorithm>
#include <vector>

namespace dx3d {

	SceneSerializer::SceneSerializer(Registry& registry, TransformSystem& tSys, RenderComponentSystem& rSys, ComponentStorage<NameComponent>& nSys, ComponentStorage<TagComponent>& tagSys, ComponentStorage<ModelComponent>& mSys, ComponentStorage<CelestialBodyComponent>& bodySys, OrbitSystem& oSys, Simulator::TimeController& timeController, AssetManager& aMan)
		: m_registry(registry), m_orbitSystem(oSys), m_transformSystem(tSys), m_renderSystem(rSys), m_nameSystem(nSys), m_tagSystem(tagSys), m_modelSystem(mSys), m_celestialBodySystem(bodySys), m_timeController(timeController), m_assetManager(aMan) {
	}

	int SceneSerializer::CalculateSimDepth(Entity entity) const {
		int depth = 0;
		Entity current = entity;

		while (m_orbitSystem.hasOrbit(current)) {
			const auto& orbit = m_orbitSystem.getOrbit(current);
			if (orbit.ParentEntity == Entity::Null) break;
			++depth;
			current = orbit.ParentEntity;
		}
		return depth;
	}

	uint32_t SceneSerializer::GetEntityIdFromOrbitEntity(Entity entity) const {
		return entity == Entity::Null ? static_cast<uint32_t>(-1) : entity.id;
	}

	bool SceneSerializer::Serialize(const std::string& filepath) {
		nlohmann::json sceneRoot;
		const auto units = m_orbitSystem.units();
		const bool si = units == Simulator::UnitSystem::SI;
		sceneRoot["version"] = si ? 4 : 3;
		sceneRoot["simulation"] = {
			{"epoch", m_timeController.Epoch},
			{"timeWarpIndex", m_timeController.GetTimeWarpIndex()},
			{"paused", m_timeController.IsPaused()}
		};

		if (si) sceneRoot["simulation"]["unitSystem"] = "SI";
		sceneRoot["runtime"] = nlohmann::json::object();
		sceneRoot["runtime"]["entities"] = nlohmann::json::array();

		sceneRoot["editor"] = nlohmann::json::object();
		sceneRoot["editor"]["objects"] = nlohmann::json::array();

		struct NodeWrapper {
			Entity entity;
			int simDepth;
			nlohmann::json jsonPayload;
		};

		std::vector<NodeWrapper> sortingPayload;
		const auto& activeEntities = m_transformSystem.getRawEntities();
		const auto& denseTransforms = m_transformSystem.getRawData();
		std::unordered_map<uint32_t, uint32_t> sceneIds;
		sceneIds.reserve(activeEntities.size());
		for (size_t i = 0; i < activeEntities.size(); ++i) {
			sceneIds.emplace(activeEntities[i].id, static_cast<uint32_t>(i));
		}

		for (size_t i = 0; i < activeEntities.size(); ++i) {
			Entity e = activeEntities[i];
			NodeWrapper node;
			node.entity = e;
			node.simDepth = 0;

			node.jsonPayload["fileId"] = sceneIds.at(e.id);
			const bool hasOrbit = m_orbitSystem.hasOrbit(e);
			node.jsonPayload["hasOrbit"] = hasOrbit;

			const auto& transform = denseTransforms[i];
			Vec3d p = transform.getPosition();
			Vec3d s = transform.getScale();
			node.jsonPayload["transform"] = {
				{"position", {p.x, p.y, p.z}},
				{"rotation", {transform.getQuaternion().x, transform.getQuaternion().y, transform.getQuaternion().z, transform.getQuaternion().w}},
				{"scale", {s.x, s.y, s.z}}
			};

			if (m_celestialBodySystem.has(e)) {
				const auto& body = m_celestialBodySystem.get(e);
				node.jsonPayload["celestialBody"] = {
					{"mass", body.mass},
                    {"radius", body.radius},
                    {"providesGravity", body.providesGravity},
                    {"systemRoot", body.systemRoot}
				};
			}

			if (hasOrbit) {
				node.simDepth = CalculateSimDepth(e);
				node.jsonPayload["orbit"] = scene_orbit::encode(m_orbitSystem.getOrbit(e), sceneIds, units);
			}
			sortingPayload.push_back(node);
		}

		std::sort(sortingPayload.begin(), sortingPayload.end(), [](const NodeWrapper& a, const NodeWrapper& b) {
			return a.simDepth < b.simDepth;
			});

		for (const auto& node : sortingPayload) {
			sceneRoot["runtime"]["entities"].push_back(node.jsonPayload);
		}

		for (Entity entity : activeEntities) {
			nlohmann::json jObj;
			jObj["fileId"] = sceneIds.at(entity.id);
			jObj["name"] = m_nameSystem.has(entity) ? m_nameSystem.get(entity).name : "Unnamed";
			jObj["tag"] = m_tagSystem.has(entity) ? m_tagSystem.get(entity).tag : "";
			jObj["modelName"] = m_modelSystem.has(entity) ? m_modelSystem.get(entity).modelName : "";
			if (m_renderSystem.has(entity)) {
				const auto& render = std::as_const(m_renderSystem).get(entity);
				if (render.materialOverride) jObj["material"] = render.materialOverride->name;
				jObj["visible"] = render.visible;
				jObj["castsShadow"] = render.castsShadow;
				saveStarLight(jObj, render.starLight);
			}

			Entity parent = Entity::Null;
			bool inheritPosition = true;
			bool inheritRotation = true;
			bool inheritScale = true;
			if (m_transformSystem.hasTransform(entity)) {
				const auto& hierarchy = m_transformSystem.getHierarchy(entity);
				parent = hierarchy.parent;
				inheritPosition = hierarchy.inheritPosition;
				inheritRotation = hierarchy.inheritRotation;
				inheritScale = hierarchy.inheritScale;
			}

			jObj["inheritFlags"] = {
				{"position", inheritPosition},
				{"rotation", inheritRotation},
				{"scale", inheritScale}
			};

			jObj["parentFileId"] = parent.isNull() ? static_cast<uint32_t>(-1) : sceneIds.at(parent.id);

			sceneRoot["editor"]["objects"].push_back(jObj);
		}

		if(m_plan) sceneRoot["maneuvers"]=Simulator::saveManeuvers(m_plan->nodes,sceneIds);
		// Never replace a working quicksave with an SI state the loader would reject.
		if (si && !scene_orbit::validSIState(sceneRoot["runtime"]["entities"])) return false;
		std::ofstream outFile(filepath);
		if (!outFile.is_open()) return false;
		outFile << sceneRoot.dump(4);
		return true;
	}

	bool SceneSerializer::Deserialize(const std::string& filepath) {
		std::ifstream inFile(filepath);
		if (!inFile.is_open()) return false;

		nlohmann::json sceneRoot;
		Simulator::UnitSystem units = Simulator::UnitSystem::Legacy;
		auto clock = m_timeController;
		try {
			inFile >> sceneRoot;
			const auto& simulation = sceneRoot.at("simulation");
			const auto& entries = sceneRoot.at("runtime").at("entities");
			if (!simulation.is_object() || !entries.is_array()) return false;
			clock.Epoch = simulation.value("epoch", 0.0);
			clock.SetTimeWarpByIndex(simulation.value("timeWarpIndex", 0));
			clock.SetPaused(simulation.value("paused", false));
			if (sceneRoot.at("version") == 4) {
				if (simulation.at("unitSystem") != "SI" || !scene_orbit::validSIState(entries)) return false;
				units = Simulator::UnitSystem::SI;
			} else if (sceneRoot.at("version") != 3 || simulation.contains("unitSystem")) {
				return false;
			}
		} catch (const nlohmann::json::exception&) {
			return false;
		}
		// Validate plan references before destroying the currently loaded scene.
		if(sceneRoot.contains("maneuvers")) {
			std::unordered_map<uint32_t,Entity> validTargets;
			for(const auto& entity:sceneRoot["runtime"]["entities"])
				if(entity.value("hasOrbit",false)) { const auto id=entity.at("fileId").get<uint32_t>(); validTargets.emplace(id,Entity(id)); }
			std::vector<Simulator::ManeuverNode> validated;
			if(!Simulator::loadManeuvers(sceneRoot["maneuvers"],validTargets,validated)) return false;
		}
		m_timeController = clock;

		m_registry.clear();
		m_transformSystem.clear();
		m_renderSystem.clear();
		m_nameSystem.clear();
		m_tagSystem.clear();
		m_modelSystem.clear();
		m_celestialBodySystem.clear();
		m_orbitSystem.resetScene(units);

		std::unordered_map<uint32_t, Entity> fileToRuntimeMap;
		const nlohmann::json& runtimeEntities = sceneRoot["runtime"]["entities"];

		for (const auto& jEnt : runtimeEntities) {
			Entity liveEntity = m_registry.create();
			uint32_t fileId = jEnt["fileId"];
			fileToRuntimeMap[fileId] = liveEntity;

			Transform t;
			Vec3d tPos{ 0.0, 0.0, 0.0 };
			Vec3d tRot{ 0.0, 0.0, 0.0 };
			double w = 1.0;
			Vec3d tScale{ 1.0, 1.0, 1.0 };
			if (jEnt.contains("transform")) {
				const auto& jTransform = jEnt["transform"];
				if (jTransform.contains("position")) {
					tPos.x = jTransform["position"][0]; tPos.y = jTransform["position"][1]; tPos.z = jTransform["position"][2];
				}
				if (jTransform.contains("rotation")) {
					tRot.x = jTransform["rotation"][0]; tRot.y = jTransform["rotation"][1]; tRot.z = jTransform["rotation"][2]; w = jTransform["rotation"][3];
				}
				if (jTransform.contains("scale")) {
					tScale.x = jTransform["scale"][0]; tScale.y = jTransform["scale"][1]; tScale.z = jTransform["scale"][2];
				}
			}
			t.setPosition(tPos);
			t.setQuaternion(tRot.x, tRot.y, tRot.z, w);
			t.setScale(tScale);
			m_transformSystem.assignTransform(liveEntity, t);

			if (jEnt.contains("celestialBody")) {
				const auto& jBody = jEnt["celestialBody"];
				m_celestialBodySystem.add(liveEntity, CelestialBodyComponent{
					jBody.value("mass", 1.0),
					jBody.value("radius", 1.0),
					jBody.value("providesGravity", true),
					jBody.value("systemRoot", false)
				});
			}
		}

		for (const auto& jEnt : runtimeEntities) {
			if (!jEnt.value("hasOrbit", false)) continue;

			uint32_t fileId = jEnt["fileId"];
			Entity liveEntity = fileToRuntimeMap[fileId];
			const auto loadedOrbit = scene_orbit::decode(jEnt["orbit"], fileToRuntimeMap);
			m_orbitSystem.assignOrbitToEntity(liveEntity, loadedOrbit);

			// Scenes saved before CelestialBodyComponent existed keep their
			// physical mass by deriving it from the existing orbit payload.
			if (!m_celestialBodySystem.has(liveEntity)) {
				m_celestialBodySystem.add(liveEntity, CelestialBodyComponent{ loadedOrbit.BodyMass, 1.0 });
			}

			if (m_transformSystem.hasTransform(liveEntity)) {
				m_transformSystem.getTransform(liveEntity).setPosition(loadedOrbit.absoluteWorldPosition);
			}
		}

		// CelestialBodyComponent is the persistent mass source. OrbitData keeps a
		// cached value for the patched-conic calculations while that solver remains.
		m_orbitSystem.forEach([this](Entity entity, Simulator::OrbitData& orbit) {
			if (m_celestialBodySystem.has(entity)) {
				orbit.BodyMass = m_celestialBodySystem.get(entity).mass;
			}
			if (!orbit.ParentEntity.isNull() && m_celestialBodySystem.has(orbit.ParentEntity)) {
				orbit.AttractorMass = m_celestialBodySystem.get(orbit.ParentEntity).mass;
			}
		});

		if (sceneRoot.contains("editor") && sceneRoot["editor"].contains("objects")) {
			for (const auto& jObj : sceneRoot["editor"]["objects"]) {
				uint32_t fileId = jObj["fileId"];
				if (fileToRuntimeMap.find(fileId) == fileToRuntimeMap.end()) continue;

				Entity liveEntity = fileToRuntimeMap[fileId];

				const std::string name = jObj.value("name", "Unnamed");
				const std::string tag = jObj.value("tag", "");
				const std::string modelName = jObj.value("modelName", "");

				m_nameSystem.addOrReplace(liveEntity, NameComponent{ name });
				m_tagSystem.addOrReplace(liveEntity, TagComponent{ tag });

				if (jObj.contains("inheritFlags") && m_transformSystem.hasTransform(liveEntity)) {
					auto flags = jObj["inheritFlags"];
					auto& hierarchy = m_transformSystem.getHierarchy(liveEntity);
					hierarchy.inheritPosition = flags.value("position", true);
					hierarchy.inheritRotation = flags.value("rotation", true);
					hierarchy.inheritScale = flags.value("scale", true);

				}

				if (!modelName.empty()) {
					auto model = m_assetManager.getModel(modelName);
					m_modelSystem.addOrReplace(liveEntity, ModelComponent{ modelName, model });

					if (model && !m_renderSystem.has(liveEntity)) {
						RenderComponent renderable;
						renderable.model = model.get();
						renderable.castsShadow = jObj.value("castsShadow", true);
						renderable.starLight = loadStarLight(jObj);
						renderable.visible = jObj.value("visible", true);
						if (jObj.contains("material")) {
							try {
								renderable.materialOverride = m_assetManager.getSurface(jObj.at("material").get<std::string>());
							} catch (const std::exception& ex) {
								DX3D_LOG_WARNING("Using imported material for {}: {}", modelName, ex.what());
							}
						}
						m_renderSystem.add(liveEntity, renderable);
					}
				}
			}

			for (const auto& jObj : sceneRoot["editor"]["objects"]) {
				uint32_t fileId = jObj["fileId"];
				uint32_t parentFileId = jObj.value("parentFileId", static_cast<uint32_t>(-1));
				if (!fileToRuntimeMap.count(fileId)) continue;

				Entity childEnt = fileToRuntimeMap[fileId];
				Entity parentEnt = Entity::Null;
				if (parentFileId != static_cast<uint32_t>(-1) && fileToRuntimeMap.count(parentFileId)) {
					parentEnt = fileToRuntimeMap[parentFileId];
				}

				if (m_transformSystem.hasTransform(childEnt)) {
					m_transformSystem.setParent(childEnt, parentEnt);
				}

			}
		}

		if (units == Simulator::UnitSystem::SI) {
			m_transformSystem.updateWorldTransforms();
			m_orbitSystem.refreshState(m_transformSystem);
			m_orbitSystem.forEach([this](Entity e, const Simulator::OrbitData& orbit) {
				m_transformSystem.getTransform(e).setPosition(orbit.absoluteWorldPosition);
			});
			m_transformSystem.updateWorldTransforms();
		}

		if(m_plan) {
			*m_plan={};
			if(sceneRoot.contains("maneuvers")) Simulator::loadManeuvers(sceneRoot["maneuvers"],fileToRuntimeMap,m_plan->nodes);
			if(!m_plan->nodes.empty()) { m_timeController.SetPaused(true); m_plan->message="Loaded disarmed. Review and arm explicitly."; }
		}
		return true;
	}

}
