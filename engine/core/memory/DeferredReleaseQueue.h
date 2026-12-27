#pragma once

// Releases resources only after the GPU has finished every submission that could still use them.
//
// Each release is tagged with the serial of the latest submission when it was requested; Collect(serial)
// runs every release whose tag is <= the serial the GPU has completed. WebGPU objects are never left to
// the JavaScript garbage collector: their owner calls Destroy() from here (Architecture 5.2).
// Main-thread only.

#include <deque>
#include <utility>

#include "core/Base.h"
#include "core/InplaceFunction.h"

namespace vt {

class DeferredReleaseQueue {
public:
    using Release = InplaceFunction<void(), 48>;

    ~DeferredReleaseQueue() { ReleaseAll(); }

    void Enqueue(u64 submissionSerial, Release release) {
        m_pending.emplace_back(submissionSerial, std::move(release));
    }

    // Runs the releases of every submission up to and including `completedSerial`.
    usize Collect(u64 completedSerial) {
        usize released = 0;
        while (!m_pending.empty() && m_pending.front().first <= completedSerial) {
            Release release = std::move(m_pending.front().second);
            m_pending.pop_front();
            release();
            ++released;
        }
        return released;
    }

    // Shutdown: the device is idle or being destroyed.
    void ReleaseAll() {
        while (!m_pending.empty()) {
            Release release = std::move(m_pending.front().second);
            m_pending.pop_front();
            release();
        }
    }

    usize PendingCount() const { return m_pending.size(); }

private:
    std::deque<std::pair<u64, Release>> m_pending; // serials are non-decreasing
};

} // namespace vt
