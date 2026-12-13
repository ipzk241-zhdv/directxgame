#include <Game/Editor/KeplerEditor.h>
#include <Game/Editor/HierarchyPanel.h>
#include <Game/Editor/InspectorPanel.h>
#include <Game/Editor/TimelinePanel.h>
#include <Game/Editor/AssetBrowserPanel.h>
#include <DX3D/Core/Logger.h>
#include <DX3D/Game/EntityPicker.h>

#include <imgui.h>
#include <imgui_internal.h> // BeginDragDropTargetViewport in the bundled ImGui
#include <Game/Editor/SolarMap.h>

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
        auto browser = std::make_shared<AssetBrowserPanel>(m_assets.getAssetsRoot().parent_path(),
            [this](const std::string& name) { saveSelectedPrefab(name); });
        m_uiManager.addPanel(std::make_shared<InspectorPanel>(
            m_selectedEntity,
            m_names,
            m_tags,
            m_celestialBodies,
            m_transforms,
            m_renderables,
            m_assets,
            browser,
            &m_orbitSystem
        ));
        m_uiManager.addPanel(std::make_shared<TimelinePanel>(m_timeController, m_camera, m_orbitSystem));
        m_uiManager.addPanel(browser);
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

        if (m_orbitSystem.units() == Simulator::UnitSystem::SI)
            ImGui::TextDisabled("SI: mass in kg, distances in metres");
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
        if (!ImGui::GetDragDropPayload() && ImGui::IsAnyItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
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
        using Browser = AssetBrowserPanel;
        const auto* active = ImGui::GetDragDropPayload();
        const bool prefab = active && active->IsDataType(Browser::Prefab);
        const bool material = active && active->IsDataType(Browser::MaterialFile);
        if (!active || !(prefab || material || active->IsDataType(Browser::Model))) {
            clearDropPreview();
            return;
        }

        // A transparent fullscreen window also intercepts drops meant for panels.
        const bool overUI = ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow |
            ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        const ImGuiPayload* accepted = nullptr;
        if (!overUI && ImGui::BeginDragDropTargetViewport(ImGui::GetMainViewport())) {
            const auto type = prefab ? Browser::Prefab : material ? Browser::MaterialFile : Browser::Model;
            accepted = ImGui::AcceptDragDropPayload(type, ImGuiDragDropFlags_AcceptBeforeDelivery);
            if (accepted && m_dropError.empty()) {
                const auto* file = static_cast<const char*>(accepted->Data);
                try {
                    if (!material) previewDroppedModel(file, prefab, accepted->IsDelivery());
                    else if (accepted->IsDelivery()) applyMaterialAtCursor(file);
                } catch (const std::exception& ex) {
                    m_dropError = ex.what();
                    DX3D_LOG_WARNING("Cannot drop {}: {}", file, m_dropError);
                }
            }
            if (!m_dropError.empty()) ImGui::SetTooltip("%s", m_dropError.c_str());
            ImGui::EndDragDropTarget();
        }
        if (!accepted) clearDropPreview();
    }

    Vec3d KeplerEditor::modelDropPosition() const
    {
        const auto mouse = ImGui::GetMousePos();
        DirectX::XMVECTOR direction;
        Vec3d origin;
        m_camera.screenPointToRay(static_cast<int>(mouse.x), static_cast<int>(mouse.y),
            m_display->getClientWidth(), m_display->getClientHeight(), origin, direction);

        double distance = -1;
        const auto hit = EntityPicker::pickEntity(m_transforms, m_renderables, origin,
            direction, m_camera.renderSpace(), &distance);
        // Enclose the whole model, including off-centre pivots and prefab scale.
        const auto space = m_camera.renderSpace();
        const auto& box = m_dragPreviewModel->boundingBox;
        const auto scale = m_dragPreviewTransform.getScale();
        const Vec3d extent{
            std::max(std::abs(box.min.x), std::abs(box.max.x)) * scale.x,
            std::max(std::abs(box.min.y), std::abs(box.max.y)) * scale.y,
            std::max(std::abs(box.min.z), std::abs(box.max.z)) * scale.z};
        const double radius = extent.magnitude();
        const auto view = DirectX::XMLoadFloat4x4(&m_camera.getViewMatrix());
        const double forward = DirectX::XMVectorGetZ(DirectX::XMVector3TransformNormal(direction, view));
        const double plane = space.worldLength(m_camera.isMap() ? 200 : 400) / std::max(0.01, forward);
        const double depth = std::max(radius * 1.1 + space.worldLength(0.2),
            !hit.isNull() && distance > 0 ? distance - radius : plane);
        return origin + Vec3d{DirectX::XMVectorGetX(direction), DirectX::XMVectorGetY(direction),
            DirectX::XMVectorGetZ(direction)} * depth;
    }

    void KeplerEditor::applyMaterialAtCursor(const char* filename)
    {
        const auto mouse = ImGui::GetMousePos();
        DirectX::XMVECTOR direction;
        Vec3d origin;
        m_camera.screenPointToRay(static_cast<int>(mouse.x), static_cast<int>(mouse.y),
            m_display->getClientWidth(), m_display->getClientHeight(), origin, direction);
        auto hit = m_camera.isMap() && m_map ? m_map->pickMarker(mouse.x, mouse.y) : Entity::Null;
        if (hit.isNull())
            hit = EntityPicker::pickEntity(m_transforms, m_renderables, origin, direction, m_camera.renderSpace());
        if (hit.isNull()) return;
        m_renderables.get(hit).materialOverride = m_assets.getSurface(filename);
        m_selectedEntity = hit;
    }

    void KeplerEditor::saveSelectedPrefab(const std::string& name) const
    {
        const auto e = m_selectedEntity;
        if (e.isNull() || !m_renderables.has(e) || !m_transforms.hasTransform(e))
            throw std::runtime_error("Select an entity with a model first.");

        EntityPrefab prefab;
        prefab.name = name;
        prefab.model = m_entityFactory.modelName(e);
        prefab.transform = m_transforms.getTransform(e);
        if (m_tags.has(e)) prefab.tag = m_tags.get(e).tag;
        if (m_celestialBodies.has(e)) prefab.body = m_celestialBodies.get(e);
        const auto& render = std::as_const(m_renderables).get(e);
        prefab.visible = render.visible;
        prefab.castsShadow = render.castsShadow;
        prefab.starLight = render.starLight;
        if (render.materialOverride) prefab.material = render.materialOverride->name;
        prefab.save(m_assets.getAssetsRoot().parent_path() / "Prefabs");
    }

    void KeplerEditor::previewDroppedModel(const std::string& asset, bool prefab, bool delivered)
    {
        if (!m_dragPreviewModel) {
            if (prefab) {
                m_dropAsset = EntityPrefab::load(m_assets.getAssetsRoot().parent_path() / "Prefabs", asset);
                if (!m_dropAsset.material.empty()) m_dropMaterial = m_assets.getSurface(m_dropAsset.material);
            } else {
                m_dropAsset.name = asset.substr(0, asset.find_last_of('.'));
                m_dropAsset.model = asset;
                m_dropAsset.transform.setScale(DirectX::XMFLOAT3{30, 30, 30});
            }
            m_dragPreviewModel = m_assets.getModel(m_dropAsset.model);
            if (!m_dragPreviewModel) throw std::runtime_error("Model could not be loaded.");
            m_dragPreviewTransform = m_dropAsset.transform;
            auto& device = m_graphicsEngine.getGraphicsDevice();
            m_dragPreviewConstantBuffer = device.createConstantBuffer({nullptr, sizeof(DirectX::XMFLOAT4X4) * 3});
        }
        m_dragPreviewTransform.setPosition(modelDropPosition());
        if (m_camera.isMap()) {
            auto* draw = ImGui::GetBackgroundDrawList();
            const auto cursor = ImGui::GetMousePos();
            draw->AddCircle(cursor, 9, IM_COL32(110, 236, 202, 255), 24, 2);
            draw->AddText({cursor.x + 12, cursor.y - 24}, IM_COL32_WHITE, m_dropAsset.name.c_str());
        }
        if (!delivered) return;

        const auto& a = m_dropAsset;
        const auto entity = m_entityFactory.createRenderableEntity(a.name, a.model, m_dragPreviewModel,
            m_dragPreviewTransform, a.tag);
        if (a.body) m_celestialBodies.add(entity, *a.body);
        auto& render = m_renderables.get(entity);
        render.materialOverride = m_dropMaterial;
        render.visible = a.visible;
        render.castsShadow = a.castsShadow;
        render.starLight = a.starLight;
        m_selectedEntity = entity;
        if (m_camera.isMap() && m_map) m_map->keepViewAfterDrop(entity);
        clearDropPreview();
    }

    void KeplerEditor::clearDropPreview()
    {
        if (!m_dragPreviewModel && m_dropError.empty() && m_dropAsset.model.empty()) return;
        m_dropAsset = {};
        m_dropMaterial.reset();
        m_dropError.clear();
        m_dragPreviewModel.reset();
        m_dragPreviewConstantBuffer.reset();
    }

    void KeplerEditor::onDrawDebug(DeviceContext& ctx, const DirectX::XMFLOAT4X4& view, const DirectX::XMFLOAT4X4& proj)
    {
        if (!m_camera.isFlight() && m_showCelestialBodyCreation && m_hasCelestialBodyPreview) {
            const double pixel = m_camera.isMap() ? m_camera.worldPerPixel(
                m_celestialBodyPreviewOrbit.absoluteWorldPosition, ImGui::GetIO().DisplaySize.y) : 0;
            m_celestialBodyPreviewVisualizer.update(m_graphicsEngine.getGraphicsDevice(), m_celestialBodyPreviewOrbit, pixel);
            m_celestialBodyPreviewVisualizer.draw(
                ctx,
                view,
                proj,
                m_celestialBodyPreviewOrbit,
                m_camera.renderSpace());
        }

        if (m_dragPreviewModel && m_dragPreviewConstantBuffer)
        {
            DirectX::XMFLOAT4X4 worldMatrix = m_camera.renderSpace().modelMatrix(
                m_dragPreviewTransform.getPosition(), m_dragPreviewTransform.getQuaternion(), m_dragPreviewTransform.getScale());
            auto& renderer = m_graphicsEngine.getRenderSystem();
            renderer.beginModelPass(ctx);
            renderer.drawModel(
                ctx,
                *m_dragPreviewModel,
                *m_dragPreviewConstantBuffer,
                worldMatrix, m_dropMaterial.get()
            );
            if (m_dropMaterial)
                m_graphicsEngine.drawBodyHalo(ctx, *m_dragPreviewModel, worldMatrix, *m_dropMaterial, view, proj);
            m_graphicsEngine.beginLineDebugPass(ctx);
        }
    }
}
