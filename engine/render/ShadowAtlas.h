#pragma once

// Shadow atlas planning (CPU side). One depth texture holds every shadow map as a square tile: a spot
// light uses one tile, a directional light one tile per cascade, a point light six (cube faces). Tiles are allocated with a quadtree
// buddy allocator (power-of-two sizes, so freeing merges back into larger tiles without fragmentation).

#include <optional>
#include <vector>

#include "core/Base.h"
#include "scene/LightSync.h"

namespace vt {

struct ShadowTile {
    u32 x = 0;
    u32 y = 0;
    u32 size = 0;
};

class ShadowAtlasAllocator {
public:
    // `atlasSize` and `minTileSize` must be powers of two.
    ShadowAtlasAllocator(u32 atlasSize, u32 minTileSize);

    // Allocates a tile of `size` (rounded up to a power of two, at least the minimum tile size).
    std::optional<ShadowTile> Allocate(u32 size);
    void Free(const ShadowTile& tile);
    void Reset();

    u32 AtlasSize() const { return m_atlasSize; }
    u32 FreeArea() const;

private:
    struct Node {
        bool split = false;
        bool used = false;
    };
    // Nodes in a complete quadtree, level by level; node i's children are 4i+1 .. 4i+4.
    std::optional<u32> AllocateIn(u32 node, u32 nodeSize, u32 size, u32 x, u32 y, ShadowTile& out);
    bool FreeIn(u32 node, u32 nodeSize, u32 x, u32 y, const ShadowTile& tile);

    u32 m_atlasSize;
    u32 m_minTileSize;
    std::vector<Node> m_nodes;
};

struct ShadowSettings {
    u32 atlasSize = 4096;
    u32 spotTileSize = 1024;
    u32 cascadeTileSize = 1024;
    u32 pointTileSize = 512;       // per cube face (6 tiles per point light)
    u32 cascadeCount = 4;          // directional lights (1..4)
    f32 cascadeDistance = 60.0f;   // shadows end this far from the camera
    f32 cascadeSplitLambda = 0.75f; // 0 = uniform splits, 1 = logarithmic
};

// One shadow map to render: a light (index into the light list) seen through a tile.
// Matches the CPU-written part of `struct ShadowView` in engine/shaders/shading/shadows.wgsl.
struct ShadowViewRequest {
    u32 light = 0;
    u32 cascade = 0; // cascade index for directional lights, cube face (0..5: +X -X +Y -Y +Z -Z) for points
    ShadowTile tile;
    f32 splitNear = 0.0f; // directional: camera distance range of the cascade
    f32 splitFar = 0.0f;
};

class ShadowPlanner {
public:
    explicit ShadowPlanner(const ShadowSettings& settings = {});

    // Assigns tiles to the lights that cast shadows and writes each light's shadowView/shadowCount.
    // Lights that do not fit get no shadow (reported once). Priority: directional, spot, point.
    void Plan(std::vector<GpuLight>& lights, f32 cameraNear);

    const std::vector<ShadowViewRequest>& Views() const { return m_views; }
    const ShadowSettings& Settings() const { return m_settings; }

    // Practical split scheme (Zhang et al.): blend of uniform and logarithmic distances.
    static std::vector<f32> CascadeSplits(u32 count, f32 nearDistance, f32 farDistance, f32 lambda);

private:
    ShadowSettings m_settings;
    ShadowAtlasAllocator m_atlas;
    std::vector<ShadowViewRequest> m_views;
    bool m_warnedFull = false;
};

} // namespace vt
