#include "ecs/Archetype.h"

#include "core/Assert.h"
#include "core/memory/Allocator.h"

namespace vt {

namespace {

// Total bytes needed for `capacity` rows, starting with the entity column.
usize LayoutSize(const std::vector<u32>& sizes, const std::vector<u32>& alignments, u32 capacity,
                 std::vector<u32>* offsets) {
    usize offset = sizeof(Entity) * static_cast<usize>(capacity);
    for (usize i = 0; i < sizes.size(); ++i) {
        offset = AlignUp(offset, alignments[i]);
        if (offsets != nullptr) {
            (*offsets)[i] = static_cast<u32>(offset);
        }
        offset += static_cast<usize>(sizes[i]) * capacity;
    }
    return offset;
}

} // namespace

Archetype::Archetype(const ComponentRegistry& registry, const ComponentMask& mask) : m_mask(mask) {
    m_columnOf.fill(-1);
    std::vector<u32> alignments;
    usize rowBytes = sizeof(Entity);
    for (u32 id = 0; id < kMaxComponents; ++id) {
        if (!mask.test(id)) {
            continue;
        }
        const ComponentInfo& info = registry.Info(static_cast<ComponentId>(id));
        m_columnOf[id] = static_cast<i16>(m_components.size());
        m_components.push_back(static_cast<ComponentId>(id));
        m_columnSizes.push_back(info.size);
        alignments.push_back(info.alignment);
        rowBytes += info.size;
    }
    m_columnOffsets.resize(m_components.size());

    u32 capacity = static_cast<u32>(kChunkSize / rowBytes);
    while (capacity > 0 && LayoutSize(m_columnSizes, alignments, capacity, nullptr) > kChunkSize) {
        --capacity;
    }
    VT_VERIFY(capacity > 0, "an entity of this archetype does not fit into one chunk");
    m_capacity = capacity;
    LayoutSize(m_columnSizes, alignments, capacity, &m_columnOffsets);
}

} // namespace vt
