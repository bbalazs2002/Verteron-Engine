#pragma once
// Clustered light lists (forward+): the view frustum is split into CLUSTER_X x CLUSTER_Y screen tiles and
// CLUSTER_Z depth slices (exponential between the near and far plane). Each cluster holds a count followed
// by up to CLUSTER_MAX_LIGHTS light indices (CLUSTER_STRIDE u32 per cluster).
// Must match engine/gpu/LightClusters.h.

const CLUSTER_X : u32 = 16u;
const CLUSTER_Y : u32 = 9u;
const CLUSTER_Z : u32 = 24u;
const CLUSTER_MAX_LIGHTS : u32 = 63u;
const CLUSTER_STRIDE : u32 = 64u;

// Depth slice of a view distance (> 0) for the near/far planes in frame.projection.zw.
fn cluster_slice(distance : f32, near : f32, far : f32) -> u32 {
    let t = log(max(distance, near) / near) / log(far / near);
    return min(u32(max(t, 0.0) * f32(CLUSTER_Z)), CLUSTER_Z - 1u);
}

// View distance where slice `slice` starts.
fn cluster_slice_start(slice : u32, near : f32, far : f32) -> f32 {
    return near * pow(far / near, f32(slice) / f32(CLUSTER_Z));
}

// Cluster of a fragment: framebuffer position (pixels, y down), viewport size, view distance.
fn cluster_index(pixel : vec2f, viewport : vec2f, distance : f32, near : f32, far : f32) -> u32 {
    let tile = min(vec2u(pixel / viewport * vec2f(f32(CLUSTER_X), f32(CLUSTER_Y))),
                   vec2u(CLUSTER_X - 1u, CLUSTER_Y - 1u));
    return (cluster_slice(distance, near, far) * CLUSTER_Y + tile.y) * CLUSTER_X + tile.x;
}
