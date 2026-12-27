#include "render/ShadowAtlas.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "core/Assert.h"
#include "core/Log.h"
#include "scene/SceneComponents.h"

namespace vt {

ShadowAtlasAllocator::ShadowAtlasAllocator(u32 atlasSize, u32 minTileSize)
    : m_atlasSize(atlasSize), m_minTileSize(minTileSize) {
    VT_ASSERT(std::has_single_bit(atlasSize) && std::has_single_bit(minTileSize) && minTileSize <= atlasSize,
              "shadow atlas sizes must be powers of two");
    u32 levels = 1;
    for (u32 size = atlasSize; size > minTileSize; size /= 2) {
        ++levels;
    }
    u32 nodes = 0;
    for (u32 level = 0, count = 1; level < levels; ++level, count *= 4) {
        nodes += count;
    }
    m_nodes.resize(nodes);
}

void ShadowAtlasAllocator::Reset() {
    std::fill(m_nodes.begin(), m_nodes.end(), Node{});
}

std::optional<ShadowTile> ShadowAtlasAllocator::Allocate(u32 size) {
    size = std::max(std::bit_ceil(std::max(size, 1u)), m_minTileSize);
    if (size > m_atlasSize) {
        return std::nullopt;
    }
    ShadowTile tile;
    if (AllocateIn(0, m_atlasSize, size, 0, 0, tile)) {
        return tile;
    }
    return std::nullopt;
}

std::optional<u32> ShadowAtlasAllocator::AllocateIn(u32 node, u32 nodeSize, u32 size, u32 x, u32 y,
                                                    ShadowTile& out) {
    Node& n = m_nodes[node];
    if (n.used) {
        return std::nullopt;
    }
    if (nodeSize == size) {
        if (n.split) {
            return std::nullopt; // partly used by smaller tiles
        }
        n.used = true;
        out = ShadowTile{x, y, size};
        return node;
    }
    n.split = true;
    const u32 half = nodeSize / 2;
    for (u32 child = 0; child < 4; ++child) {
        const u32 cx = x + (child % 2) * half;
        const u32 cy = y + (child / 2) * half;
        if (auto result = AllocateIn(node * 4 + 1 + child, half, size, cx, cy, out)) {
            return result;
        }
    }
    // Nothing fit: undo the split if every child is still empty.
    bool anyChildInUse = false;
    for (u32 child = 0; child < 4; ++child) {
        const Node& c = m_nodes[node * 4 + 1 + child];
        anyChildInUse = anyChildInUse || c.used || c.split;
    }
    n.split = anyChildInUse;
    return std::nullopt;
}

void ShadowAtlasAllocator::Free(const ShadowTile& tile) {
    const bool freed = FreeIn(0, m_atlasSize, 0, 0, tile);
    VT_ASSERT(freed, "freeing a shadow tile that is not allocated");
    (void)freed;
}

bool ShadowAtlasAllocator::FreeIn(u32 node, u32 nodeSize, u32 x, u32 y, const ShadowTile& tile) {
    Node& n = m_nodes[node];
    if (nodeSize == tile.size) {
        if (x != tile.x || y != tile.y || !n.used) {
            return false;
        }
        n.used = false;
        return true;
    }
    if (!n.split || nodeSize < tile.size) {
        return false;
    }
    const u32 half = nodeSize / 2;
    const u32 child = (tile.x >= x + half ? 1u : 0u) + (tile.y >= y + half ? 2u : 0u);
    const u32 cx = x + (child % 2) * half;
    const u32 cy = y + (child / 2) * half;
    if (!FreeIn(node * 4 + 1 + child, half, cx, cy, tile)) {
        return false;
    }
    bool anyChildInUse = false;
    for (u32 c = 0; c < 4; ++c) {
        const Node& childNode = m_nodes[node * 4 + 1 + c];
        anyChildInUse = anyChildInUse || childNode.used || childNode.split;
    }
    n.split = anyChildInUse; // merge back into one free tile
    return true;
}

u32 ShadowAtlasAllocator::FreeArea() const {
    // Area of used leaves, computed by walking the tree.
    u64 used = 0;
    std::vector<std::pair<u32, u32>> stack{{0, m_atlasSize}};
    while (!stack.empty()) {
        const auto [node, size] = stack.back();
        stack.pop_back();
        const Node& n = m_nodes[node];
        if (n.used) {
            used += u64{size} * size;
        } else if (n.split) {
            for (u32 child = 0; child < 4; ++child) {
                stack.emplace_back(node * 4 + 1 + child, size / 2);
            }
        }
    }
    return static_cast<u32>(u64{m_atlasSize} * m_atlasSize - used);
}

ShadowPlanner::ShadowPlanner(const ShadowSettings& settings)
    : m_settings(settings),
      m_atlas(settings.atlasSize, std::min({settings.spotTileSize, settings.cascadeTileSize, settings.pointTileSize,
                                                settings.atlasSize})) {
    m_settings.cascadeCount = std::clamp(m_settings.cascadeCount, 1u, 4u);
}

std::vector<f32> ShadowPlanner::CascadeSplits(u32 count, f32 nearDistance, f32 farDistance, f32 lambda) {
    std::vector<f32> splits(count + 1);
    splits[0] = nearDistance;
    for (u32 i = 1; i <= count; ++i) {
        const f32 t = static_cast<f32>(i) / static_cast<f32>(count);
        const f32 logarithmic = nearDistance * std::pow(farDistance / nearDistance, t);
        const f32 uniform = nearDistance + (farDistance - nearDistance) * t;
        splits[i] = lambda * logarithmic + (1.0f - lambda) * uniform;
    }
    splits[count] = farDistance;
    return splits;
}

void ShadowPlanner::Plan(std::vector<GpuLight>& lights, f32 cameraNear) {
    m_atlas.Reset();
    m_views.clear();
    bool full = false;
    // Directional lights first: their cascades cover the whole view and matter most. Point lights last:
    // they need six tiles.
    for (const u32 pass : {static_cast<u32>(LightType::Directional), static_cast<u32>(LightType::Spot),
                           static_cast<u32>(LightType::Point)}) {
        for (u32 index = 0; index < lights.size(); ++index) {
            GpuLight& light = lights[index];
            if (light.type != pass) {
                continue;
            }
            light.shadowView = kNoShadow;
            light.shadowCount = 0;
            if (light.castsShadows == 0) {
                continue;
            }
            const bool directional = pass == static_cast<u32>(LightType::Directional);
            const bool point = pass == static_cast<u32>(LightType::Point);
            const u32 count = directional ? m_settings.cascadeCount : point ? 6u : 1u;
            const u32 tileSize = directional ? m_settings.cascadeTileSize
                                 : point     ? m_settings.pointTileSize
                                             : m_settings.spotTileSize;
            std::vector<ShadowTile> tiles;
            for (u32 i = 0; i < count; ++i) {
                if (auto tile = m_atlas.Allocate(tileSize)) {
                    tiles.push_back(*tile);
                }
            }
            if (tiles.size() < count) {
                for (const ShadowTile& tile : tiles) {
                    m_atlas.Free(tile);
                }
                full = true;
                continue;
            }
            const std::vector<f32> splits =
                directional ? CascadeSplits(count, std::max(cameraNear, 0.01f), m_settings.cascadeDistance,
                                            m_settings.cascadeSplitLambda)
                            : std::vector<f32>(count + 1, 0.0f);
            light.shadowView = static_cast<u32>(m_views.size());
            light.shadowCount = count;
            for (u32 i = 0; i < count; ++i) {
                m_views.push_back(ShadowViewRequest{index, i, tiles[i], splits[i], splits[i + 1]});
            }
        }
    }
    if (full && !m_warnedFull) {
        m_warnedFull = true;
        VT_LOG_WARN("shadows: the {}x{} shadow atlas is full; some lights render without shadows",
                    m_settings.atlasSize, m_settings.atlasSize);
    }
}

} // namespace vt
