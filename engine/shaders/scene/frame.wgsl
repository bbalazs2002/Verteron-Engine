#pragma once
// Per-frame constants (bind group 0, binding 0 in every scene pass). Layout: engine/render/FrameUniforms.h.

struct Frame {
    view_projection : mat4x4f,
    view : mat4x4f,
    camera_position : vec4f,
    frustum : array<vec4f, 6>, // left, right, bottom, top, near, far; xyz inward normal, w distance
    light_direction : vec4f,   // xyz towards the light (temporary single light until the light buffer)
    viewport : vec4f,          // width, height, 1 / width, 1 / height
    time : vec4f,              // seconds, delta, frame index, 0
}

fn sphere_in_frustum(frame : Frame, center : vec3f, radius : f32) -> bool {
    for (var i = 0u; i < 6u; i = i + 1u) {
        let plane = frame.frustum[i];
        if (dot(plane.xyz, center) + plane.w < -radius) {
            return false;
        }
    }
    return true;
}
