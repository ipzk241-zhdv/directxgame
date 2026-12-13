#include <DX3D/Core/JobSystem.h>
#include <array>
#include <cassert>
#include <chrono>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>

int main()
{
    using namespace dx3d;
    using namespace std::chrono_literals;
    std::atomic<int> completed = 0;
    {
        JobSystem::Lifetime pool;
        std::promise<std::thread::id> ran;
        auto worker = ran.get_future();
        JobSystem::Execute([&] { ran.set_value(std::this_thread::get_id()); });
        assert(worker.wait_for(3s) == std::future_status::ready);
        assert(worker.get() != std::this_thread::get_id());
        JobSystem::Wait();

        std::array<std::atomic<int>, 37> visits{};
        JobSystem::Dispatch(37, 5, [&](JobDispatchArgs args) {
            assert(args.jobIndex == 5 * args.groupIndex);
            for (auto i = args.jobIndex; i < args.jobIndex + 5 && i < visits.size(); ++i)
                ++visits[i];
        });
        JobSystem::Wait();
        for (auto& count : visits) assert(count == 1);

        JobSystem::Execute([] { throw std::runtime_error("expected"); });
        JobSystem::Execute([&] { ++completed; });
        try { JobSystem::Wait(); assert(false); }
        catch (const std::runtime_error&) {}
        assert(completed == 1 && !JobSystem::IsBusy());
        JobSystem::Dispatch(100, 1, [&](JobDispatchArgs) { ++completed; });
    }
    assert(completed == 101);
    {
        JobSystem::Lifetime restarted;
        JobSystem::Execute([&] { ++completed; });
        JobSystem::Wait();
    }
    assert(completed == 102);
    std::cout << "Worker execution, dispatch, error recovery, shutdown and restart passed.\n";
}
