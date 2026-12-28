#pragma once
// Per-frame constants (bind group 0, binding 0 in every scene pass). Layout: engine/render/FrameUniforms.h.
// The same frustum test is used for the camera and for shadow views.

struct Frame {
    view_projection : mat4x4f,
    view : mat4x4f,
    camera_position : vec4f,
    frustum : array<vec4f, 6>, // left, right, bottom, top, near, far; xyz inward normal, w distance
    ambient : vec4f,           // rgb ambient light (linear), a unused
    viewport : vec4f,          // width, height, 1 / width, 1 / height
    time : vec4f,              // seconds, delta, frame index, 0
    inverse_view : mat4x4f,
    projection : vec4f,        // tan(fov_x / 2), tan(fov_y / 2), near, far (perspective)
    debug : vec4u,             // x: DEBUG_* view (RenderDebugMode)
}

const DEBUG_NONE : u32 = 0u;
const DEBUG_RELIEF_STEPS : u32 = 1u;
const DEBUG_RELIEF_HEIGHT : u32 = 2u;
const DEBUG_RELIEF_CONE : u32 = 3u;
const DEBUG_LIGHT_COUNT : u32 = 4u;
const DEBUG_NORMALS : u32 = 5u;      // world-space normal as colour
const DEBUG_UNLIT : u32 = 6u;        // material colours with a flat ambient tint, no lights or shadows
const DEBUG_NO_MATERIALS : u32 = 7u; // lit like Lit, but every surface is plain grey without relief

fn camera_forward(frame : Frame) -> vec3f {
    return -frame.inverse_view[2].xyz;
}

fn sphere_in_planes(planes : array<vec4f, 6>, center : vec3f, radius : f32) -> bool {
    for (var i = 0u; i < 6u; i = i + 1u) {
        let plane = planes[i];
        if (dot(plane.xyz, center) + plane.w < -radius) {
            return false;
        }
    }
    return true;
}

// Gribb-Hartmann plane extraction for clip depth 0..1 (mirrors engine/geometry/Frustum.h).
fn frustum_planes(m : mat4x4f) -> array<vec4f, 6> {
    let row0 = vec4f(m[0].x, m[1].x, m[2].x, m[3].x);
    let row1 = vec4f(m[0].y, m[1].y, m[2].y, m[3].y);
    let row2 = vec4f(m[0].z, m[1].z, m[2].z, m[3].z);
    let row3 = vec4f(m[0].w, m[1].w, m[2].w, m[3].w);
    var planes = array<vec4f, 6>(row3 + row0, row3 - row0, row3 + row1, row3 - row1, row2, row3 - row2);
    for (var i = 0u; i < 6u; i = i + 1u) {
        planes[i] = planes[i] / length(planes[i].xyz);
    }
    return planes;
}
