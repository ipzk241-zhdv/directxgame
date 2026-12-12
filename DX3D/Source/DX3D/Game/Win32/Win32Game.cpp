#include <DX3D/Game/Game.h>
#include <DX3D/Game/Display.h>
#include <DX3D/Core/Time.h>
#include <DX3D/InputSystem/InputSystem.h>
#include <DX3D/Core/Logger.h>
#include <DX3D/Graphics/GraphicsLogUtils.h>
#include <DX3D/Graphics/Rendering/GraphicsEngine.h>

#include <imgui.h>
#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <thread>

namespace dx3d
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		class FrameLimiter
		{
		public:
			FrameLimiter() = default;
			FrameLimiter(const FrameLimiter&) = delete;
			FrameLimiter& operator=(const FrameLimiter&) = delete;
			~FrameLimiter() { if (m_timer) CloseHandle(m_timer); }

			void wait(Clock::time_point previousStart, int fps)
			{
				using namespace std::chrono;
				if (fps <= 0) return;
				const auto deadline = previousStart + nanoseconds(1'000'000'000 / fps);
				const auto remaining = deadline - Clock::now();
				if (remaining <= 0ns) return;

				// Sleep most of the interval. Only spin for the final fraction of a millisecond.
				if (remaining > m_wakeMargin + 100us)
				{
					const auto wake = deadline - m_wakeMargin;
					LARGE_INTEGER due{};
					due.QuadPart = -duration_cast<nanoseconds>(remaining - m_wakeMargin).count() / 100;
					if (m_timer && SetWaitableTimer(m_timer, &due, 0, nullptr, nullptr, FALSE))
						WaitForSingleObject(m_timer, INFINITE);
					else
						std::this_thread::sleep_until(wake);

					// Learn the scheduler's wake-up delay without letting a single stall
					// turn the limiter into a full-frame busy loop.
					const auto delay = duration_cast<microseconds>(Clock::now() - wake);
					m_wakeMargin = std::clamp(std::max(delay + 50us, m_wakeMargin - 5us), 100us, 1000us);
				}
				while (Clock::now() < deadline) YieldProcessor();
			}

		private:
			std::chrono::microseconds m_wakeMargin{ 500 };
			HANDLE m_timer = CreateWaitableTimerExW(nullptr, nullptr,
				CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_MODIFY_STATE | SYNCHRONIZE);
		};
	}

	void Game::run()
	{
		MSG msg{};
		FrameLimiter limiter;
		auto previousStart = Clock::now();
		bool firstFrame = true;

		while (m_isRunning)
		{
			// Wait before polling so camera input is as fresh as possible.
			if (!firstFrame) limiter.wait(previousStart, m_framePacing.fpsLimit);
			auto& swapChain = m_display->getSwapChain();
			const auto waitStart = Clock::now();
			swapChain.waitForFrame(m_framePacing.useDirectVBlank(), m_framePacing.allowTearing);
			m_framePacing.syncedToOutput = swapChain.syncedToOutput();
			const auto start = Clock::now();
			const double delta = std::chrono::duration<double>(start - previousStart).count();
			previousStart = start;
			const double waitMs = std::chrono::duration<double, std::milli>(start - waitStart).count();
			if (!firstFrame) m_frameHistory.record(delta, waitMs + swapChain.presentMs());
			firstFrame = false;

			while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
			{
				if (msg.message == WM_QUIT)
				{
					m_isRunning = false;
					break;
				}
				TranslateMessage(&msg);
				DispatchMessage(&msg);
			}

			// Do not dispatch input or render one last frame after WM_QUIT.
			if (!m_isRunning) break;
			Time::Instance()->Update(delta);
			InputSystem::get()->update();

			onInternalUpdate();
		}
	}
}
