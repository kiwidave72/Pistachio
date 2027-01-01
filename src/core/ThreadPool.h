#pragma once

#include <vector>
#include <thread>
#include <queue>
#include <functional>
#include <mutex>
#include <condition_variable>

namespace core {

    // -----------------------------------------------------------------------
    // ThreadPool
    //
    // Persistent worker threads, created once and reused for the lifetime of
    // the process. Replaces the previous pattern of spawning + joining a
    // fresh std::thread per parallelFor() call, which paid real OS thread
    // creation/teardown cost on every call -- and in ToolpathEnginePlugin,
    // that meant once per model instance per phase (Wall Generation, Infill),
    // repeatedly, for the whole plate.
    //
    // Usage is via parallelFor(), which mirrors the old core::parallelFor
    // signature: splits [0, count) into chunks and blocks the calling thread
    // until all chunks complete. Safe to call from the UI/TaskRunner thread;
    // NOT safe to nest (calling parallelFor from inside a chunk running on a
    // pool worker will detect the nesting and run inline/sequentially on that
    // worker instead of touching the pool, to avoid deadlocking a
    // fixed-size pool on itself).
    // -----------------------------------------------------------------------
    class ThreadPool
    {
    public:
        explicit ThreadPool(size_t threadCount = 0);
        ~ThreadPool();

        ThreadPool(const ThreadPool&) = delete;
        ThreadPool& operator=(const ThreadPool&) = delete;

        // Process-lifetime shared pool. Sized to hardware_concurrency() once,
        // on first use. Defined in ThreadPool.cpp so that pistachio_core owns
        // the one pool: as an inline function, every plugin got its own, and
        // unloading the plugin would wait forever for its worker threads.
        static ThreadPool& shared();

        size_t threadCount() const { return m_workers.size(); }

        // Splits [0, count) into up to threadCount() chunks (each at least
        // minChunkSize elements, so tiny workloads don't pay dispatch
        // overhead for no benefit), submits them to the pool, and blocks
        // the calling thread until all chunks finish.
        void parallelFor(size_t count, const std::function<void(size_t start, size_t end)>& fn, size_t minChunkSize = 4);

    private:
        void workerLoop();

        std::vector<std::thread> m_workers;
        std::queue<std::function<void()>> m_tasks;
        std::mutex m_queueMutex;
        std::condition_variable m_cv;
        bool m_stop = false;
    };

} // namespace core