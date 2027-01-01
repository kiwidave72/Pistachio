#include "core/ThreadPool.h"

#include <algorithm>

namespace core {

    namespace {
        // True on the pool's own threads, see the reentrancy guard below.
        thread_local bool t_inWorker = false;
    }

    ThreadPool::ThreadPool(size_t threadCount)
    {
        size_t count = threadCount > 0
            ? threadCount
            : (std::max)(1u, std::thread::hardware_concurrency());

        m_workers.reserve(count);
        for (size_t i = 0; i < count; ++i)
            m_workers.emplace_back([this]() { workerLoop(); });
    }

    ThreadPool::~ThreadPool()
    {
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            m_stop = true;
        }
        m_cv.notify_all();
        for (auto& t : m_workers)
            if (t.joinable()) t.join();
    }

    ThreadPool& ThreadPool::shared()
    {
        // Never destroyed. Windows ends the worker threads when the process
        // exits, before static destructors run, so there is nothing to join.
        static ThreadPool& instance = *new ThreadPool();
        return instance;
    }

    void ThreadPool::parallelFor(size_t count, const std::function<void(size_t start, size_t end)>& fn, size_t minChunkSize)
    {
        if (count == 0) return;

        // Reentrancy guard: if we're already executing on a pool worker
        // (e.g. a chunk lambda itself called parallelFor), the fixed-size
        // pool can't service a nested wait without risking deadlock if
        // all workers are simultaneously blocked waiting on their own
        // nested calls. Fall back to running the whole range inline on
        // the calling thread in that case -- correct, just not parallel
        // for the nested portion.
        if (t_inWorker)
        {
            fn(0, count);
            return;
        }

        size_t poolSize = (std::max)((size_t)1, m_workers.size());
        size_t chunkCount = (std::min)(poolSize, (std::max)((size_t)1, count / minChunkSize));
        size_t chunkSize = (count + chunkCount - 1) / chunkCount;

        // Chunks handed to the pool that haven't finished, guarded by doneMutex.
        size_t remaining = 0;
        std::mutex doneMutex;
        std::condition_variable doneCv;

        // Run all but the last chunk on the pool; run the last chunk on
        // the calling thread itself. This uses the calling thread as an
        // extra worker (avoids wasting it while it waits) and guarantees
        // forward progress even if the pool's queue is temporarily busy
        // with other work.
        size_t submitted = 0;
        size_t lastStart = 0, lastEnd = 0;
        bool haveLast = false;

        for (size_t c = 0; c < chunkCount; ++c)
        {
            size_t start = c * chunkSize;
            size_t end = (std::min)(start + chunkSize, count);
            if (start >= end) break;

            if (c == chunkCount - 1)
            {
                lastStart = start;
                lastEnd = end;
                haveLast = true;
                continue;
            }

            ++submitted;
            {
                // Counted before the push, a worker can finish it right away.
                std::lock_guard<std::mutex> lk(doneMutex);
                ++remaining;
            }
            {
                std::lock_guard<std::mutex> lock(m_queueMutex);
                m_tasks.push([&fn, start, end, &remaining, &doneMutex, &doneCv]()
                    {
                        fn(start, end);
                        // Under the lock, because the caller may return and
                        // destroy the mutex as soon as it sees zero.
                        std::lock_guard<std::mutex> lk(doneMutex);
                        if (--remaining == 0)
                            doneCv.notify_all();
                    });
            }
        }

        if (submitted > 0)
            m_cv.notify_all();

        if (haveLast)
            fn(lastStart, lastEnd);

        if (submitted > 0)
        {
            std::unique_lock<std::mutex> lock(doneMutex);
            doneCv.wait(lock, [&]() { return remaining == 0; });
        }
    }

    void ThreadPool::workerLoop()
    {
        t_inWorker = true;
        while (true)
        {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(m_queueMutex);
                m_cv.wait(lock, [this]() { return m_stop || !m_tasks.empty(); });
                if (m_stop && m_tasks.empty()) return;
                task = std::move(m_tasks.front());
                m_tasks.pop();
            }
            task();
        }
    }

} // namespace core
