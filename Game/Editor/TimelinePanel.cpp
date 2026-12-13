#include <Game/Editor/TimelinePanel.h>
#include <Game/Kepler/TimeController.h>
#include <Game/Kepler/OrbitSystem.h>
#include <imgui.h>
#include <string>

namespace dx3d
{
    TimelinePanel::TimelinePanel(Simulator::TimeController& timeController, Camera& camera, const OrbitSystem& orbits)
        : UIPanel("Timeline Controls"), m_timeController(timeController), m_camera(camera), m_orbits(orbits)
    {
        this->alignment = PanelAlignment::Top;
        this->height = 100.0f;
        this->marginLeft = 250.0f;
        this->marginRight = 300.0f;
    }

    void TimelinePanel::init() {}

    void TimelinePanel::updateContent()
    {
        if (m_camera.isFlight())
            ImGui::TextDisabled("Flight  [M] Map");
        else if (m_camera.isMap())
            ImGui::TextDisabled("Map  [M] Flight");
        else
            ImGui::TextDisabled("Simulation Epoch:");

        ImGui::SameLine(200.0f);
        if (m_camera.isFlight()) {
            ImGui::Text("Range: %.2f m   RMB: orbit   Wheel: zoom   Home: reset", m_camera.orbitDistance());
        } else {
            ImGui::SetNextItemWidth(ImGui::GetWindowWidth() - 350.0f);
            ImGui::SliderFloat("Cam Speed", &m_camera.m_speed, 2.0f, 500.0f);
        }

        const ImVec4 tint(0.4f, 0.8f, 1.0f, 1.0f);
        if (m_orbits.units() == Simulator::UnitSystem::SI) {
            ImGui::TextColored(tint, "SI: %.2f s (%.4f days)", m_timeController.Epoch, Simulator::SI::days(m_timeController.Epoch));
            if (m_camera.isMap() && ImGui::GetContentRegionAvail().x > 750) {
                ImGui::SameLine();
                ImGui::TextDisabled(" | Home: focus   End: system   Backspace: parent");
            }
        }
        else
            ImGui::TextColored(tint, "%.2f scene units", m_timeController.Epoch);

        ImGui::Separator();

        bool isPaused = m_timeController.IsPaused();

        if (ImGui::Button(isPaused ? " > Resume " : " || Pause ")) {
            m_timeController.SetPaused(!isPaused);
        }

        ImGui::SameLine();
        ImGui::TextDisabled(" | ");
        ImGui::SameLine();

        for (size_t i = 0; i < m_timeController.WarpLevels.size(); ++i) {
            std::string btnText = std::format("{:.2f}x", (m_timeController.WarpLevels[i]));

            bool isActive = (static_cast<int>(i) == m_timeController.GetTimeWarpIndex() && !isPaused);

            if (isActive) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.6f, 0.2f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.3f, 0.7f, 0.3f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.1f, 0.5f, 0.1f, 1.0f));
            }

            if (ImGui::Button(btnText.c_str())) {
                m_timeController.SetTimeWarpByIndex(static_cast<int>(i));
                m_timeController.SetPaused(false);
            }

            if (isActive) {
                ImGui::PopStyleColor(3);
            }

            ImGui::SameLine();
        }

        ImGui::TextDisabled(" | ");
        ImGui::SameLine();

        if (ImGui::Button(" << Slower ")) {
            m_timeController.DecreaseWarp();
        }
        ImGui::SameLine();

        if (ImGui::Button(" Faster >> ")) {
            m_timeController.IncreaseWarp();
            m_timeController.SetPaused(false);
        }
        ImGui::SameLine();

        if (ImGui::Button(" Reset 1x ")) {
            m_timeController.StopTimeWarp();
            m_timeController.SetPaused(false);
        }

        ImGui::SameLine();
        ImGui::TextDisabled(" | ");
        ImGui::SameLine();

        if (isPaused) {
            ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.2f, 1.0f), "Status: PAUSED");
        }
        else {
            ImGui::TextDisabled("Warp Level %d:", m_timeController.GetTimeWarpIndex());
            ImGui::SameLine();
            ImGui::Text("%.1fx Realtime", std::abs(m_timeController.TimeScale));
        }
    }
}
