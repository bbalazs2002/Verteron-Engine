#include "render/DrawBatches.h"

namespace vt {

void DrawBatches::Build(const std::vector<u32>& renderableSlots, const std::vector<GpuNodeRender>& renders,
                        u32 primitiveCount) {
    m_batches.clear();
    m_primitiveBatch.assign(primitiveCount, kNoBatch);
    m_skipped = 0;
    // Batches are created in order of first use, which keeps the result deterministic.
    for (const u32 slot : renderableSlots) {
        const u32 primitive = renders[slot].mesh;
        if (primitive >= primitiveCount) {
            ++m_skipped;
            continue;
        }
        u32& batch = m_primitiveBatch[primitive];
        if (batch == kNoBatch) {
            batch = static_cast<u32>(m_batches.size());
            m_batches.push_back(DrawBatch{primitive, 0, 0});
        }
        ++m_batches[batch].maxInstances;
    }
    u32 base = 0;
    for (DrawBatch& batch : m_batches) {
        batch.instanceBase = base;
        base += batch.maxInstances;
    }
    m_instanceCapacity = base;
}

} // namespace vt
