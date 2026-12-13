#pragma once
#include <memory>
#include <string>
#include <DX3D/Game/SceneEntityFactory.h>
#include <DX3D/Game/CelestialBodyFactory.h>
#include <DX3D/Game/ComponentStorage.h>
#include <DX3D/Game/CoreComponents.h>
#include <DX3D/Game/TransformSystem.h>
#include <DX3D/Game/RenderComponentSystem.h>
#include <DX3D/Game/VisibilitySystem.h>
#include <DX3D/InputSystem/Camera.h>
#include <DX3D/Graphics/Importers/AssetManager.h>
#include <DX3D/Game/Display.h>
#include <DX3D/Graphics/Core/DeviceContext.h>
#include <DX3D/Graphics/Resources/ModelGPU.h>
#include <DX3D/Graphics/Buffers/ConstantBuffer.h>
#include <DX3D/Math/Transform.h>
#include <Game/Kepler/OrbitSystem.h>
#include <Game/Kepler/OrbitVisualizer.h>
#include <Game/Kepler/TimeController.h>
#include <Game/Editor/UIManager.h>
#include <Game/Editor/EntityPrefab.h>
#include <DX3D/Graphics/Rendering/GraphicsEngine.h>

namespace dx3d
{
	class SolarMap;
	class KeplerEditor
	{
	public:
		KeplerEditor(SceneEntityFactory& entityFactory, CelestialBodyFactory& celestialBodyFactory, ComponentStorage<NameComponent>& names, ComponentStorage<TagComponent>& tags, ComponentStorage<CelestialBodyComponent>& celestialBodies,
			TransformSystem& transforms, RenderComponentSystem& renderables, VisibilitySystem& visibility, OrbitSystem& orbitSystem,
			Simulator::TimeController& timeController, Camera& camera,
			AssetManager& assets, Display* display, GraphicsEngine& graphicsEngine);
		~KeplerEditor();

		void init();
		void onUpdate(double dt);
		void onGUI();

		void onDrawDebug(DeviceContext& ctx, const DirectX::XMFLOAT4X4& view, const DirectX::XMFLOAT4X4& proj);

		void onWindowResized(int width, int height);
		void openCelestialBodyCreationWindow();
		void setSolarMap(SolarMap& map) { m_map = &map; }

		Entity getSelectedEntity() const { return m_selectedEntity; }
		void setSelectedEntity(Entity entity) { m_selectedEntity = entity; }

	private:
		void handleMouseWrapping();
		void handleViewportDragAndDrop();
		Vec3d modelDropPosition() const;
		SolarMap* m_map = nullptr;
		void saveSelectedPrefab(const std::string& name) const;
		void previewDroppedModel(const std::string& asset, bool prefab, bool delivered);
		void applyMaterialAtCursor(const char* filename);
		void clearDropPreview();
		void drawCelestialBodyCreationWindow();
		void updateCelestialBodyCreationPreview();

	private:
		UIManager m_uiManager;

		SceneEntityFactory& m_entityFactory;
		CelestialBodyFactory& m_celestialBodyFactory;
		ComponentStorage<NameComponent>& m_names;
		ComponentStorage<TagComponent>& m_tags;
		ComponentStorage<CelestialBodyComponent>& m_celestialBodies;
		TransformSystem& m_transforms;
		RenderComponentSystem& m_renderables;
		VisibilitySystem& m_visibility;
		OrbitSystem& m_orbitSystem;
		Simulator::TimeController& m_timeController;
		Camera& m_camera;
		AssetManager& m_assets;
		Display* m_display;
		GraphicsEngine& m_graphicsEngine;

		Entity m_selectedEntity{ Entity::Null };
		std::shared_ptr<ModelGPU> m_dragPreviewModel{ nullptr };
		ConstantBufferPtr m_dragPreviewConstantBuffer{ nullptr };
		Transform m_dragPreviewTransform{};
		EntityPrefab m_dropAsset;
		std::shared_ptr<Material> m_dropMaterial;
		std::string m_dropError;

		bool m_showCelestialBodyCreation = false;
		char m_newBodyName[128] = "New Planet";
		double m_newBodyMass = 1000.0;
		double m_newBodyRadius = 5.0;
		double m_newBodyOrbitRadius = 150.0;
		Entity m_newBodyOrbitParent{ Entity::Null };
		std::string m_creationError;

		Simulator::OrbitData m_celestialBodyPreviewOrbit{};
		Simulator::OrbitVisualizer m_celestialBodyPreviewVisualizer{};
		bool m_celestialBodyPreviewInitialized = false;
		bool m_hasCelestialBodyPreview = false;
		Entity m_previewOrbitParent{ Entity::Null };
		double m_previewOrbitRadius = 0.0;
		double m_previewAttractorMass = 0.0;
	};
}
