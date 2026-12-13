#pragma once
#include <functional>
#include <cstdint>
#include <atomic>

namespace dx3d
{
    struct JobDispatchArgs
    {
        uint32_t jobIndex;
        uint32_t groupIndex;
    };

    namespace JobSystem
    {
        void Initialize();
        void Execute(const std::function<void()>& job);
        void Dispatch(uint32_t itemCount, uint32_t groupSize, const std::function<void(JobDispatchArgs)>& task);
        bool IsBusy();
        void Wait();

        void Shutdown();

        // One owner per game. Construct before any resources that dispatch jobs.
        struct Lifetime
        {
            Lifetime() { Initialize(); }
            ~Lifetime() { Shutdown(); }
            Lifetime(const Lifetime&) = delete;
            Lifetime& operator=(const Lifetime&) = delete;
        };
    }
}
