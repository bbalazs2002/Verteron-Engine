// GPU-driven culling for every view at once (y = view: 0 = camera, 1.. = shadow views): `reset` clears
// each (view, batch) instance count, `cull` tests each renderable's world bounding sphere against the
// view's frustum and appends visible ones to the batch's list for that view (atomic counter in the
// indirect draw arguments: indexCount, instanceCount, firstIndex, baseVertex, firstInstance).
// Layout: args[slot][batch], visible[slot][instance_capacity]; slots 0..view_count-1 are the views, slot
// late_view (= view_count) holds the camera's late (occlusion) pass.
//
// Two-pass occlusion culling for the camera (Architecture 6.2): `cull` draws, in the early pass, only what
// was visible last frame (one visibility entry per renderable); after the early forward pass the depth
// buffer becomes a Hi-Z pyramid and `cull_late` tests every renderable in the frustum against it, records
// the result for the next frame and appends the newly visible ones to the late slot.
#include "scene/frame.wgsl"
#include "scene/scene_types.wgsl"
#include "shading/shadows.wgsl"

struct CullParams {
    renderable_count : u32,
    batch_count : u32,
    view_count : u32,
    instance_capacity : u32,
    late_view : u32, // slot of the camera's late pass (= view_count)
    occlusion : u32, // 0: no occlusion culling (early pass draws everything in the frustum)
    hiz_levels : u32,
    visibility_offset : u32, // start of the per-renderable visibility in `visible`
}

@group(0) @binding(0) var<uniform> frame : Frame;
@group(0) @binding(1) var<uniform> params : CullParams;
@group(0) @binding(2) var<storage, read> world_matrices : array<mat4x4f>;
@group(0) @binding(3) var<storage, read> renders : array<NodeRender>;
@group(0) @binding(4) var<storage, read> renderable : array<u32>;
@group(0) @binding(5) var<storage, read> primitives : array<Primitive>;
@group(0) @binding(6) var<storage, read> primitive_draw : array<vec2u>; // (batch, instance base)
@group(0) @binding(7) var<storage, read_write> draw_args : array<atomic<u32>>;
@group(0) @binding(8) var<storage, read_write> visible : array<u32>;
@group(0) @binding(9) var<storage, read> shadow_views : array<ShadowView>;
@group(0) @binding(10) var hiz : texture_2d<f32>;
// `visible` also holds the per-renderable visibility of the last frame after the instance lists
// (visible[visibility_offset + renderable index]): a separate buffer would exceed the default limit of 8
// storage buffers per shader stage.

@compute @workgroup_size(64)
fn reset(@builtin(global_invocation_id) id : vec3u) {
    if (id.x < params.batch_count && id.y <= params.late_view) {
        atomicStore(&draw_args[(id.y * params.batch_count + id.x) * 5u + 1u], 0u);
    }
}

struct Bounds {
    valid : bool,
    center : vec3f,
    radius : f32,
}

// World bounding sphere of the renderable in scene slot `slot` (invalid: no live primitive).
fn renderable_bounds(slot : u32) -> Bounds {
    var bounds : Bounds;
    let primitive_id = renders[slot].mesh;
    if (primitive_id >= arrayLength(&primitives) || primitives[primitive_id].alive == 0u) {
        return bounds;
    }
    let primitive = primitives[primitive_id];
    let world = world_matrices[slot];
    bounds.center = (world * vec4f(primitive.bounds_center, 1.0)).xyz;
    let scale = max(length(world[0].xyz), max(length(world[1].xyz), length(world[2].xyz)));
    bounds.radius = primitive.bounds_radius * scale;
    bounds.valid = true;
    return bounds;
}

fn append_visible(slot_view : u32, slot : u32) {
    let draw = primitive_draw[renders[slot].mesh];
    let index = atomicAdd(&draw_args[(slot_view * params.batch_count + draw.x) * 5u + 1u], 1u);
    visible[slot_view * params.instance_capacity + draw.y + index] = slot;
}

// Clip depth (0..1) of view-space depth z (negative in front of the camera) for frame.projection.
fn view_depth_to_clip(z : f32) -> f32 {
    let n = frame.projection.z;
    let f = frame.projection.w;
    return f * (z + n) / ((f - n) * z);
}

// True if the sphere is certainly hidden behind the depth in the Hi-Z pyramid.
fn occluded(center : vec3f, radius : f32) -> bool {
    let view_center = (frame.view * vec4f(center, 1.0)).xyz;
    // Bounding cube corners must all be in front of the near plane for a valid projection.
    if (-view_center.z - radius * 1.7321 <= frame.projection.z) {
        return false;
    }
    var low = vec2f(1e9);
    var high = vec2f(-1e9);
    for (var i = 0u; i < 8u; i = i + 1u) {
        let corner = center + radius * vec3f(select(-1.0, 1.0, (i & 1u) != 0u), select(-1.0, 1.0, (i & 2u) != 0u),
                                             select(-1.0, 1.0, (i & 4u) != 0u));
        let clip = frame.view_projection * vec4f(corner, 1.0);
        let ndc = clip.xy / clip.w;
        low = min(low, ndc);
        high = max(high, ndc);
    }
    if (any(high < vec2f(-1.0)) || any(low > vec2f(1.0))) {
        return false; // off screen (the frustum test decides)
    }
    let size = vec2f(textureDimensions(hiz, 0));
    // Pixel rectangle (y down); uv_min uses the top edge, i.e. the highest ndc y.
    let pixel_low = clamp(vec2f(low.x * 0.5 + 0.5, 0.5 - high.y * 0.5) * size, vec2f(0.0), size - 1.0);
    let pixel_high = clamp(vec2f(high.x * 0.5 + 0.5, 0.5 - low.y * 0.5) * size, vec2f(0.0), size - 1.0);
    // Coarsest useful level: the rectangle spans at most 4x4 texels there.
    let extent = max(pixel_high.x - pixel_low.x, pixel_high.y - pixel_low.y);
    var level = u32(clamp(ceil(log2(max(extent, 1.0))) - 1.0, 0.0, f32(params.hiz_levels - 1u)));
    loop {
        let span = (vec2u(pixel_high) >> vec2u(level)) - (vec2u(pixel_low) >> vec2u(level));
        if ((span.x <= 3u && span.y <= 3u) || level + 1u >= params.hiz_levels) {
            break;
        }
        level = level + 1u;
    }
    let level_size = textureDimensions(hiz, level);
    let texel_first = min(vec2u(pixel_low) >> vec2u(level), level_size - 1u);
    let texel_last = min(vec2u(pixel_high) >> vec2u(level), level_size - 1u);
    var farthest = 0.0;
    for (var y = texel_first.y; y <= texel_last.y; y = y + 1u) {
        for (var x = texel_first.x; x <= texel_last.x; x = x + 1u) {
            farthest = max(farthest, textureLoad(hiz, vec2u(x, y), i32(level)).r);
        }
    }
    let nearest = view_depth_to_clip(view_center.z + radius);
    return nearest > farthest;
}

@compute @workgroup_size(64)
fn cull(@builtin(global_invocation_id) id : vec3u) {
    if (id.x >= params.renderable_count || id.y >= params.view_count) {
        return;
    }
    // Early camera pass with occlusion culling: only what was visible last frame.
    if (id.y == 0u && params.occlusion != 0u && visible[params.visibility_offset + id.x] == 0u) {
        return;
    }
    let slot = renderable[id.x];
    if (id.y > 0u && (renders[slot].flags & RENDER_CASTS_SHADOWS) == 0u) {
        return; // not a shadow caster
    }
    let bounds = renderable_bounds(slot);
    if (!bounds.valid) {
        return;
    }
    var planes = frame.frustum;
    if (id.y > 0u) {
        planes = shadow_views[id.y - 1u].frustum;
    }
    if (sphere_in_planes(planes, bounds.center, bounds.radius)) {
        append_visible(id.y, slot);
    }
}

@compute @workgroup_size(64)
fn cull_late(@builtin(global_invocation_id) id : vec3u) {
    if (id.x >= params.renderable_count || params.occlusion == 0u) {
        return;
    }
    let slot = renderable[id.x];
    let bounds = renderable_bounds(slot);
    var visible_now = false;
    if (bounds.valid && sphere_in_planes(frame.frustum, bounds.center, bounds.radius)) {
        visible_now = !occluded(bounds.center, bounds.radius);
    }
    let was_visible = visible[params.visibility_offset + id.x] != 0u;
    visible[params.visibility_offset + id.x] = select(0u, 1u, visible_now);
    if (visible_now && !was_visible) {
        append_visible(params.late_view, slot);
    }
}
