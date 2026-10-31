#include <Game/Editor/KeplerEditor.h>
#include <Game/Editor/HierarchyPanel.h>
#include <Game/Editor/InspectorPanel.h>
#include <Game/Editor/TimelinePanel.h>
#include <Game/Editor/AssetBrowserPanel.h>
#include <DX3D/Core/Logger.h>
#include <DX3D/Game/EntityPicker.h>

#include <imgui.h>

namespace dx3d
{
    KeplerEditor::KeplerEditor(SceneEntityFactory& entityFactory, CelestialBodyFactory& celestialBodyFactory, ComponentStorage<NameComponent>& names, ComponentStorage<TagComponent>& tags, ComponentStorage<CelestialBodyComponent>& celestialBodies,
        TransformSystem& transforms, RenderComponentSystem& renderables, VisibilitySystem& visibility, OrbitSystem& orbitSystem,
        Simulator::TimeController& timeController, Camera& camera,
        AssetManager& assets, Display* display, GraphicsEngine& graphicsEngine)
        : m_entityFactory(entityFactory), m_celestialBodyFactory(celestialBodyFactory), m_names(names), m_tags(tags), m_celestialBodies(celestialBodies), m_transforms(transforms), m_renderables(renderables), m_visibility(visibility), m_orbitSystem(orbitSystem), m_timeController(timeController),
        m_camera(camera), m_assets(assets), m_display(display), m_graphicsEngine(graphicsEngine)
    {
    }

    KeplerEditor::~KeplerEditor() = default;

    void KeplerEditor::init()
    {
        m_celestialBodyPreviewVisualizer.init(m_graphicsEngine.getGraphicsDevice());
        m_celestialBodyPreviewInitialized = true;

        m_uiManager.addPanel(std::make_shared<HierarchyPanel>(m_names, m_transforms, m_visibility, m_selectedEntity));
        m_uiManager.addPanel(std::make_shared<InspectorPanel>(
            m_selectedEntity,
            m_names,
            m_tags,
            m_celestialBodies,
            m_transforms,
            m_renderables,
            &m_orbitSystem
        ));
        m_uiManager.addPanel(std::make_shared<TimelinePanel>(m_timeController, m_camera));
        m_uiManager.addPanel(std::make_shared<AssetBrowserPanel>());
    }

    void KeplerEditor::onUpdate(double dt)
    {
    }

    void KeplerEditor::onWindowResized(int width, int height)
    {
        if (ImGui::GetCurrentContext())
        {
            float scaleFactor = (static_cast<float>(height) / 1080.0f) * 1.25f;
            if (scaleFactor < 1.0f) scaleFactor = 1.0f;

            ImGui::GetIO().FontGlobalScale = scaleFactor;

            ImGuiStyle& style = ImGui::GetStyle();
            style = ImGuiStyle();
            ImGui::StyleColorsDark();
            style.ScaleAllSizes(scaleFactor);

            m_uiManager.setScale(scaleFactor);
        }
    }

    void KeplerEditor::onGUI()
    {
        handleMouseWrapping();
        m_uiManager.update();
        handleViewportDragAndDrop();
        drawCelestialBodyCreationWindow();
    }

    void KeplerEditor::openCelestialBodyCreationWindow()
    {
        m_showCelestialBodyCreation = true;
        m_creationError.clear();
    }

    void KeplerEditor::drawCelestialBodyCreationWindow()
    {
        if (!m_showCelestialBodyCreation) {
            return;
        }

        ImGui::SetNextWindowSize(ImVec2(380.0f, 0.0f), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Create Celestial Body", &m_showCelestialBodyCreation, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::End();
            return;
        }

        ImGui::InputText("Name", m_newBodyName, sizeof(m_newBodyName));
        const double minMass = 0.001;
        const double minRadius = 0.001;
        ImGui::DragScalar("Mass", ImGuiDataType_Double, &m_newBodyMass, 10.0f, &minMass);
        ImGui::DragScalar("Radius", ImGuiDataType_Double, &m_newBodyRadius, 0.1f, &minRadius);
        ImGui::TextDisabled("Model: sphere.obj");
        ImGui::Separator();

        const bool hasOrbitParent = !m_newBodyOrbitParent.isNull() && m_celestialBodies.has(m_newBodyOrbitParent);
        if (!m_newBodyOrbitParent.isNull() && !hasOrbitParent) {
            m_newBodyOrbitParent = Entity::Null;
        }
        std::string selectedParentName = "No orbital parent (root body)";
        if (hasOrbitParent) {
            selectedParentName = m_names.has(m_newBodyOrbitParent)
                ? m_names.get(m_newBodyOrbitParent).name
                : "Unnamed body";
        }

        if (ImGui::BeginCombo("Orbital Parent", selectedParentName.c_str())) {
            if (ImGui::Selectable("No orbital parent (root body)", !hasOrbitParent)) {
                m_newBodyOrbitParent = Entity::Null;
            }

            for (Entity entity : m_celestialBodies.getRawEntities()) {
                if (!m_celestialBodies.get(entity).providesGravity) continue;
                const std::string name = m_names.has(entity)
                    ? m_names.get(entity).name
                    : "Unnamed body";
                const bool selected = entity == m_newBodyOrbitParent;
                if (ImGui::Selectable(name.c_str(), selected)) {
                    m_newBodyOrbitParent = entity;
                }
                if (selected) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }

        if (!m_newBodyOrbitParent.isNull()) {
            const double minOrbitRadius = 0.001;
            ImGui::DragScalar("Circular Orbit Radius", ImGuiDataType_Double, &m_newBodyOrbitRadius, 1.0f, &minOrbitRadius);
            ImGui::TextDisabled("Creates an orbit in the parent body's XZ plane.");
        }

        updateCelestialBodyCreationPreview();
        if (m_hasCelestialBodyPreview) {
            ImGui::TextColored(
                ImVec4(1.0f, 0.85f, 0.10f, 1.0f),
                "Preview trajectory is visible in the viewport.");
        }

        if (!m_creationError.empty()) {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", m_creationError.c_str());
        }

        if (ImGui::Button("Create")) {
            CelestialBodyDesc desc;
            desc.name = m_newBodyName;
            desc.mass = m_newBodyMass;
            desc.radius = m_newBodyRadius;
            desc.modelName = "sphere.obj";
            desc.model = m_assets.getModel(desc.modelName);
            desc.orbitParent = m_newBodyOrbitParent;
            desc.circularOrbitRadius = m_newBodyOrbitRadius;

            if (!desc.model) {
                m_creationError = "Could not load sphere.obj.";
            }
            else {
                const Entity created = m_celestialBodyFactory.create(desc);
                if (created.isNull()) {
                    m_creationError = "Creation failed: verify name, physical values, and parent.";
                }
                else {
                    m_selectedEntity = created;
                    m_showCelestialBodyCreation = false;
                    m_creationError.clear();
                }
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            m_showCelestialBodyCreation = false;
            m_creationError.clear();
        }

        ImGui::End();
    }

    void KeplerEditor::updateCelestialBodyCreationPreview()
    {
        CelestialBodyDesc desc;
        desc.name = m_newBodyName;
        desc.mass = m_newBodyMass;
        desc.radius = m_newBodyRadius;
        desc.orbitParent = m_newBodyOrbitParent;
        desc.circularOrbitRadius = m_newBodyOrbitRadius;

        const auto preview = m_celestialBodyFactory.buildCircularOrbit(desc);
        if (!preview.has_value() || !m_celestialBodyPreviewInitialized) {
            m_hasCelestialBodyPreview = false;
            return;
        }

        const bool geometryChanged = !m_hasCelestialBodyPreview
            || m_previewOrbitParent != preview->ParentEntity
            || m_previewOrbitRadius != preview->AttractorDistance
            || m_previewAttractorMass != preview->AttractorMass;

        if (geometryChanged) {
            m_celestialBodyPreviewOrbit = *preview;
            m_celestialBodyPreviewOrbit.freezeColor = true;
            m_celestialBodyPreviewOrbit.orbitColor = { 1.0f, 0.85f, 0.10f, 1.0f };
            m_celestialBodyPreviewOrbit.visualDirty = true;
            m_celestialBodyPreviewVisualizer.update(
                m_graphicsEngine.getGraphicsDevice(),
                m_celestialBodyPreviewOrbit);

            m_previewOrbitParent = preview->ParentEntity;
            m_previewOrbitRadius = preview->AttractorDistance;
            m_previewAttractorMass = preview->AttractorMass;
        }
        else {
            // Keep the line attached to a moving parent without recreating its buffer.
            m_celestialBodyPreviewOrbit.absoluteWorldPosition = preview->absoluteWorldPosition;
        }

        m_hasCelestialBodyPreview = true;
    }

    void KeplerEditor::handleMouseWrapping()
    {
        ImGuiIO& io = ImGui::GetIO();
        if (ImGui::IsAnyItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        {
            ImVec2 pos = io.MousePos;
            bool wrapped = false;

            if (pos.x <= 0.0f) { pos.x = io.DisplaySize.x - 2.0f; wrapped = true; }
            else if (pos.x >= io.DisplaySize.x - 1.0f) { pos.x = 1.0f; wrapped = true; }

            if (wrapped)
            {
                io.WantSetMousePos = true;
                io.MousePos = pos;
                io.MouseDelta = ImVec2(0.0f, 0.0f);
                io.MousePosPrev = pos;
            }
        }
    }

    void KeplerEditor::handleViewportDragAndDrop()
    {
        bool isHoveringDropTarget = false;

        if (const ImGuiPayload* activePayload = ImGui::GetDragDropPayload())
        {
            if (activePayload->IsDataType("DND_ASSET_MODEL"))
            {
                ImGuiViewport* viewport = ImGui::GetMainViewport();
                ImGui::SetNextWindowPos(viewport->WorkPos);
                ImGui::SetNextWindowSize(viewport->WorkSize);
                ImGui::SetNextWindowBgAlpha(0.0f);

                ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                    ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                    ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
                    ImGuiWindowFlags_NoBackground;

                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
                ImGui::Begin("ViewportDropTarget", nullptr, window_flags);
                ImGui::PopStyleVar();

                ImGui::Dummy(ImGui::GetContentRegionAvail());

                if (ImGui::BeginDragDropTarget())
                {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("DND_ASSET_MODEL", ImGuiDragDropFlags_AcceptBeforeDelivery))
                    {
                        isHoveringDropTarget = true;
                        m_isDraggingAsset = true;

                        const char* modelName = (const char*)payload->Data;
                        std::string assetStr(modelName);

                        ImVec2 mousePos = ImGui::GetMousePos();
                        int width = m_display->getClientWidth();
                        int height = m_display->getClientHeight();

                        DirectX::XMVECTOR rayDir;
                        Vec3d rayOrigin;
                        m_camera.screenPointToRay(mousePos.x, mousePos.y, width, height, rayOrigin, rayDir);

                        float hitDistance = -1.0f;
                        const Entity hitEntity = EntityPicker::pickEntity(
                            m_transforms,
                            m_renderables,
                            rayOrigin,
                            rayDir,
                            m_camera.getPosition(),
                            &hitDistance);

                        float scaleSize = 30.0f;
                        DirectX::XMVECTOR relativeOffset;

                        if (!hitEntity.isNull() && hitDistance > 0.0f) {
                            float backStepOffset = scaleSize * 0.5f;
                            relativeOffset = DirectX::XMVectorScale(rayDir, hitDistance - backStepOffset);
                        }
                        else {
                            relativeOffset = DirectX::XMVectorScale(rayDir, 400.0f);
                        }

                        dx3d::Vec3d camPos = m_camera.getPosition();
                        dx3d::Vec3d finalAbsolutePos(
                            camPos.x + DirectX::XMVectorGetX(relativeOffset),
                            camPos.y + DirectX::XMVectorGetY(relativeOffset),
                            camPos.z + DirectX::XMVectorGetZ(relativeOffset)
                        );

                        if (!m_dragPreviewModel) {
                            m_dragPreviewModel = m_assets.getModel(assetStr);
                            m_dragPreviewTransform.setScale(DirectX::XMFLOAT3(scaleSize, scaleSize, scaleSize));

                            GraphicsDevice& gd = m_graphicsEngine.getGraphicsDevice();
                            m_dragPreviewConstantBuffer = gd.createConstantBuffer({ nullptr, sizeof(DirectX::XMFLOAT4X4) * 3 });
                        }
                        m_dragPreviewTransform.setPosition(finalAbsolutePos);

                        if (payload->IsDelivery())
                        {
                            std::string entityName = assetStr.substr(0, assetStr.find_last_of('.'));
                            Transform transform;
                            transform.setScale(DirectX::XMFLOAT3(scaleSize, scaleSize, scaleSize));
                            transform.setPosition(finalAbsolutePos);
                            m_entityFactory.createRenderableEntity(entityName, assetStr, m_dragPreviewModel, transform);

                            DX3D_LOG_INFO("Spawned {} at ({:.2f}, {:.2f}, {:.2f})", entityName, finalAbsolutePos.x, finalAbsolutePos.y, finalAbsolutePos.z);

                            m_dragPreviewModel = nullptr;
                            m_dragPreviewConstantBuffer = nullptr;
                            m_isDraggingAsset = false;
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                ImGui::End();
            }
        }

        if (!isHoveringDropTarget && m_isDraggingAsset) {
            m_dragPreviewModel = nullptr;
            m_dragPreviewConstantBuffer = nullptr;
            m_isDraggingAsset = false;
        }
    }

    void KeplerEditor::onDrawDebug(DeviceContext& ctx, const DirectX::XMFLOAT4X4& view, const DirectX::XMFLOAT4X4& proj)
    {
        if (m_showCelestialBodyCreation && m_hasCelestialBodyPreview) {
            m_celestialBodyPreviewVisualizer.draw(
                ctx,
                view,
                proj,
                m_celestialBodyPreviewOrbit,
                m_camera.getPosition());
        }

        if (m_dragPreviewModel && m_dragPreviewConstantBuffer && m_isDraggingAsset)
        {
            DirectX::XMFLOAT4X4 worldMatrix = m_dragPreviewTransform.getWorldMatrixRelative(m_camera.getPosition());
            m_graphicsEngine.getRenderSystem().drawModel(
                ctx,
                *m_dragPreviewModel,
                *m_dragPreviewConstantBuffer,
                worldMatrix
            );
        }
    }
}
