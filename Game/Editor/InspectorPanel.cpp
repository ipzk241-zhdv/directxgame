#include <Game/Editor/InspectorPanel.h>
#include <imgui.h>
#include <cstring>

namespace dx3d
{
    InspectorPanel::InspectorPanel(
        Entity& selectedEntity,
        ComponentStorage<NameComponent>& names,
        ComponentStorage<TagComponent>& tags,
        ComponentStorage<CelestialBodyComponent>& celestialBodies,
        TransformSystem& transforms,
        RenderComponentSystem& renderables,
        OrbitSystem* orbitSystem)
        : UIPanel("Inspector"),
        m_selectedEntity(selectedEntity),
        m_names(names),
        m_tags(tags),
        m_celestialBodies(celestialBodies),
        m_transforms(transforms),
        m_renderables(renderables),
        m_orbitSystem(orbitSystem)
    {
        this->alignment = PanelAlignment::Right;
        this->width = 300.0f;
    }

    void InspectorPanel::init() {}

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
                }
            }

            if (m_celestialBodies.has(m_selectedEntity))
            {
                ImGui::Separator();
                if (ImGui::CollapsingHeader("Celestial Body", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    auto& body = m_celestialBodies.get(m_selectedEntity);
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
                    ImGui::Text("Period: %.2f Days", orbit.Period);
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
