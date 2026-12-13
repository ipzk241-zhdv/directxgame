#include <DX3D/Core/JobSystem.h>
#include <DX3D/Core/Logger.h>
#include <condition_variable>
#include <deque>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace dx3d::JobSystem
{
    namespace
    {
        using Job = std::function<void()>;
        std::vector<std::thread> workers;
        std::deque<Job> queue;
        std::mutex mutex;
        std::condition_variable ready;
        std::condition_variable completed;
        bool stopping = true;
        size_t pending = 0;
        std::exception_ptr failure;

        // Both the main thread and workers use the same completion path.
        void runNext(std::unique_lock<std::mutex>& lock)
        {
            auto job = std::move(queue.front());
            queue.pop_front();
            lock.unlock();

            std::exception_ptr error;
            try { job(); }
            catch (...) { error = std::current_exception(); }
            job = nullptr; // Release captures outside the queue lock.

            lock.lock();
            if (error && !failure) failure = error;
            if (--pending == 0) completed.notify_all();
        }

        void workerLoop()
        {
            std::unique_lock lock(mutex);
            for (;;)
            {
                ready.wait(lock, [] { return stopping || !queue.empty(); });
                if (queue.empty()) return;
                runNext(lock);
            }
        }
    }

    void Initialize()
    {
        {
            std::lock_guard lock(mutex);
            if (!stopping) throw std::logic_error("JobSystem already running");
            stopping = false;
            failure = nullptr;
        }

        const auto cores = std::thread::hardware_concurrency();
        const auto count = cores > 1 ? cores - 1 : 1;
        try
        {
            workers.reserve(count);
            for (unsigned i = 0; i < count; ++i)
                workers.emplace_back(workerLoop);
            DX3D_LOG_INFO("JobSystem: started {} workers", count);
        }
        catch (...)
        {
            Shutdown();
            throw;
        }
    }

    void Execute(const std::function<void()>& job)
    {
        {
            std::lock_guard lock(mutex);
            if (stopping) throw std::logic_error("JobSystem is not running");
            queue.push_back(job);
            ++pending;
        }
        ready.notify_one();
    }

    void Dispatch(uint32_t itemCount, uint32_t groupSize, const std::function<void(JobDispatchArgs)>& task)
    {
        if (!itemCount || !groupSize) return;
        const uint32_t groups = 1 + (itemCount - 1) / groupSize;
        {
            std::lock_guard lock(mutex);
            if (stopping) throw std::logic_error("JobSystem is not running");
            // Publish the whole batch at once. If copying a task fails, no
            // worker can outlive the caller's captured references.
            const auto originalSize = queue.size();
            try
            {
                for (uint32_t i = 0; i < groups; ++i)
                    queue.emplace_back([task, args = JobDispatchArgs{ i * groupSize, i }] { task(args); });
            }
            catch (...)
            {
                queue.resize(originalSize);
                throw;
            }
            pending += groups;
        }
        ready.notify_all();
    }

    bool IsBusy()
    {
        std::lock_guard lock(mutex);
        return pending != 0;
    }

    // Main-thread barrier. Finish all work before propagating a worker exception
    // so the caller's captured data stays valid until the last job returns.
    void Wait()
    {
        std::unique_lock lock(mutex);
        while (!queue.empty()) runNext(lock);
        completed.wait(lock, [] { return pending == 0; });
        if (failure) std::rethrow_exception(std::exchange(failure, nullptr));
    }

    void Shutdown()
    {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        ready.notify_all();
        for (auto& worker : workers) worker.join();
        workers.clear();
    }
}
