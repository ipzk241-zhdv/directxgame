#include <Game/Editor/InspectorPanel.h>
#include <Game/Editor/AssetBrowserPanel.h>
#include <DX3D/Graphics/Importers/AssetManager.h>
#include <imgui.h>
#include <cstring>
#include <algorithm>

namespace dx3d
{
    InspectorPanel::InspectorPanel(
        Entity& selectedEntity,
        ComponentStorage<NameComponent>& names,
        ComponentStorage<TagComponent>& tags,
        ComponentStorage<CelestialBodyComponent>& celestialBodies,
        TransformSystem& transforms,
        RenderComponentSystem& renderables,
        AssetManager& assets,
        std::shared_ptr<AssetBrowserPanel> browser,
        OrbitSystem* orbitSystem)
        : UIPanel("Inspector"),
        m_selectedEntity(selectedEntity),
        m_names(names),
        m_tags(tags),
        m_celestialBodies(celestialBodies),
        m_transforms(transforms),
        m_renderables(renderables),
        m_assets(assets),
        m_browser(std::move(browser)),
        m_orbitSystem(orbitSystem)
    {
        this->alignment = PanelAlignment::Right;
        this->width = 300.0f;
    }

    void InspectorPanel::init() {}

    void InspectorPanel::drawMaterial(RenderComponent& render)
    {
        if (m_materialSelection != m_selectedEntity) {
            m_materialSelection = m_selectedEntity;
            m_materialError.clear();
        }
        auto& material = render.materialOverride;
        ImGui::TextUnformatted("Material override");
        ImGui::Button(material ? material->name.c_str() : "Imported (drop material here)", ImVec2(-1, 0));
        if (ImGui::BeginDragDropTarget()) {
            if (const auto* payload = ImGui::AcceptDragDropPayload(AssetBrowserPanel::MaterialFile)) {
                try {
                    material = m_assets.getSurface(static_cast<const char*>(payload->Data));
                    m_materialError.clear();
                } catch (const std::exception& ex) {
                    m_materialError = ex.what();
                }
            }
            ImGui::EndDragDropTarget();
        }
        if (material) {
            drawSurfaceControls(material);
            if (m_edits.dirty(*material)) {
                ImGui::TextColored(ImVec4(1, 0.78f, 0.25f, 1), "Unsaved shared changes");
                if (ImGui::Button("Save shared")) {
                    try {
                        m_edits.save(m_assets, *material);
                        m_materialError.clear();
                    } catch (const std::exception& e) { m_materialError = e.what(); }
                }
                ImGui::SameLine();
                if (ImGui::Button("Revert")) {
                    m_edits.revert(*material);
                    m_materialError.clear();
                }
            }
        }
        drawMaterialCopy(render);
        if (material && material->star) {
            ImGui::Separator();
            ImGui::TextUnformatted("Starlight (this object)");
            ImGui::SliderFloat("Intensity", &render.starLight.intensity, 0, 50, "%.2f",
                ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
            ImGui::SliderFloat("Half distance", &render.starLight.halfDistance, 0.01f,
                m_orbitSystem && m_orbitSystem->units() == Simulator::UnitSystem::SI
                    ? StarLightSettings::maxHalfDistance : 1000000.0f, "%.5g",
                ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Distance in scene units where light strength drops to 50%%.");
            ImGui::Separator();
        }
        if (material && ImGui::SmallButton("Restore imported materials")) {
            material.reset();
            m_materialError.clear();
        }
        if (!m_materialError.empty()) ImGui::TextWrapped("%s", m_materialError.c_str());
    }

    void InspectorPanel::drawMapPicker(const std::shared_ptr<Material>& material, MaterialEdits::Map slot)
    {
        const bool color = slot == MaterialEdits::Map::Color;
        const auto& path = color ? material->diffuseTexturePath : material->roughnessTexturePath;
        const auto slash = path.find_last_of("/\\");
        const auto current = path.substr(slash == std::string::npos ? 0 : slash + 1);
        if (!ImGui::BeginCombo(color ? "Color map" : "Rough. map", current.empty() ? "None" : current.c_str())) return;
        auto choose = [&](const std::string& file) {
            if (!ImGui::Selectable(file.empty() ? "None" : file.c_str(), file.empty() ? path.empty() : file == current))
                return;
            try {
                m_edits.setMap(m_assets, material, slot, file);
                m_materialError.clear();
            } catch (const std::exception& e) { m_materialError = e.what(); }
        };
        choose("");
        for (const auto& file : m_browser->textures()) choose(file);
        ImGui::EndCombo();
    }

    void InspectorPanel::drawSurfaceControls(const std::shared_ptr<Material>& material)
    {
        const auto& renders = m_renderables.getRawData();
        const auto users = std::count_if(renders.begin(), renders.end(),
            [&](const auto& item) { return item.materialOverride == material; });
        if (users > 1) ImGui::TextDisabled("Shared by %d objects", static_cast<int>(users));
        SurfaceControls draft(*material);
        bool changed = ImGui::ColorEdit3("Albedo", &draft.color.x);
        int shader = draft.star ? 1 : 0;
        if (ImGui::Combo("Shader", &shader, "Basic\0Star\0")) {
            if (users > 1) {
                m_switchOnCopy = true;
                m_newMaterialName[0] = 0;
                m_materialError.clear();
                ImGui::OpenPopup("Create material");
            } else {
                draft.star = shader == 1;
                changed = true;
            }
        }
        if (draft.star) {
            ImGui::TextDisabled("Designed for a centered sphere.");
            changed |= ImGui::SliderFloat("Glow", &draft.glow, 0, 2, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            changed |= ImGui::SliderFloat("Glow width", &draft.glowWidth, 0.1f, 3, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        } else {
            changed |= ImGui::Checkbox("Unlit", &draft.unlit);
            drawMapPicker(material, MaterialEdits::Map::Color);
        }
        if (!draft.star && !draft.unlit) {
            drawMapPicker(material, MaterialEdits::Map::Roughness);
            changed |= ImGui::Checkbox("Smooth sphere", &draft.smoothSphere);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Use radial normals on a centered, uniformly scaled sphere.");
            if (draft.smoothSphere) {
                changed |= ImGui::SliderFloat("Atmosphere", &draft.atmosphere, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                if (draft.atmosphere > 0) {
                    changed |= ImGui::ColorEdit3("Sky tint", &draft.atmosphereColor.x);
                    changed |= ImGui::SliderFloat("Halo width", &draft.atmosphereWidth, 0.01f, 0.2f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                }
            }
            changed |= ImGui::SliderFloat("Roughness", &draft.roughness, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            changed |= ImGui::SliderFloat("Metallic", &draft.metallic, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        }
        changed |= ImGui::SliderFloat("Emission", &draft.emission, 0, 16, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        if (changed) m_edits.preview(material, draft);
    }

    void InspectorPanel::drawMaterialCopy(RenderComponent& render)
    {
        const bool copy = render.materialOverride != nullptr;
        if (ImGui::Button(copy ? "Save as copy..." : "New material...")) {
            m_switchOnCopy = false;
            m_newMaterialName[0] = 0;
            m_materialError.clear();
            ImGui::OpenPopup("Create material");
        }
        if (!ImGui::BeginPopupModal("Create material", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::InputText("Name", m_newMaterialName, sizeof(m_newMaterialName));
        if (m_switchOnCopy && copy)
            ImGui::Text("Switch to %s on this object only with a named copy.", render.materialOverride->star ? "Basic" : "Star");
        else ImGui::TextDisabled(copy ? "Keep this look here and restore the shared original."
                                 : "Start with a white material on this object.");
        if (ImGui::Button("Create and assign")) {
            try {
                if (m_switchOnCopy && copy)
                    m_edits.switchOnCopy(m_assets, render.materialOverride, m_newMaterialName, !render.materialOverride->star);
                else
                    m_edits.saveCopy(m_assets, render.materialOverride, m_newMaterialName);
                m_browser->refreshAssets();
                m_materialError.clear();
                ImGui::CloseCurrentPopup();
            } catch (const std::exception& e) { m_materialError = e.what(); }
        }
        if (m_switchOnCopy && copy) {
            ImGui::SameLine();
            if (ImGui::Button("Switch all (shared)")) {
                SurfaceControls draft(*render.materialOverride);
                draft.star = !draft.star;
                m_edits.preview(render.materialOverride, draft);
                m_materialError.clear();
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            m_materialError.clear();
            ImGui::CloseCurrentPopup();
        }
        if (!m_materialError.empty()) ImGui::TextWrapped("%s", m_materialError.c_str());
        ImGui::EndPopup();
    }

    void InspectorPanel::updateContent()
    {
        if (!m_selectedEntity.isNull() && m_transforms.hasTransform(m_selectedEntity))
        {
            const char* selectedName = m_names.has(m_selectedEntity)
                ? m_names.get(m_selectedEntity).name.c_str()
                : "Unnamed Entity";

            ImGui::Text("Name: %s", selectedName);
            ImGui::Separator();

            if (ImGui::CollapsingHeader("General", ImGuiTreeNodeFlags_DefaultOpen))
            {
                if (m_names.has(m_selectedEntity)) {
                    char nameBuf[128];
                    strncpy_s(nameBuf, m_names.get(m_selectedEntity).name.c_str(), sizeof(nameBuf));
                    if (ImGui::InputText("Name", nameBuf, sizeof(nameBuf))) {
                        m_names.get(m_selectedEntity).name = nameBuf;
                    }
                }
                else {
                    ImGui::TextDisabled("This entity has no NameComponent.");
                }

                if (m_tags.has(m_selectedEntity)) {
                    char tagBuf[128];
                    strncpy_s(tagBuf, m_tags.get(m_selectedEntity).tag.c_str(), sizeof(tagBuf));
                    if (ImGui::InputText("Tag", tagBuf, sizeof(tagBuf))) {
                        m_tags.get(m_selectedEntity).tag = tagBuf;
                    }
                }

                auto& hierarchy = m_transforms.getHierarchy(m_selectedEntity);
                ImGui::Checkbox("Inherit Position", &hierarchy.inheritPosition);
                ImGui::Checkbox("Inherit Rotation", &hierarchy.inheritRotation);
                ImGui::Checkbox("Inherit Scale", &hierarchy.inheritScale);
            }

            if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen))
            {
                Transform workingTransform = m_transforms.getTransform(m_selectedEntity);
                bool transformChanged = false;

                dx3d::Vec3d pos = workingTransform.getPosition();
                float dragSpeed = 0.1f;
                if (ImGui::DragScalarN("Position", ImGuiDataType_Double, &pos.x, 3, dragSpeed))
                {
                    workingTransform.setPosition(pos);
                    transformChanged = true;
                }

                DirectX::XMFLOAT3 rot = workingTransform.getEuler();
                if (ImGui::DragFloat3("Rotation", &rot.x, 0.05f)) {
                    workingTransform.setEuler(rot);
                    transformChanged = true;
                }

                DirectX::XMFLOAT3 sca = workingTransform.getScale();
                if (ImGui::DragFloat3("Scale", &sca.x, 0.1f)) {
                    workingTransform.setScale(sca);
                    transformChanged = true;
                }

                if (transformChanged) {
                    m_transforms.setTransform(m_selectedEntity, workingTransform);
                }
            }

            if (m_renderables.has(m_selectedEntity))
            {
                ImGui::Separator();
                if (ImGui::CollapsingHeader("Render Component", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    auto& renderable = m_renderables.get(m_selectedEntity);
                    ImGui::Checkbox("Visible", &renderable.visible);
                    ImGui::Checkbox("Casts Shadow", &renderable.castsShadow);
                    ImGui::Text("Model: %s", renderable.model ? "Assigned" : "None");
                    drawMaterial(renderable);
                }
            }

            if (m_celestialBodies.has(m_selectedEntity))
            {
                ImGui::Separator();
                if (ImGui::CollapsingHeader("Celestial Body", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    auto& body = m_celestialBodies.get(m_selectedEntity);
                    if (m_orbitSystem && m_orbitSystem->units() == Simulator::UnitSystem::SI)
                        ImGui::TextDisabled("SI: kg, m, m/s");
                    const double minMass = 0.001;
                    const double minRadius = 0.001;
                    const bool massChanged = ImGui::DragScalar("Mass", ImGuiDataType_Double, &body.mass, 10.0f, &minMass);
                    ImGui::DragScalar("Radius", ImGuiDataType_Double, &body.radius, 0.1f, &minRadius);
                    if (ImGui::Checkbox("Eligible gravity source", &body.providesGravity)) {
                        if (!body.providesGravity) body.systemRoot = false;
                        if (body.providesGravity && m_orbitSystem && m_orbitSystem->hasOrbit(m_selectedEntity))
                            m_orbitSystem->getOrbit(m_selectedEntity).attractorPolicy = Simulator::AttractorPolicy::Manual;
                    }
                    ImGui::TextDisabled("Disabling does not detach existing satellites.");
                    const bool parentless = !m_orbitSystem || !m_orbitSystem->hasOrbit(m_selectedEntity)
                        || m_orbitSystem->getOrbit(m_selectedEntity).ParentEntity.isNull();
                    ImGui::BeginDisabled(!parentless || !body.providesGravity);
                    bool root = body.systemRoot;
                    if (ImGui::Checkbox("System root (fallback attractor)", &root)) {
                        for (Entity e : m_celestialBodies.getRawEntities()) m_celestialBodies.get(e).systemRoot = false;
                        body.systemRoot = root;
                    }
                    ImGui::EndDisabled();

                    // OrbitData remains the patched-conic solver's current input.
                    // Keep it synchronized until SOI moves attractor mass lookup here.
                    if (massChanged && m_orbitSystem && m_orbitSystem->hasOrbit(m_selectedEntity)) {
                        auto& orbit = m_orbitSystem->getOrbit(m_selectedEntity);
                        orbit.BodyMass = body.mass;
                        // The body's mass changes its derived Laplace SOI.
                        orbit.elementsDirty = true;
                    }
                    if (massChanged && m_orbitSystem) {
                        m_orbitSystem->setAttractorMassForChildren(m_selectedEntity, body.mass);
                    }
                }
            }

            if (m_orbitSystem && m_orbitSystem->hasOrbit(m_selectedEntity))
            {
                ImGui::Separator();
                if (ImGui::CollapsingHeader("Orbit Dynamics", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    auto& orbit = m_orbitSystem->getOrbit(m_selectedEntity);
                    bool physicsChanged = false;

                    const char* parentName = orbit.ParentEntity.isNull() ? "None (free flight)"
                        : (m_names.has(orbit.ParentEntity) ? m_names.get(orbit.ParentEntity).name.c_str() : "Unnamed");
                    static bool conversionFailed = false;
                    ImGui::BeginDisabled(m_celestialBodies.has(m_selectedEntity) && m_celestialBodies.get(m_selectedEntity).systemRoot);
                    if (ImGui::BeginCombo("Attractor", parentName)) {
                        if (ImGui::Selectable("None (free flight)", orbit.ParentEntity.isNull())) {
                            conversionFailed = !m_orbitSystem->changeAttractor(m_selectedEntity, Entity::Null, 0.0, m_transforms);
                        }
                        for (Entity candidate : m_celestialBodies.getRawEntities()) {
                            if (!m_celestialBodies.get(candidate).providesGravity
                                || !m_orbitSystem->canUseAttractor(m_selectedEntity, candidate)) continue;
                            ImGui::PushID(static_cast<int>(candidate.id));
                            const char* label = m_names.has(candidate) ? m_names.get(candidate).name.c_str() : "Unnamed";
                            const std::string displayLabel = std::string(label) + " [" + std::to_string(candidate.id) + "]";
                            if (ImGui::Selectable(displayLabel.c_str(), orbit.ParentEntity == candidate)) {
                                conversionFailed = !m_orbitSystem->changeAttractor(m_selectedEntity, candidate,
                                    m_celestialBodies.get(candidate).mass, m_transforms);
                            }
                            ImGui::PopID();
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::EndDisabled();
                    ImGui::TextDisabled("Changing attractor preserves world position and velocity.");
                    const bool source = m_celestialBodies.has(m_selectedEntity) && m_celestialBodies.get(m_selectedEntity).providesGravity;
                    ImGui::BeginDisabled(source);
                    int policy = orbit.attractorPolicy == Simulator::AttractorPolicy::Automatic ? 1 : 0;
                    if (ImGui::Combo("Attractor selection", &policy, "Manual\0Automatic\0"))
                        orbit.attractorPolicy = policy == 1 ? Simulator::AttractorPolicy::Automatic : Simulator::AttractorPolicy::Manual;
                    ImGui::EndDisabled();
                    if (source) ImGui::TextWrapped("Gravity sources use Manual mode. Disable Eligible gravity source to use this body as an automatic traveller.");
                    if (conversionFailed) ImGui::TextWrapped("Cannot convert: cyclic hierarchy, invalid state, mass, or position at the attractor centre.");

                    ImGui::TextDisabled("Relative State Vectors");
                    physicsChanged |= ImGui::DragScalarN("Rel Position", ImGuiDataType_Double, &orbit.positionRelativeToAttractor.x, 3, 0.5f);
                    physicsChanged |= ImGui::DragScalarN("Rel Velocity", ImGuiDataType_Double, &orbit.velocityRelativeToAttractor.x, 3, 0.05f);

                    ImGui::Separator();
                    ImGui::TextDisabled("Physics Parameters");
                    if (ImGui::Checkbox("Freeze Body (Pause Physics)", &orbit.isFrozen)) {
                        if (!orbit.isFrozen) orbit.elementsDirty = true;
                    }

                    ImGui::Text("Attractor Mass: %.2f", orbit.AttractorMass);

                    if (physicsChanged) {
                        orbit.elementsDirty = true;
                    }

                    ImGui::Separator();
                    ImGui::TextDisabled("Orbital Elements (Read-Only)");
                    ImGui::Text("Eccentricity: %.4f", orbit.Eccentricity);
                    if (orbit.vectorPropagation)
                        ImGui::TextWrapped("State-vector propagation (radial/near-parabolic). Conventional axis/period values are unavailable; radial paths have no conic line.");
                    else ImGui::Text("Semi-Major Axis: %.2f", orbit.SemiMajorAxis);
                    if (m_orbitSystem->units() == Simulator::UnitSystem::SI)
                        ImGui::Text("Period: %.2f s (%.4f days)", orbit.Period, Simulator::SI::days(orbit.Period));
                    else
                        ImGui::Text("Period: %.2f scene units", orbit.Period);
                    if (m_celestialBodies.has(m_selectedEntity) && m_celestialBodies.get(m_selectedEntity).systemRoot)
                        ImGui::TextWrapped("SOI: system root. Outside local spheres, automatic travellers use this body. No outer sphere is drawn.");
                    else
                        ImGui::Text("SOI Radius: %.2f", orbit.SphereOfInfluenceRadius);

                    ImGui::Separator();
                    ImGui::TextDisabled("Rendering");
                    ImGui::Checkbox("Freeze Color", &orbit.freezeColor);
                    if (orbit.freezeColor) {
                        ImGui::ColorEdit4("Orbit Color", &orbit.orbitColor.x);
                        orbit.visualDirty = true;
                    }
                }
            }
        }
        else
        {
            ImGui::TextColored(ImVec4(0.5f, 0.5f, 0.5f, 1.0f), "Select an entity in the Hierarchy.");
        }
    }
}
