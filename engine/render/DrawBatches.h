#pragma once

// Groups renderable scene nodes by primitive for GPU-driven drawing: one indirect draw per primitive in
// use, its instances written by the culling pass into a contiguous range of the visible-instance list.
// Rebuilt on the CPU only when the set of renderables (or their primitives) changes.

#include <vector>

#include "core/Base.h"
#include "scene/SceneSync.h"

namespace vt {

struct DrawBatch {
    u32 primitive = 0;
    u32 instanceBase = 0; // first entry in the visible-instance list
    u32 maxInstances = 0; // renderables that use the primitive (upper bound of visible ones)
};

class DrawBatches {
public:
    // `primitiveCount` is the size of the mesh pool's primitive table; renderables that reference a
    // primitive outside it are skipped (and counted in SkippedRenderables()).
    void Build(const std::vector<u32>& renderableSlots, const std::vector<GpuNodeRender>& renders, u32 primitiveCount);

    const std::vector<DrawBatch>& Batches() const { return m_batches; }
    // primitive id -> batch index (kNoBatch if unused); size = primitiveCount.
    const std::vector<u32>& PrimitiveBatch() const { return m_primitiveBatch; }
    u32 InstanceCapacity() const { return m_instanceCapacity; }
    u32 SkippedRenderables() const { return m_skipped; }

    static constexpr u32 kNoBatch = 0xFFFFFFFFu;

private:
    std::vector<DrawBatch> m_batches;
    std::vector<u32> m_primitiveBatch;
    u32 m_instanceCapacity = 0;
    u32 m_skipped = 0;
};

} // namespace vt
