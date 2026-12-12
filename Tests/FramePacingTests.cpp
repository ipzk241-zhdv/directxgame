// Standalone console test. Link with InputSystem.cpp.
#include <DX3D/Core/FramePacing.h>
#include <DX3D/InputSystem/InputSystem.h>
#include <cassert>
#include <cmath>
#include <iostream>

namespace
{
    struct MouseProbe final : dx3d::InputListener
    {
        int moves = 0;
        Point last;
        void onMouseMove(Point delta) override { ++moves; last = delta; }
        void onKeyDown(int) override {}
        void onKeyUp(int) override {}
        void onKeyPress(int) override {}
        void onMouseDown(int) override {}
        void onMouseUp(int) override {}
        void onMouseWheel(int) override {}
    };

    void testFrameHistory()
    {
        dx3d::FramePacing settings;
        assert(!settings.vsync && settings.fpsLimit == 0 && !settings.useDirectVBlank());
        settings.vsync = true;
        assert(settings.useDirectVBlank());
        settings.fpsLimit = 180;
        assert(!settings.useDirectVBlank());
        settings.fpsLimit = 0;
        settings.vsync = false;
        assert(!settings.useDirectVBlank());
        settings.vsync = true;
        settings.directVBlank = false;
        assert(!settings.useDirectVBlank());

        dx3d::FrameHistory history;
        for (int i = 0; i < 199; ++i) history.record(0.001, 0.5);
        history.record(0.011, 10.5);
        assert(std::abs(history.syncMs() - 0.55f) < 0.001f);
        assert(std::abs(history.averageMs() - 1.05f) < 0.001f);
        assert(history.peakMs() == 11);
        assert(history.plot().back() == 11);
        assert(std::abs(history.lowFps() - 1000.0f / 6) < 0.001f);

        for (int i = 0; i < 20000; ++i) history.record(0.0005);
        assert(history.peakMs() == 0.5f && history.lowFps() == 2000);
        history.reset();
        assert(history.syncMs() == 0);
        assert(history.lowFps() == 0 && history.plot().back() == 0);
    }

    void testMouseInput()
    {
        dx3d::InputSystem input;
        MouseProbe probe;
        input.addListener(&probe);
        input.setRawMouseAvailable(true);
        assert(!input.rawMouseEnabled());
        input.enableRawMouse(true);
        assert(input.rawMouseEnabled());
        input.setMouseDown(1);
        input.setMousePosition(100, 50);
        input.addRawMouseDelta(4, 3);
        input.addRawMouseDelta(1, -5);
        input.update();
        assert(probe.moves == 1 && probe.last.x == 5 && probe.last.y == -2);
        assert(input.getMouseState().coords.x == 100);
        input.update();
        assert(probe.moves == 1);

        input.enableRawMouse(false);
        input.setMousePosition(103, 51);
        input.addRawMouseDelta(90, 90);
        input.update();
        assert(probe.moves == 2 && probe.last.x == 3 && probe.last.y == 1);

        input.enableRawMouse(true);
        input.addRawMouseDelta(50, 50);
        input.setFocus(false);
        input.setFocus(true);
        input.update();
        assert(probe.moves == 2 && !input.isMouseKeyDown(1));
        input.removeListener(&probe);
    }
}

int main()
{
    testFrameHistory();
    testMouseInput();
    std::cout << "Frame history and mouse input tests passed.\n";
}
