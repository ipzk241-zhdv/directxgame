#pragma once
#include <DX3D/Core/FramePacing.h>
#include <DX3D/InputSystem/InputSystem.h>
#include <imgui.h>

namespace dx3d
{
    class FramePacingPanel
    {
    public:
        void draw(FramePacing& settings, FrameHistory& history)
        {
            bool changed = ImGui::Checkbox("VSync", &settings.vsync);
            ImGui::SameLine();
            auto& input = *InputSystem::get();
            bool raw = input.rawMouseEnabled();
            ImGui::BeginDisabled(!input.rawMouseAvailable());
            if (ImGui::Checkbox("Raw mouse (RMB)", &raw))
            {
                input.enableRawMouse(raw);
                changed = true;
            }
            ImGui::EndDisabled();
            if (!input.rawMouseAvailable())
            {
                ImGui::SameLine();
                ImGui::TextDisabled("Unavailable");
            }

            constexpr int limits[] = { 0, 60, 120, 144, 165, 180, 240, -1 };
            ImGui::SetNextItemWidth(140);
            changed |= ImGui::Combo("FPS cap", &m_preset,
                "Unlimited\0" "60\0" "120\0" "144\0" "165\0" "180\0" "240\0" "Custom\0");
            if (limits[m_preset] < 0)
            {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(140);
                changed |= ImGui::InputInt("##CustomFPS", &m_customLimit, 1, 10);
                m_customLimit = std::clamp(m_customLimit, 10, 5000);
            }
            settings.fpsLimit = limits[m_preset] < 0 ? m_customLimit : limits[m_preset];

            if (settings.vsync && settings.fpsLimit == 0)
            {
                changed |= ImGui::Checkbox("Direct VBlank", &settings.directVBlank);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Wait for the monitor before sampling input.\n"
                        "Uncheck for standard DXGI VSync. A software cap also uses standard VSync.");
                ImGui::SameLine();
            }
            if (!settings.vsync)
            {
                changed |= ImGui::Checkbox("Allow tearing", &settings.allowTearing);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Disable with an FPS cap to pace frames without requesting tearing.\n"
                        "This does not synchronize the cap to the monitor.");
                ImGui::SameLine();
            }
            if (changed) history.reset();
            const char* path = !settings.vsync ? "Off" : settings.syncedToOutput ? "Output" : "DXGI";
            ImGui::Text("%s | Wait + flip %.2f ms", path, history.syncMs());
            ImGui::Text("Avg %.2f ms   Peak %.2f ms   1%% low %.0f FPS",
                history.averageMs(), history.peakMs(), history.lowFps());
            const float scale = std::max(6.0f, history.peakMs() * 1.1f);
            ImGui::PlotHistogram("##FrameTime", history.plot().data(), FrameHistory::PlotSize,
                0, nullptr, 0, scale, ImVec2(-1, 64));
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Slowest frame per interval, last 3 s. Scale: 0 - %.2f ms.\n"
                    "180 Hz = 5.56 ms. 1%% low uses the slowest 1%% of frames.", scale);
        }

    private:
        int m_preset = 0;
        int m_customLimit = 180;
    };
}
