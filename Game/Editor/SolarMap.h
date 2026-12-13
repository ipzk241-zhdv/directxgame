#pragma once
#include <DX3D/Game/RuntimeWorld.h>
#include <DX3D/InputSystem/Camera.h>
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace dx3d {
    // Presentation only. The tracked entity can differ from the selection,
    // e.g. when the user clicks empty space to dismiss the Inspector.
    class SolarMap {
    public:
        void reset() {
            m_target = Entity::Null;
            m_flightTarget = Entity::Null;
            m_mapSelection = Entity::Null;
            m_dropped = Entity::Null;
            m_markers.clear();
        }

        void keepViewAfterDrop(Entity e) { m_dropped = e; }

        Entity overview(const RuntimeWorld& world, Camera& camera) {
            Entity root;
            for (auto e : world.celestialBodies.getRawEntities())
                if (world.celestialBodies.get(e).systemRoot) root = e;
            if (!world.transforms.hasTransform(root)) return Entity::Null;

            const auto center = world.transforms.getWorld(root).position;
            const double radius = world.celestialBodies.get(root).radius;
            double extent = radius;
            for (auto e : world.celestialBodies.getRawEntities()) {
                if (!world.transforms.hasTransform(e)) continue;
                const auto& body = world.celestialBodies.get(e);
                extent = std::max(extent, Vec3d::Distance(center, world.transforms.getWorld(e).position) + body.radius);
            }
            camera.focusMap(center, radius, 0.65 * extent);
            m_target = root;
            m_dropped = Entity::Null;
            return root;
        }

        static Entity initialTarget(const RuntimeWorld& world) {
            // Start on the largest orbiting gravity source, falling back to the root.
            Entity root, planet;
            double largest = 0;
            for (Entity e : world.celestialBodies.getRawEntities()) {
                const auto& body = world.celestialBodies.get(e);
                if (body.systemRoot) root = e;
                else if (body.providesGravity && body.mass > largest && world.orbitSystem.hasOrbit(e)) {
                    planet = e;
                    largest = body.mass;
                }
            }
            if (!planet.isNull()) return planet;
            if (!root.isNull()) return root;
            const auto& entities = world.transforms.getRawEntities();
            return entities.empty() ? Entity::Null : entities.front();
        }

        void follow(const RuntimeWorld& world, Camera& camera, Entity selection, bool refocus = false) {
            if (refocus || selection != m_dropped) m_dropped = Entity::Null;
            const Entity e = selection.isNull() || selection == m_dropped ? m_target : selection;
            if (!world.transforms.hasTransform(e)) return;
            const auto& transform = world.transforms.getWorld(e);
            if (e == m_target && !refocus) {
                camera.setOrbitTarget(transform.position);
                return;
            }
            double radius = transform.scale.x;
            double framingRadius = 0;
            if (world.celestialBodies.has(e)) {
                const auto& body = world.celestialBodies.get(e);
                radius = body.radius;
                // Keep the host planet in view when selecting a tiny traveller.
                if (!body.providesGravity && world.orbitSystem.hasOrbit(e)) {
                    const auto parent = world.orbitSystem.getOrbit(e).ParentEntity;
                    if (world.celestialBodies.has(parent))
                        framingRadius = world.celestialBodies.get(parent).radius;
                }
            }
            camera.focusMap(transform.position, radius, framingRadius);
            m_target = e;
        }

        // A camera lock is independent of Inspector selection. Prefer a traveller
        // orbiting the selected planet; otherwise inspect the selected model.
        bool enterFlight(const RuntimeWorld& world, Camera& camera, Entity selection) {
            if (!camera.isMap()) return false;
            Entity target = selection.isNull() ? m_target : selection;
            if (world.celestialBodies.has(target) && world.celestialBodies.get(target).providesGravity) {
                for (Entity e : world.orbitSystem.getRawEntities()) {
                    if (world.orbitSystem.getOrbit(e).ParentEntity == target &&
                        world.celestialBodies.has(e) && !world.celestialBodies.get(e).providesGravity &&
                        world.transforms.hasTransform(e) && world.renderables.has(e)) {
                        target = e;
                        break;
                    }
                }
            }
            if (!world.registry.isValid(target) || !world.transforms.hasTransform(target)) return false;
            m_mapSelection = selection;
            m_flightTarget = target;
            m_markers.clear();
            focusFlight(world, camera);
            return true;
        }

        Entity flightTarget() const { return m_flightTarget; }

        void focusFlight(const RuntimeWorld& world, Camera& camera) const {
            const auto& transform = world.transforms.getWorld(m_flightTarget);
            const auto& scale = transform.scale;
            double radius = std::max({std::abs(scale.x), std::abs(scale.y), std::abs(scale.z)});
            if (world.celestialBodies.has(m_flightTarget))
                radius = world.celestialBodies.get(m_flightTarget).radius;

            // Start on the outward side so the parent is behind the craft.
            Vec3d direction{};
            if (world.orbitSystem.hasOrbit(m_flightTarget)) {
                const Entity parent = world.orbitSystem.getOrbit(m_flightTarget).ParentEntity;
                if (world.transforms.hasTransform(parent))
                    direction = world.transforms.getWorld(parent).position - transform.position;
            }
            camera.focusFlight(transform.position, radius, direction);
        }

        Entity returnFromFlight(const RuntimeWorld& world, Camera& camera) {
            camera.returnToMap();
            m_flightTarget = Entity::Null;
            if (!world.registry.isValid(m_target)) m_target = Entity::Null;
            const Entity selection = world.registry.isValid(m_mapSelection) ? m_mapSelection : Entity::Null;
            if (camera.isOrbiting()) {
                if (m_target.isNull() && selection.isNull()) return overview(world, camera);
                follow(world, camera, selection);
            }
            return selection;
        }

        // Tiny bodies stay selectable without inflating their physical meshes.
        void drawMarkers(const RuntimeWorld& world, const Camera& camera, Entity selected) {
            using namespace DirectX;
            m_markers.clear();
            const auto space = camera.renderSpace();
            const auto vp = XMLoadFloat4x4(&camera.getViewMatrix()) * XMLoadFloat4x4(&camera.getProjectionMatrix());
            const auto size = ImGui::GetIO().DisplaySize;
            auto* draw = ImGui::GetBackgroundDrawList();
            for (Entity e : world.renderables.getRawEntities()) {
                if (!world.transforms.hasTransform(e) || !world.renderables.get(e).visible) continue;
                const auto& transform = world.transforms.getWorld(e);
                const auto* body = world.celestialBodies.has(e) ? &world.celestialBodies.get(e) : nullptr;
                const auto p = space.position(transform.position);
                XMFLOAT4 clip;
                XMStoreFloat4(&clip, XMVector4Transform(XMVectorSet(p.x, p.y, p.z, 1), vp));
                if (clip.w <= 0 || clip.z < 0 || clip.z > clip.w ||
                    std::abs(clip.x) > clip.w || std::abs(clip.y) > clip.w) continue;
                const float pixels = space.length(body ? body->radius : transform.scale.x) * camera.getProjectionMatrix()._22 * size.y / (2 * clip.w);
                if (pixels >= 7) continue;
                const ImVec2 point{(1 + clip.x / clip.w) * size.x / 2, (1 - clip.y / clip.w) * size.y / 2};
                const auto name = world.names.has(e) ? world.names.get(e).name.c_str() : "Object";
                const ImU32 tint = body && body->providesGravity ? IM_COL32(137,211,255,255) : IM_COL32(255,211,106,255);
                const ImU32 color = e == selected ? IM_COL32_WHITE : tint;
                draw->AddCircle(point, 6, color, 16, 1.5f);
                if (e == selected) draw->AddCircle(point, 9, color, 20);

                // Keep the anchor exact. Separate labels even when the Moon
                // and the probe project onto the same pixel as Earth.
                const auto text = ImGui::CalcTextSize(name);
                const float width = text.x + 12, height = text.y + 6;
                const float x = point.x + width + 14 < size.x ? point.x + 14 : point.x - width - 14;
                for (int row = 0; row < 15; ++row) {
                    const int offset = row % 2 ? (row + 1) / 2 : -row / 2;
                    const float y = point.y - height / 2 + offset * (height + 2);
                    if (y < 0 || y + height > size.y) continue;
                    const ImVec2 min{x, y}, max{x + width, y + height};
                    const bool overlaps = std::any_of(m_markers.begin(), m_markers.end(), [&](const Marker& other) {
                        return min.x < other.max.x && max.x > other.min.x && min.y < other.max.y && max.y > other.min.y;
                    });
                    if (overlaps) continue;
                    draw->AddLine(point, {x > point.x ? x : max.x, y + height / 2}, color);
                    draw->AddRectFilled(min, max, IM_COL32(7,14,24,210), 4);
                    draw->AddText({x + 6, y + 3}, color, name);
                    m_markers.push_back({point, min, max, e});
                    break;
                }
            }
        }

        Entity pickMarker(float x, float y) const {
            for (auto it = m_markers.rbegin(); it != m_markers.rend(); ++it) {
                const float dx = it->point.x - x, dy = it->point.y - y;
                if ((x >= it->min.x && x <= it->max.x && y >= it->min.y && y <= it->max.y)
                    || dx * dx + dy * dy <= 100) return it->entity;
            }
            return Entity::Null;
        }

    private:
        struct Marker { ImVec2 point, min, max; Entity entity; };
        std::vector<Marker> m_markers;
        Entity m_target;
        Entity m_dropped;
        Entity m_flightTarget;
        Entity m_mapSelection;
    };
}
