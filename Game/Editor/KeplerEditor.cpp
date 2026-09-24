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
    KeplerEditor::KeplerEditor(SceneEntityFactory& entityFactory, ComponentStorage<NameComponent>& names, ComponentStorage<TagComponent>& tags,
        TransformSystem& transforms, RenderComponentSystem& renderables, VisibilitySystem& visibility, OrbitSystem& orbitSystem,
        Simulator::TimeController& timeController, Camera& camera,
        AssetManager& assets, Display* display, GraphicsEngine& graphicsEngine)
        : m_entityFactory(entityFactory), m_names(names), m_tags(tags), m_transforms(transforms), m_renderables(renderables), m_visibility(visibility), m_orbitSystem(orbitSystem), m_timeController(timeController),
        m_camera(camera), m_assets(assets), m_display(display), m_graphicsEngine(graphicsEngine)
    {
    }

    KeplerEditor::~KeplerEditor() = default;

    void KeplerEditor::init()
    {
        m_uiManager.addPanel(std::make_shared<HierarchyPanel>(m_names, m_transforms, m_visibility, m_selectedEntity));
        m_uiManager.addPanel(std::make_shared<InspectorPanel>(
            m_selectedEntity,
            m_names,
            m_tags,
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
