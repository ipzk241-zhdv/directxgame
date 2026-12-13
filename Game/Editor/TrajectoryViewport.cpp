#include <Game/Editor/TrajectoryViewport.h>
#include <Game/Editor/ManeuverDraft.h>
#include <Game/Kepler/PredictionSession.h>
#include <DX3D/Game/RuntimeWorld.h>
#include <DX3D/Graphics/Rendering/GraphicsEngine.h>
#include <DX3D/InputSystem/Camera.h>
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace dx3d
{
    namespace {
        constexpr double uploadInterval = 1.0 / 60.0;
        constexpr double pickRadius = 10.0;
        constexpr ImU32 activeColor = IM_COL32(255, 255, 80, 255);

        ImVec2 pixels(const Vec3d& p) {
            return {static_cast<float>(p.x), static_cast<float>(p.y)};
        }

        void appendCross(std::vector<Vec3d>& points, const Vec3d& center, double radius) {
            for (const auto axis : {Vec3d(radius, 0, 0), Vec3d(0, radius, 0), Vec3d(0, 0, radius)}) {
                points.push_back(center - axis);
                points.push_back(center + axis);
            }
        }

        struct ScreenPoint {
            Vec3d pixel;
            double clipW;
        };

        struct LabelRect { ImVec2 min, max; };

        void placeLabel(const ImGuiViewport& viewport, const ImVec2& anchor,
            const std::string& text, std::vector<LabelRect>& occupied) {
            const ImVec2 measured = ImGui::CalcTextSize(text.c_str());
            const ImVec2 extent(measured.x + 10, measured.y + 8);
            if (extent.x > viewport.Size.x || extent.y > viewport.Size.y) return;

            // Try successively lower rows, skipping labels that would overlap.
            for (int row = 0; row < 8; ++row) {
                const ImVec2 top(
                    std::clamp(anchor.x + 18, viewport.Pos.x, viewport.Pos.x + viewport.Size.x - extent.x),
                    std::clamp(anchor.y + 18 + row * (extent.y + 4), viewport.Pos.y, viewport.Pos.y + viewport.Size.y - extent.y));
                const ImVec2 bottom(top.x + extent.x, top.y + extent.y);
                auto overlaps = [&](const LabelRect& rect) {
                    return top.x < rect.max.x && bottom.x > rect.min.x
                        && top.y < rect.max.y && bottom.y > rect.min.y;
                };
                if (std::any_of(occupied.begin(), occupied.end(), overlaps)) continue;
                occupied.push_back({top, bottom});

                auto* draw = ImGui::GetBackgroundDrawList();
                draw->AddLine(anchor, top, IM_COL32(220, 220, 220, 180));
                draw->AddRectFilled(top, bottom, IM_COL32(15, 18, 26, 220), 4);
                draw->AddText({top.x + 5, top.y + 4}, IM_COL32(255, 255, 255, 255), text.c_str());
                return;
            }
        }
    }

    // The same camera-relative projection is used for labels, handles and arc picking.
    struct TrajectoryViewport::Frame {
        DeviceContext& context;
        const DirectX::XMFLOAT4X4& view;
        const DirectX::XMFLOAT4X4& projection;
        const Simulator::OrbitData& origin;
        RenderSpace space;
        const ImGuiViewport& viewport = *ImGui::GetMainViewport();
        Vec3d mouse{ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y, 0};
        DirectX::XMMATRIX viewProjection = DirectX::XMMatrixMultiply(
            DirectX::XMLoadFloat4x4(&view), DirectX::XMLoadFloat4x4(&projection));

        void draw(Simulator::OrbitVisualizer& line) const {
            line.draw(context, view, projection, origin, space);
        }

        bool project(const Vec3d& point, ScreenPoint& screen, bool onScreenOnly = false) const {
            const auto local = space.position(point);
            const auto position = DirectX::XMVectorSet(local.x, local.y, local.z, 1);
            DirectX::XMFLOAT4 clip;
            DirectX::XMStoreFloat4(&clip, DirectX::XMVector4Transform(position, viewProjection));
            if (!(clip.w > 0 && clip.z >= 0 && clip.z <= clip.w)) return false;
            // Arc endpoints can be off-screen even when the cursor is on their chord.
            if (onScreenOnly && (std::abs(clip.x) > clip.w || std::abs(clip.y) > clip.w)) return false;
            screen.clipW = clip.w;
            screen.pixel = {
                viewport.Pos.x + (1 + clip.x / clip.w) * 0.5 * viewport.Size.x,
                viewport.Pos.y + (1 - clip.y / clip.w) * 0.5 * viewport.Size.y, 0};
            return std::isfinite(screen.pixel.x) && std::isfinite(screen.pixel.y);
        }
    };

    TrajectoryViewport::TrajectoryViewport(RuntimeWorld& world, Camera& camera, GraphicsEngine& graphics)
        : m_world(world), m_camera(camera), m_graphics(graphics) {
        auto& device = m_graphics.getGraphicsDevice();
        m_baseline.line.init(device);
        m_encounterMarkers.init(device);
        m_postBurn.line.init(device);
        m_nodeMarker.init(device);
        m_outline.init(device);
    }

    void TrajectoryViewport::invalidate(bool baselineChanged) {
        if (baselineChanged) m_baseline.uploadedSamples.reset();
        m_postBurn.uploadedSamples.reset();
    }

    void TrajectoryViewport::cancelInteraction() {
        m_drag.reset();
        m_hovered = false;
    }

    Vec3d TrajectoryViewport::anchor(Entity body) const {
        OrbitSystem::WorldState state;
        return m_world.orbitSystem.getWorldState(body, state, m_world.transforms) ? state.position : Vec3d{};
    }

    Vec3d TrajectoryViewport::nodePosition(const Simulator::ManeuverPreview& preview) const {
        const auto& before = preview.before;
        return before.position - before.referencePosition + anchor(before.referenceBody);
    }

    void TrajectoryViewport::publish(const Simulator::PredictionSession& session) {
        const double now = ImGui::GetTime();
        const bool due = now - m_lastUpload >= uploadInterval;
        // Throttle only intermediate samples, never the first or last visible change.
        auto needsUpload = [due](const Curve& curve, const Simulator::PredictionJob& job) {
            if (curve.uploadedSamples == job.visibleSamples()) return false;
            return !curve.uploadedSamples || due || job.done();
        };

        const auto* baseline = session.baseline();
        if (!baseline) return;
        if (needsUpload(m_baseline, *baseline)) {
            const auto& samples = baseline->result().samples;
            m_origin.absoluteWorldPosition = samples.empty() ? Vec3d{} : samples.front().position;
            uploadCurve(m_baseline, *baseline, session.entity(), true);
            m_lastUpload = now;
        }
        const auto* postBurn = session.postBurn();
        if (postBurn && needsUpload(m_postBurn, *postBurn)) {
            if (!m_postBurn.uploadedSamples) uploadOutline(session.preview());
            uploadCurve(m_postBurn, *postBurn, session.entity(), false);
            m_lastUpload = now;
        }
    }

    void TrajectoryViewport::uploadCurve(Curve& curve, const Simulator::PredictionJob& job,
        Entity target, bool segmentColors) {
        curve.geometry = Simulator::buildTrajectoryGeometry(job.result(), target,
            [this](Entity body) { return anchor(body); }, job.visibleSamples());

        const DirectX::XMFLOAT4 palette[] = {{0.1f, 1, 1, 1}, {1, 0.6f, 0.15f, 1}, {0.8f, 0.35f, 1, 1}};
        const DirectX::XMFLOAT4 magenta{1, 0.15f, 0.7f, 1};
        std::vector<Vec3d> points;
        std::vector<DirectX::XMFLOAT4> colors;
        points.reserve(2 * curve.geometry.edges.size());
        if (segmentColors) colors.reserve(2 * curve.geometry.edges.size());
        for (const auto& edge : curve.geometry.edges) {
            points.push_back(edge.from - m_origin.absoluteWorldPosition);
            points.push_back(edge.to - m_origin.absoluteWorldPosition);
            if (segmentColors) {
                colors.push_back(palette[edge.segment % 3]);
                colors.push_back(palette[edge.segment % 3]);
            }
        }
        curve.line.updatePolyline(m_graphics.getGraphicsDevice(), points,
            segmentColors ? palette[0] : magenta, true, segmentColors ? &colors : nullptr);
        curve.uploadedSamples = job.visibleSamples();
    }

    void TrajectoryViewport::uploadOutline(const Simulator::ManeuverPreview& preview) {
        const auto& orbit = preview.postOrbit;
        std::vector<Vec3d> dashes;
        if (preview.applied && orbit.Eccentricity < 1 && !orbit.vectorPropagation) {
            std::vector<Vec3d> outline;
            Simulator::Kepler::GetOrbitPoints(orbit, outline, 241, anchor(orbit.ParentEntity));
            for (size_t i = 1; i < outline.size(); i += 2) {
                dashes.push_back(outline[i - 1] - m_origin.absoluteWorldPosition);
                dashes.push_back(outline[i] - m_origin.absoluteWorldPosition);
            }
        }
        m_outline.updatePolyline(m_graphics.getGraphicsDevice(), dashes, {0.6f, 0.3f, 0.55f, 1}, true);
    }

    void TrajectoryViewport::draw(DeviceContext& ctx, const DirectX::XMFLOAT4X4& view, const DirectX::XMFLOAT4X4& proj,
        const Simulator::PredictionSession& session, const Simulator::ManeuverPlan& plan, ManeuverDraft& draft, bool locked) {
        const Frame frame{ctx, view, proj, m_origin, m_camera.renderSpace()};
        const bool showPostBurn = draft.previewEnabled && session.preview().applied;
        frame.draw(m_baseline.line);
        if (showPostBurn) drawPostBurn(frame, nodePosition(session.preview()));
        drawEncounters(frame, session.epoch());

        m_hovered = false;
        if (!editEnabled || locked) return;
        if (dragging()) updateDrag(frame.mouse, draft);

        // Handle tips take precedence over node rings, then arcs, then entity picking.
        const bool clickable = !ImGui::GetIO().WantCaptureMouse && !dragging()
            && !draft.refreshPending && !session.preparing();
        if (showPostBurn) drawHandles(frame, session.preview(), draft, clickable);
        if (draft.previewEnabled && !draft.refreshPending)
            drawStoredNodes(frame, session, plan, draft, clickable && !m_hovered);
        if (clickable && !m_hovered) pickArc(frame, session.epoch(), showPostBurn, draft);
    }

    void TrajectoryViewport::drawPostBurn(const Frame& frame, const Vec3d& node) {
        frame.draw(m_outline);
        m_graphics.beginLineDebugPass(frame.context, 3.0f);
        frame.draw(m_postBurn.line);
        m_graphics.beginLineDebugPass(frame.context);

        const double radius = std::max(1e-6, Vec3d::Distance(node, frame.space.origin) * 0.009 * markerScale);
        std::vector<Vec3d> cross;
        cross.reserve(6);
        appendCross(cross, node - m_origin.absoluteWorldPosition, radius);
        m_nodeMarker.updatePolyline(m_graphics.getGraphicsDevice(), cross, {1, 1, 0.1f, 1}, true);
        frame.draw(m_nodeMarker);
    }

    void TrajectoryViewport::drawEncounters(const Frame& frame, double epoch) {
        std::vector<Vec3d> crosses;
        std::vector<LabelRect> occupied;
        crosses.reserve(6 * m_baseline.geometry.markers.size());
        for (const auto& marker : m_baseline.geometry.markers) {
            const double radius = std::max(1e-6, Vec3d::Distance(marker.position, frame.space.origin) * 0.006 * markerScale);
            appendCross(crosses, marker.position - m_origin.absoluteWorldPosition, radius);

            ScreenPoint screen;
            if (!showLabels || !frame.project(marker.position, screen, true)) continue;
            const auto destination = m_world.names.has(marker.to) ? m_world.names.get(marker.to).name : "None/deleted";
            char prefix[96];
            std::snprintf(prefix, sizeof(prefix), "#%zu %s T+%.3f -> ", marker.segment,
                marker.departure ? "old frame" : "new frame", marker.epoch - epoch);
            placeLabel(frame.viewport, pixels(screen.pixel), prefix + destination, occupied);
        }
        m_encounterMarkers.updatePolyline(m_graphics.getGraphicsDevice(), crosses, {1, 1, 1, 1}, true);
        frame.draw(m_encounterMarkers);
    }

    void TrajectoryViewport::updateDrag(const Vec3d& mouse, ManeuverDraft& draft) {
        if (std::isfinite(handleSensitivity) && handleSensitivity > 0) {
            const auto& drag = *m_drag;
            double* components[] = {&draft.node.prograde, &draft.node.normal, &draft.node.radialOut};
            double& value = *components[drag.handle / 2];
            const double sign = drag.handle % 2 == 0 ? 1.0 : -1.0;
            const double travel = Vec3d::Dot(mouse - drag.startMouse, drag.direction);
            const double next = drag.initialValue + travel * handleSensitivity * sign;
            if (next != value) {
                value = next;
                draft.requestRefresh();
            }
        }
        if (!ImGui::IsMouseDown(0)) {
            m_drag.reset();
            draft.requestRefresh(true);
        }
    }

    void TrajectoryViewport::drawHandles(const Frame& frame, const Simulator::ManeuverPreview& preview,
        ManeuverDraft& draft, bool clickable) {
        const auto node = nodePosition(preview);
        ScreenPoint center;
        if (!frame.project(node, center)) return;

        const auto basis = Simulator::maneuverBasis(preview.relativeBefore);
        const Vec3d axes[] = {basis.prograde, basis.normal, basis.radialOut};
        const double values[] = {draft.node.prograde, draft.node.normal, draft.node.radialOut};
        const ImU32 colors[] = {IM_COL32(100, 255, 100, 255), IM_COL32(140, 160, 255, 255), IM_COL32(255, 120, 100, 255)};
        const char* labels[] = {"P+", "P-", "N+", "N-", "R+", "R-"};
        const double length = Vec3d::Distance(node, frame.space.origin) * 0.09;
        auto* draw = ImGui::GetBackgroundDrawList();
        for (int handle = 0; handle < 6; ++handle) {
            const int axis = handle / 2;
            if (axes[axis].sqrMagnitude() < 0.5) continue; // Undefined direction.
            const double sign = handle % 2 == 0 ? 1.0 : -1.0;
            ScreenPoint tip;
            if (!frame.project(node + axes[axis] * (length * sign), tip)) continue;
            const auto direction = tip.pixel - center.pixel;
            if (direction.magnitude() < 12) continue; // Nearly edge-on.
            draw->AddLine(pixels(center.pixel), pixels(tip.pixel), colors[axis], 2);
            draw->AddCircleFilled(pixels(tip.pixel), 6, colors[axis]);
            draw->AddText(pixels(tip.pixel + Vec3d{9, -8, 0}), colors[axis], labels[handle]);

            if (!clickable || Vec3d::Distance(frame.mouse, tip.pixel) >= pickRadius) continue;
            m_hovered = true;
            if (ImGui::IsMouseClicked(0))
                m_drag = Drag{handle, values[axis], frame.mouse, direction.normalized()};
        }
    }

    void TrajectoryViewport::drawStoredNodes(const Frame& frame, const Simulator::PredictionSession& session,
        const Simulator::ManeuverPlan& plan, ManeuverDraft& draft, bool clickable) {
        int hovered = -1;
        double nearest = 12;
        auto drawRing = [&](int index, const Vec3d& position) {
            ScreenPoint screen;
            if (!frame.project(position, screen, true)) return;
            const bool active = index == draft.planIndex;
            const ImU32 color = active ? activeColor : IM_COL32(255, 100, 210, 255);
            auto* draw = ImGui::GetBackgroundDrawList();
            draw->AddCircle(pixels(screen.pixel), active ? 10.0f : 8.0f, color, 0, 2.5f);
            char label[32];
            std::snprintf(label, sizeof(label), "M%d", index + 1);
            draw->AddText(pixels(screen.pixel + Vec3d{12, -8, 0}), color, label);

            const double distance = Vec3d::Distance(frame.mouse, screen.pixel);
            if (clickable && distance < nearest) {
                nearest = distance;
                hovered = index;
            }
        };

        // Match exact reached burns, never guess a stored position from a sampled chord.
        auto drawReached = [&](double epoch, const Vec3d& position) {
            for (size_t i = 0; i < plan.nodes.size(); ++i) {
                const auto& node = plan.nodes[i];
                if (node.entity == session.entity() && node.epoch == epoch && static_cast<int>(i) != draft.planIndex) {
                    drawRing(static_cast<int>(i), position);
                    return;
                }
            }
        };
        for (const auto& event : session.priorBurnEvents()) {
            if (event.entity == session.entity())
                drawReached(event.epoch, event.position - event.fromOrigin + anchor(event.from));
        }
        if (session.preview().applied) {
            for (const auto& marker : m_postBurn.geometry.maneuverMarkers)
                drawReached(marker.epoch, marker.position);
            if (draft.planIndex >= 0) drawRing(draft.planIndex, nodePosition(session.preview()));
        }

        if (hovered < 0) return;
        m_hovered = true;
        if (ImGui::IsMouseClicked(0) && hovered != draft.planIndex)
            draft.selectStored(hovered, plan.nodes[hovered]);
    }

    void TrajectoryViewport::pickArc(const Frame& frame, double epoch, bool includePostBurn, ManeuverDraft& draft) {
        double bestDistance = pickRadius;
        double bestEpoch = 0;
        Vec3d closest;
        auto consider = [&](const Simulator::TrajectoryEdge& edge) {
            ScreenPoint a, b;
            if (!frame.project(edge.from, a) || !frame.project(edge.to, b)) return;
            const auto chord = b.pixel - a.pixel;
            if (chord.sqrMagnitude() < 1e-8) return;
            const double fraction = std::clamp(Vec3d::Dot(frame.mouse - a.pixel, chord) / chord.sqrMagnitude(), 0.0, 1.0);
            const auto point = a.pixel + chord * fraction;
            const double distance = Vec3d::Distance(frame.mouse, point);
            if (distance >= bestDistance) return;
            const double candidate = Simulator::trajectoryEpochAtScreenFraction(edge, fraction, a.clipW, b.clipW);
            if (candidate <= epoch) return;
            bestDistance = distance;
            bestEpoch = candidate;
            closest = point;
        };
        for (const auto& edge : m_baseline.geometry.edges) consider(edge);
        if (includePostBurn)
            for (const auto& edge : m_postBurn.geometry.edges) consider(edge);

        if (bestDistance >= pickRadius) return;
        m_hovered = true;
        ImGui::GetBackgroundDrawList()->AddCircle(pixels(closest), 9, activeColor, 0, 2);
        if (ImGui::IsMouseClicked(0)) draft.moveTo(bestEpoch);
    }
}
