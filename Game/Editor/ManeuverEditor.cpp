#include <Game/Editor/ManeuverEditor.h>
#include <DX3D/Game/RuntimeWorld.h>
#include <DX3D/InputSystem/Camera.h>
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace dx3d {
    namespace {
        const char* forecastStatus(const Simulator::PredictionJob& job) {
            using Stop = Simulator::PredictionStop;
            switch (job.stopReason()) {
            case Stop::Running:
                return job.checkingReturn() ? "checking a second lap" : "calculating";
            case Stop::ManualEnd: return "manual horizon reached";
            case Stop::RepeatedOrbit: return "orbit repeated twice (one lap shown)";
            case Stop::OpenWindow: return "limited window (no usable period)";
            case Stop::CallLimit: return "partial - solver call limit";
            case Stop::SampleLimit: return "partial - sample limit";
            case Stop::Error: return "prediction error";
            }
            return "unknown";
        }

        bool budgetExhausted(const Simulator::PredictionJob* job) {
            using Stop = Simulator::PredictionStop;
            return job && (job->stopReason() == Stop::CallLimit || job->stopReason() == Stop::SampleLimit);
        }

        // Changed inputs invalidate all cached snapshots. Reuse a flat buffer:
        // selection and physics edits must be detected even while time is paused.
        void captureInputs(const RuntimeWorld& world, std::vector<double>& input) {
            input.clear();
            input.push_back(static_cast<double>(world.orbitSystem.getRawEntities().size()));
            world.orbitSystem.forEach([&](Entity e, const Simulator::OrbitData& orbit) {
                const auto& r = orbit.positionRelativeToAttractor;
                const auto& v = orbit.velocityRelativeToAttractor;
                input.insert(input.end(), {
                    static_cast<double>(e.id), static_cast<double>(orbit.ParentEntity.id),
                    orbit.BodyMass, orbit.AttractorMass, orbit.GravConst,
                    r.x, r.y, r.z, v.x, v.y, v.z,
                    static_cast<double>(orbit.isFrozen), static_cast<double>(orbit.attractorPolicy)
                });
            });
            input.push_back(static_cast<double>(world.celestialBodies.getRawEntities().size()));
            for (Entity e : world.celestialBodies.getRawEntities()) {
                const auto& body = world.celestialBodies.get(e);
                input.insert(input.end(), {static_cast<double>(e.id), body.mass,
                    static_cast<double>(body.providesGravity), static_cast<double>(body.systemRoot)});
            }
            for (Entity e : world.transforms.getRawEntities()) {
                if (world.orbitSystem.hasOrbit(e)) continue;
                const auto& p = world.transforms.getWorld(e).position;
                input.insert(input.end(), {static_cast<double>(e.id), p.x, p.y, p.z});
            }
        }
    }

    ManeuverEditor::ManeuverEditor(RuntimeWorld& world, Camera& camera, GraphicsEngine& graphics,
        Simulator::TimeController& time, Simulator::ManeuverPlan& plan, Simulator::ManeuverExecution& execution)
        : m_world(world), m_camera(camera), m_time(time), m_plan(plan), m_execution(execution),
          m_viewport(world, camera, graphics) {}

    bool ManeuverEditor::locked() const {
        return m_plan.armed || m_execution.status == Simulator::ManeuverExecution::Status::Armed;
    }

    bool ManeuverEditor::capturesMouse() const {
        return m_time.IsPaused() && m_session.baseline() && m_viewport.capturesMouse();
    }

    void ManeuverEditor::drawViewport(Entity selected, DeviceContext& ctx,
        const DirectX::XMFLOAT4X4& view, const DirectX::XMFLOAT4X4& projection) {
        if (!m_session.baseline() || selected != m_session.entity() || !m_time.IsPaused()
            || !m_world.orbitSystem.hasOrbit(selected)) return;
        m_viewport.draw(ctx, view, projection, m_session, m_plan, m_draft, locked());
    }

    void ManeuverEditor::resetScene() {
        clearPrediction();
        m_draft = {};
        m_viewport.editEnabled = false;
    }

    void ManeuverEditor::onPlanPruned() {
        // Removing a target can shift any stored node index.
        m_draft.planIndex = -1;
        clearPrediction();
        m_viewport.editEnabled = false;
    }

    void ManeuverEditor::clearPrediction() {
        m_session = {};
        m_draft.refreshPending = false;
        m_viewport.cancelInteraction();
        m_viewport.invalidate(true);
    }

    void ManeuverEditor::invalidateIfChanged(Entity selected) {
        if (!m_session.baseline()) return;
        m_world.transforms.updateWorldTransforms();
        captureInputs(m_world, m_inputScratch);
        if (!m_time.IsPaused() || selected != m_session.entity()
            || m_time.Epoch != m_session.epoch() || m_inputs != m_inputScratch) {
            clearPrediction();
            m_viewport.editEnabled = false;
        }
    }

    Simulator::PredictionRequest ManeuverEditor::makeRequest(const Simulator::PatchedConicsSimulation& snapshot) const {
        Simulator::PredictionRequest request;
        request.entity = m_draft.node.entity;
        if (m_autoHorizon) {
            request.maxAdvanceCalls = Simulator::automaticCallLimit;
            request.maxSamples = Simulator::automaticSampleLimit;
        } else {
            request.duration = m_horizon;
            request.sampleInterval = m_horizon / 200.0;
            request.maxAdvanceCalls = 1024;
        }

        request.curveTolerance = m_tolerance;
        if (!m_zoomAware || !std::isfinite(m_tolerance) || m_tolerance <= 0) return request;

        // Avoid refining below roughly half a pixel at the selected body's distance.
        Simulator::PhysicsBodyState state;
        if (snapshot.bodyState(request.entity, state)) {
            const double pixel = m_camera.worldPerPixel(state.position, ImGui::GetIO().DisplaySize.y);
            request.curveTolerance = std::max(m_tolerance, 0.5 * pixel);
        }
        return request;
    }

    void ManeuverEditor::startPrediction(bool force) {
        m_world.transforms.updateWorldTransforms();
        Simulator::PatchedConicsSimulation snapshot(m_world.orbitSystem, m_world.transforms,
            m_world.celestialBodies, m_time.Epoch, 1);
        const auto mode = m_autoHorizon ? Simulator::HorizonMode::Automatic : Simulator::HorizonMode::Manual;
        const bool newBaseline = m_session.start(snapshot, makeRequest(snapshot), mode, force);
        if (m_draft.previewEnabled)
            m_session.previewDraft(snapshot, m_draft.node, m_plan.nodes, m_draft.planIndex);

        captureInputs(m_world, m_inputs);
        m_viewport.invalidate(newBaseline);
        m_draft.markRefreshed(ImGui::GetTime());
    }

    bool ManeuverEditor::zoomRefreshDue() {
        if (!m_camera.isMap() || !m_zoomAware || !(m_tolerance > 0) || !m_session.baseline()
            || m_viewport.dragging() || locked() || !m_world.transforms.hasTransform(m_session.entity())) return false;
        const auto& center = m_world.transforms.getWorld(m_session.entity()).position;
        const double pixel = m_camera.worldPerPixel(center, ImGui::GetIO().DisplaySize.y);
        if (!(pixel > 0)) return false;
        const double now = ImGui::GetTime();
        if (std::abs(pixel - m_lastPixelSize) > pixel * 0.01) {
            m_lastPixelSize = pixel;
            m_zoomChangedAt = now;
        }
        // Let wheel input settle. Don't churn the isolated simulation on every tick.
        const double desired = std::max(m_tolerance, pixel * 0.5);
        const double current = m_session.request().curveTolerance;
        return now - m_zoomChangedAt >= 0.15 && (desired < current / 2 || desired > current * 2);
    }

    void ManeuverEditor::updatePrediction(bool force) {
        if (force || m_draft.refreshDue(ImGui::GetTime()) || zoomRefreshDue()) startPrediction(force);
        if (!m_session.baseline() || m_draft.refreshPending) return;
        m_session.tick(m_workBudgetMs);
        m_viewport.publish(m_session);
    }

    void ManeuverEditor::onGUI(Entity selected, Simulator::PatchedConicsPhysicsModel& physics,
        const Simulator::PhysicsStepResult& step) {
        // Invalidate even when the SOI panel is collapsed.
        invalidateIfChanged(selected);
        m_draft.setTarget(selected, m_time.Epoch);

        ImGui::SetNextWindowSize(ImVec2(430, 240), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("SOI Debug")) {
            drawSettings();
            drawStoredPlan();
            drawDraftControls();

            const bool canPredict = m_time.IsPaused() && m_world.orbitSystem.hasOrbit(selected);
            ImGui::BeginDisabled(!canPredict);
            const bool force = ImGui::Button("Predict selected trajectory");
            ImGui::EndDisabled();
            if (canPredict) updatePrediction(force);
            if (m_session.baseline()) drawForecast();

            ImGui::TextWrapped("Pause and select a traveller to predict. Resuming, selection changes, or physics edits clear the preview.");
            drawExecution();
            drawTransitionHistory(physics, step);
        } else if (m_session.baseline()) {
            // Collapsing the controls shouldn't freeze a visible map forecast.
            updatePrediction(false);
        }
        ImGui::End();
    }

    void ManeuverEditor::drawSettings() {
        ImGui::Checkbox("Show SOI spheres", &m_showSoi);
        if (m_world.orbitSystem.units() == Simulator::UnitSystem::SI)
            ImGui::TextDisabled("SI: time in s, distance in m, delta-v in m/s");
        ImGui::Separator();
        ImGui::TextWrapped("Body-relative orbit patches: cyan -> orange -> violet. Each patch is anchored at its attracting body NOW. Paired frame markers need not connect; colors indicate segments, not bodies.");
        bool settingsEdited = ImGui::Checkbox("Automatic prediction horizon", &m_autoHorizon);
        if (m_autoHorizon) {
            ImGui::TextWrapped("Checks two returns around the same body. Burns and SOI changes restart the check. Open paths use a limited preview.");
        } else {
            settingsEdited |= ImGui::InputDouble("Prediction horizon", &m_horizon, 1.0, 10.0, "%.3f");
            const auto selected = m_draft.node.entity;
            if (m_world.orbitSystem.hasOrbit(selected)) {
                const double period = m_world.orbitSystem.getOrbit(selected).Period;
                if (std::isfinite(period) && period > 0 && ImGui::Button("Horizon: one current orbit")) {
                    m_horizon = period;
                    settingsEdited = true;
                }
            }
        }
        settingsEdited |= ImGui::InputDouble("Curve tolerance (world units)", &m_tolerance, 0.001, 0.01, "%.6f");
        settingsEdited |= ImGui::Checkbox("Zoom-aware drawing tolerance", &m_zoomAware);
        ImGui::SliderFloat("Prediction work budget (ms/frame)", &m_workBudgetMs, 0.1f, 4.0f, "%.2f");
        ImGui::TextWrapped("Lower budget favors frame rate; the forecast takes more frames to finish. Individual solver calls can exceed this soft limit.");
        if (settingsEdited && m_session.baseline()) m_draft.requestRefresh();
        ImGui::SliderFloat("Encounter marker size", &m_viewport.markerScale, 1.0f, 5.0f, "%.1fx");
        ImGui::Checkbox("Encounter labels", &m_viewport.showLabels);
        ImGui::TextWrapped("Smaller tolerance adds detail; 0 uses fixed-time sampling. Settings refresh an active prediction automatically.");
    }

    void ManeuverEditor::drawStoredPlan() {
        ImGui::Separator();
        ImGui::Text("Saved maneuver plan: %zu nodes", m_plan.nodes.size());
        ImGui::TextWrapped("%s", m_plan.message.c_str());
        if (m_plan.armed && ImGui::Button("Disarm plan")) m_plan.cancel();

        ImGui::BeginDisabled(locked() || !m_time.IsPaused());
        for (size_t i = 0; i < m_plan.nodes.size(); ++i) {
            const auto& stored = m_plan.nodes[i];
            if (stored.entity != m_draft.node.entity) continue;
            const int index = static_cast<int>(i);
            const double speed = std::hypot(stored.prograde, stored.normal, stored.radialOut);
            ImGui::PushID(index);
            char label[128];
            snprintf(label, sizeof(label), "Node %zu | epoch %.6f | dV %.3f", i + 1, stored.epoch, speed);
            if (ImGui::Selectable(label, m_draft.planIndex == index)) m_draft.selectStored(index, stored);
            ImGui::PopID();
        }

        if (ImGui::Button("New draft")) m_draft.newDraft(m_time.Epoch, m_plan);
        ImGui::SameLine();
        if (ImGui::Button("Store / update draft in plan"))
            m_draft.store(m_plan, m_time.Epoch, m_world.orbitSystem.hasOrbit(m_draft.node.entity));
        if (m_draft.planIndex >= 0 && ImGui::Button("Delete selected plan node"))
            m_draft.eraseSelected(m_plan);
        if (ImGui::Button("Arm stored plan (all bodies)") && m_plan.arm(m_time.Epoch)) {
            m_draft.planIndex = -1;
            m_viewport.cancelInteraction();
        }
        ImGui::TextWrapped("Store edits before saving or arming. Loaded plans are disarmed. Preview includes earlier and later stored burns for this body; colored baseline remains no-burn.");
        ImGui::EndDisabled();
    }

    void ManeuverEditor::drawDraftControls() {
        ImGui::BeginDisabled(locked() || !m_time.IsPaused());
        bool edited = ImGui::Checkbox("Preview maneuver draft", &m_draft.previewEnabled);
        if (ImGui::Checkbox("Edit node in viewport", &m_viewport.editEnabled))
            m_viewport.cancelInteraction();
        if (m_viewport.editEnabled) {
            ImGui::TextWrapped("While paused: click an arc to move the draft, or an M-numbered ring to select a stored node (replaces unstored edits). Rings appear only for reached burns. Drag P/N/R handles for live preview (up to 60 requests/sec). Armed nodes remain locked. Click away from editing controls to select another body, or use the hierarchy.");
            ImGui::InputDouble("Handle delta-v per pixel", &m_viewport.handleSensitivity, 0.01, 0.1, "%.4f");
        }
        if (m_draft.previewEnabled) {
            auto& node = m_draft.node;
            ImGui::TextWrapped("Preview is isolated. Magenta = after draft impulse (including later stored burns); yellow cross = draft node. No fuel model yet.");
            edited |= ImGui::InputDouble("Node epoch", &node.epoch, 0.1, 1.0, "%.6f");
            ImGui::Text("In %.6f simulation units", node.epoch - m_time.Epoch);
            edited |= ImGui::InputDouble("Prograde delta-v", &node.prograde, 0.1, 1.0, "%.4f");
            edited |= ImGui::InputDouble("Normal delta-v", &node.normal, 0.1, 1.0, "%.4f");
            edited |= ImGui::InputDouble("Radial-out delta-v", &node.radialOut, 0.1, 1.0, "%.4f");
            ImGui::TextWrapped("Directions use the attractor at node time: prograde follows velocity; normal is r cross v; radial-out is perpendicular to velocity in that plane. Negative values reverse direction. Units are scene velocity units.");
        }
        ImGui::EndDisabled();

        if (!edited) return;
        if (m_draft.previewEnabled) {
            m_draft.requestRefresh();
        } else {
            m_draft.refreshPending = false;
            m_session.clearDraft();
            m_viewport.cancelInteraction();
        }
    }

    const char* ManeuverEditor::nameOf(Entity entity, const char* fallback) const {
        return m_world.names.has(entity) ? m_world.names.get(entity).name.c_str() : fallback;
    }

    void ManeuverEditor::drawForecast() {
        const auto target = m_session.entity();
        const auto& baseline = m_session.baseline()->result();
        ImGui::Text("Prediction target: %s [%u]", nameOf(target, "Unnamed"), target.id);
        if (m_draft.refreshPending) ImGui::TextUnformatted("Updating maneuver preview...");
        ImGui::Text("Prediction solver slice: %.3f ms (soft target %.2f ms)", m_session.solverMilliseconds(), m_workBudgetMs);
        ImGui::Text("Effective drawing tolerance: %.6f world units", m_session.request().curveTolerance);
        if (m_session.preparing())
            ImGui::Text("Arming blocked: validating node state (%zu coast steps)...", m_session.coastCalls());
        if (budgetExhausted(m_session.baseline()) || budgetExhausted(m_session.postBurn()))
            ImGui::TextWrapped("Forecast is partial. Try a larger drawing tolerance or a shorter manual horizon.");

        ImGui::TextWrapped("Baseline: %s", forecastStatus(*m_session.baseline()));
        ImGui::Text("Solver calls: %zu / %zu | Samples: %zu", baseline.advanceCalls,
            m_session.request().maxAdvanceCalls, baseline.samples.size());
        if (!baseline.samples.empty())
            ImGui::Text("Covered: %.6f simulation units", baseline.samples.back().epoch - m_session.epoch());
        if (!baseline.error.empty()) ImGui::TextWrapped("%s", baseline.error.c_str());
        if (m_draft.previewEnabled) drawPostBurn();

        size_t number = 0;
        for (const auto& event : baseline.events) {
            if (event.entity != target || event.kind != Simulator::PhysicsEvent::Kind::AttractorChanged) continue;
            ImGui::TextWrapped("#%zu in %.6f: %s -> %s", ++number, event.epoch - m_session.epoch(),
                nameOf(event.from), nameOf(event.to));
        }
        if (ImGui::Button("Clear prediction")) clearPrediction();
    }

    const char* ManeuverEditor::armBlockReason() const {
        if (!m_time.IsPaused()) return "Pause before arming.";
        if (m_plan.armed || !m_plan.nodes.empty())
            return "Store this draft and use Arm stored plan; disarm before editing.";
        if (m_execution.status == Simulator::ManeuverExecution::Status::Armed)
            return "Cancel the existing armed maneuver first.";
        if (m_viewport.dragging() || m_draft.refreshPending || m_session.preparing())
            return "Wait for the latest maneuver edits to validate.";
        if (!m_session.postBurn() || !m_session.postBurn()->result().error.empty())
            return "Forecast encountered a physics/settings error; inspect the message below.";
        return nullptr;
    }

    void ManeuverEditor::drawPostBurn() {
        const auto& preview = m_session.preview();
        if (!preview.error.empty()) ImGui::TextWrapped("Maneuver: %s", preview.error.c_str());
        if (!preview.applied || !m_session.postBurn()) return;

        const auto& forecast = m_session.postBurn()->result();
        ImGui::TextWrapped("Post-burn: %s", forecastStatus(*m_session.postBurn()));
        ImGui::Text("Delta-v %.6f | Solver calls: %zu / %zu", preview.deltaVelocity.magnitude(),
            forecast.advanceCalls, m_session.request().maxAdvanceCalls);
        const auto& orbit = preview.postOrbit;
        const char* shape = orbit.Eccentricity < 1 ? "bound two-body orbit" : "open flyby / escape trajectory";
        ImGui::TextWrapped("Post-burn relative to %s: %s", nameOf(orbit.ParentEntity),
            orbit.radialTrajectory ? "radial trajectory" : shape);
        ImGui::TextWrapped("Dashed outline = full osculating ellipse, not a guarantee of remaining inside this SOI. Solid magenta = predicted travel within the horizon.");

        const char* block = armBlockReason();
        if (block) ImGui::TextWrapped("Arming blocked: %s", block);
        else if (!forecast.complete)
            ImGui::TextWrapped("Node validated. Forecast is partial; later encounters/impacts may not yet be known.");
        ImGui::BeginDisabled(block != nullptr);
        if (ImGui::Button("Arm maneuver (executes on resume)")) m_execution.arm(m_draft.node, m_time.Epoch);
        ImGui::EndDisabled();

        if (!forecast.error.empty()) ImGui::TextWrapped("%s", forecast.error.c_str());
        for (const auto& event : forecast.events) {
            if (event.entity != m_session.entity() || event.kind != Simulator::PhysicsEvent::Kind::AttractorChanged) continue;
            ImGui::TextWrapped("After burn: T+%.6f -> %s", event.epoch - m_session.epoch(), nameOf(event.to));
        }
    }

    void ManeuverEditor::drawExecution() {
        using Status = Simulator::ManeuverExecution::Status;
        if (m_execution.status == Status::Empty) return;
        const auto& armed = m_execution.node;
        ImGui::TextWrapped("Maneuver [%u] at epoch %.6f: %s", armed.entity.id, armed.epoch, m_execution.message.c_str());
        if (m_execution.status != Status::Armed) return;
        ImGui::Text("In %.6f; P %.4f N %.4f R %.4f", armed.epoch - m_time.Epoch,
            armed.prograde, armed.normal, armed.radialOut);
        ImGui::TextWrapped("Armed values are locked copies. Editing the draft or selecting another object does not change the scheduled burn. Cancel before re-arming.");
        if (ImGui::Button("Cancel armed maneuver")) m_execution.cancel();
    }

    void ManeuverEditor::drawTransitionHistory(Simulator::PatchedConicsPhysicsModel& physics,
        const Simulator::PhysicsStepResult& step) {
        ImGui::Separator();
        ImGui::TextWrapped("F8 loads the paused encounter demo (save current work first). F7 restores default_scene.");
        ImGui::TextWrapped("The default Sun is the fallback outside local SOIs. For a traveller, disable Eligible gravity source and choose Automatic.");
        if (step.limited) ImGui::TextWrapped("Warp limited by encounter work budget; epoch tracks completed time only.");
        if (!step.error.empty()) ImGui::TextWrapped("%s", step.error.c_str());
        auto& history = physics.recentTransitions;
        if (ImGui::Button("Clear transition history")) history.clear();
        for (auto it = history.rbegin(); it != history.rend(); ++it) {
            ImGui::TextWrapped("%.6f: %s [%u]: %s -> %s", it->epoch, nameOf(it->entity, "None/deleted"),
                it->entity.id, nameOf(it->from, "None/deleted"), nameOf(it->to, "None/deleted"));
        }
    }
}
