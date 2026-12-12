#pragma once
#include <algorithm>
#include <array>
#include <functional>
#include <numeric>
#include <vector>

namespace dx3d
{
    struct FramePacing
    {
        bool vsync = false;
        bool directVBlank = true;
        bool allowTearing = true;
        int fpsLimit = 0; // Zero disables the software limiter.
        bool syncedToOutput = false;

        bool useDirectVBlank() const { return vsync && directVBlank && fpsLimit == 0; }
    };

    // Unscaled time between frame starts, including waiting and presentation.
    class FrameHistory
    {
    public:
        static constexpr int PlotSize = 180;
        static constexpr float WindowMs = 3000.0f;

        void reset()
        {
            m_count = m_next = 0;
            m_elapsed = 0;
            m_plot.fill(0);
            m_average = m_low = m_peak = m_syncAverage = 0;
            m_syncTotal = 0;
            m_syncCount = 0;
        }

        void record(double seconds, double syncMs = 0)
        {
            if (seconds <= 0) return;
            const float ms = static_cast<float>(seconds * 1000.0);
            m_samples[m_next] = ms;
            m_next = (m_next + 1) % m_samples.size();
            if (m_count < m_samples.size()) ++m_count;

            m_elapsed += ms;
            m_syncTotal += syncMs;
            ++m_syncCount;
            if (m_elapsed < 200.0f) return;
            m_syncAverage = static_cast<float>(m_syncTotal / m_syncCount);
            m_syncCount = 0;
            m_syncTotal = 0;
            m_elapsed = 0;
            summarize();
        }

        const auto& plot() const { return m_plot; }
        float averageMs() const { return m_average; }
        float lowFps() const { return m_low; }
        float peakMs() const { return m_peak; }
        float syncMs() const { return m_syncAverage; }

    private:
        void summarize()
        {
            m_plot.fill(0);
            m_recent.clear();
            float age = 0;
            for (size_t i = 0; i < m_count && age < WindowMs; ++i)
            {
                const auto index = (m_next + m_samples.size() - 1 - i) % m_samples.size();
                const float ms = m_samples[index];
                // Keep the longest frame per time bucket so narrow spikes remain visible.
                const int bucket = std::min(PlotSize - 1, static_cast<int>(age * PlotSize / WindowMs));
                auto& peak = m_plot[PlotSize - 1 - bucket];
                peak = std::max(peak, ms);
                m_recent.push_back(ms);
                age += ms;
            }

            m_average = age / static_cast<float>(m_recent.size());
            m_peak = *std::max_element(m_recent.begin(), m_recent.end());
            // 1% low = reciprocal of the mean duration of the slowest 1% of frames.
            const auto slowCount = (m_recent.size() + 99) / 100;
            auto end = m_recent.begin() + slowCount;
            std::nth_element(m_recent.begin(), end - 1, m_recent.end(), std::greater<float>{});
            m_low = 1000.0f * static_cast<float>(slowCount) / std::accumulate(m_recent.begin(), end, 0.0f);
        }

        std::vector<float> m_samples = std::vector<float>(16384);
        std::vector<float> m_recent;
        std::array<float, PlotSize> m_plot{};
        size_t m_next = 0, m_count = 0;
        float m_elapsed = 0;
        float m_average = 0, m_low = 0, m_peak = 0;
        double m_syncTotal = 0;
        int m_syncCount = 0;
        float m_syncAverage = 0;
    };
}
