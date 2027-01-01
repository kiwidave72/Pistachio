#include "adapters/plugins/ApplicationPlugin/MeshLodService.h"

#include "adapters/plugins/ApplicationPlugin/MeshSimplifier.h"

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <iterator>
#include <utility>

using domain::v1::Mesh;

MeshLodService::MeshLodService()
    : m_thread([this] { work(); })
{
}

MeshLodService::~MeshLodService()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stopping = true;
    }
    m_wake.notify_one();
    m_thread.join();
}

std::shared_ptr<Mesh> MeshLodService::simplified(const std::shared_ptr<Mesh>& original)
{
    if (!original) return nullptr;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const auto found = m_copies.find(original);
        if (found != m_copies.end())
            return found->second.useOriginal ? original : found->second.mesh;

        // Forget the meshes that are no longer loaded.
        for (auto it = m_copies.begin(); it != m_copies.end();)
            it = it->first.expired() ? m_copies.erase(it) : std::next(it);

        m_copies.emplace(original, Copy{});
        m_queue.push_back(original);
    }
    m_wake.notify_one();
    return nullptr;
}

void MeshLodService::work()
{
    size_t meshes = 0, before = 0, after = 0;   // since the queue was last empty
    double milliseconds = 0.0;

    std::unique_lock<std::mutex> lock(m_mutex);
    for (;;)
    {
        if (m_queue.empty() && meshes > 0)
        {
            printf("[MeshLod] Simplified %zu meshes in %.0f ms: %zu -> %zu triangles\n",
                meshes, milliseconds, before, after);
            meshes = before = after = 0;
            milliseconds = 0.0;
        }
        m_wake.wait(lock, [this] { return m_stopping || !m_queue.empty(); });
        if (m_stopping) return;

        const WeakMesh next = m_queue.front();
        m_queue.pop_front();
        std::shared_ptr<Mesh> original = next.lock();
        if (!original) continue;

        lock.unlock();
        const auto start = std::chrono::steady_clock::now();
        std::shared_ptr<Mesh> copy;
        try
        {
            copy = simplifyMesh(original, k_maxError);
        }
        catch (const std::exception& e)
        {
            printf("[MeshLod] Could not simplify \"%s\": %s\n", original->fileName.c_str(), e.what());
            copy = original;
        }
        const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
        const bool useOriginal = copy == original;

        ++meshes;
        before += original->indices.size() / 3;
        after += copy->indices.size() / 3;
        milliseconds += elapsed.count();
        if (useOriginal) copy.reset();
        original.reset();   // not under the lock, this can be the last one
        lock.lock();

        const auto entry = m_copies.find(next);
        if (entry != m_copies.end()) entry->second = Copy{ std::move(copy), useOriginal };
    }
}
