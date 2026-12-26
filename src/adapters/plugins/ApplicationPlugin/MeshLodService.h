#pragma once

#include "ports/IMeshLodService.h"

#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

// Simplifies one mesh at a time on its own thread, and keeps the results in
// memory for as long as their original is loaded.
class MeshLodService final : public ports::IMeshLodService
{
public:
    MeshLodService();
    // Waits for the mesh it is working on, and drops the rest.
    ~MeshLodService() override;

    MeshLodService(const MeshLodService&) = delete;
    MeshLodService& operator=(const MeshLodService&) = delete;

    std::shared_ptr<domain::v1::Mesh> simplified(const std::shared_ptr<domain::v1::Mesh>& original) override;

private:
    using WeakMesh = std::weak_ptr<domain::v1::Mesh>;

    struct Copy
    {
        std::shared_ptr<domain::v1::Mesh> mesh;   // null until it is ready
        bool useOriginal = false;                 // instead of a pointer to it, which would keep it loaded
    };

    void work();

    std::mutex m_mutex;   // for everything below, except m_thread
    std::condition_variable m_wake;
    std::map<WeakMesh, Copy, std::owner_less<>> m_copies;
    std::deque<WeakMesh> m_queue;
    bool m_stopping = false;

    std::thread m_thread;   // last, so that it starts when the rest is ready
};
