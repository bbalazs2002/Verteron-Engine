// Assigns lights to clusters (one invocation per cluster): directional lights go everywhere, point and
// spot lights where their range sphere touches the cluster's view-space bounding box.
#include "scene/frame.wgsl"
#include "shading/lighting.wgsl"
#include "shading/clusters.wgsl"

struct ClusterParams {
    light_count : u32,
}

@group(0) @binding(0) var<uniform> frame : Frame;
@group(0) @binding(1) var<uniform> params : ClusterParams;
@group(0) @binding(2) var<storage, read> lights : array<Light>;
@group(0) @binding(3) var<storage, read> world_matrices : array<mat4x4f>;
@group(0) @binding(4) var<storage, read_write> clusters : array<u32>;

@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id : vec3u) {
    let cluster = id.x;
    if (cluster >= CLUSTER_X * CLUSTER_Y * CLUSTER_Z) {
        return;
    }
    let tile = vec2u(cluster % CLUSTER_X, (cluster / CLUSTER_X) % CLUSTER_Y);
    let slice = cluster / (CLUSTER_X * CLUSTER_Y);
    let near = frame.projection.z;
    let far = frame.projection.w;
    let d0 = cluster_slice_start(slice, near, far);
    let d1 = cluster_slice_start(slice + 1u, near, far);
    // Tile in ndc (screen y down -> ndc y up).
    let x0 = -1.0 + 2.0 * f32(tile.x) / f32(CLUSTER_X);
    let x1 = -1.0 + 2.0 * f32(tile.x + 1u) / f32(CLUSTER_X);
    let y1 = 1.0 - 2.0 * f32(tile.y) / f32(CLUSTER_Y);
    let y0 = 1.0 - 2.0 * f32(tile.y + 1u) / f32(CLUSTER_Y);
    let tan_xy = frame.projection.xy;
    var low = vec3f(1e30);
    var high = vec3f(-1e30);
    for (var i = 0u; i < 8u; i = i + 1u) {
        let d = select(d0, d1, (i & 4u) != 0u);
        let ndc = vec2f(select(x0, x1, (i & 1u) != 0u), select(y0, y1, (i & 2u) != 0u));
        let corner = vec3f(ndc * tan_xy * d, -d);
        low = min(low, corner);
        high = max(high, corner);
    }
    let base = cluster * CLUSTER_STRIDE;
    var count = 0u;
    let light_count = min(params.light_count, MAX_LIGHTS); // bounded by a constant (LightSync's kMaxLights)
    for (var l = 0u; l < light_count && count < CLUSTER_MAX_LIGHTS; l = l + 1u) {
        let light = lights[l];
        var touches = light.kind == LIGHT_DIRECTIONAL;
        if (!touches) {
            let center = (frame.view * vec4f(world_matrices[light.slot][3].xyz, 1.0)).xyz;
            let closest = clamp(center, low, high);
            let offset = center - closest;
            touches = dot(offset, offset) <= light.range * light.range;
        }
        if (touches) {
            clusters[base + 1u + count] = l;
            count = count + 1u;
        }
    }
    clusters[base] = count;
}
