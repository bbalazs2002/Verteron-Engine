// Computes the view-projection matrix and frustum planes of every shadow view on the GPU, where the light
// transforms live. Spot: perspective along the light's -Z covering the cone. Point: six 90-degree
// perspective views (cube faces). Cascade: an orthographic box around a bounding sphere of the camera
// frustum slice (rotation-invariant size), snapped to whole texels so that shadows do not shimmer when the
// camera moves.
#include "scene/frame.wgsl"
#include "shading/shadows.wgsl"

@group(0) @binding(0) var<uniform> frame : Frame;
@group(0) @binding(1) var<storage, read> world_matrices : array<mat4x4f>;
@group(0) @binding(2) var<storage, read_write> views : array<ShadowView>;

// Right-handed look-at (glm::lookAtRH).
fn look_at(eye : vec3f, focus : vec3f, up_hint : vec3f) -> mat4x4f {
    let f = normalize(focus - eye);
    var up = up_hint;
    if (abs(dot(f, up)) > 0.99) {
        up = vec3f(1.0, 0.0, 0.0);
    }
    let s = normalize(cross(f, up));
    let u = cross(s, f);
    return mat4x4f(vec4f(s.x, u.x, -f.x, 0.0), vec4f(s.y, u.y, -f.y, 0.0), vec4f(s.z, u.z, -f.z, 0.0),
                   vec4f(-dot(s, eye), -dot(u, eye), dot(f, eye), 1.0));
}

// glm::perspectiveRH_ZO with aspect 1.
fn perspective(fov_y : f32, near : f32, far : f32) -> mat4x4f {
    let t = 1.0 / tan(fov_y * 0.5);
    return mat4x4f(vec4f(t, 0.0, 0.0, 0.0), vec4f(0.0, t, 0.0, 0.0), vec4f(0.0, 0.0, far / (near - far), -1.0),
                   vec4f(0.0, 0.0, -(far * near) / (far - near), 0.0));
}

// glm::orthoRH_ZO for a symmetric box.
fn orthographic(half_extent : f32, near : f32, far : f32) -> mat4x4f {
    let s = 1.0 / half_extent;
    return mat4x4f(vec4f(s, 0.0, 0.0, 0.0), vec4f(0.0, s, 0.0, 0.0), vec4f(0.0, 0.0, -1.0 / (far - near), 0.0),
                   vec4f(0.0, 0.0, -near / (far - near), 1.0));
}

@compute @workgroup_size(32)
fn main(@builtin(global_invocation_id) id : vec3u) {
    if (id.x >= arrayLength(&views)) {
        return;
    }
    var view = views[id.x];
    if (view.tile.z == 0.0) {
        return; // unused entry
    }
    let light_world = world_matrices[view.light_slot];
    let backward = normalize(light_world[2].xyz); // lights shine along -Z
    var view_projection : mat4x4f;
    if (view.kind == SHADOW_SPOT) {
        let eye = light_world[3].xyz;
        let range = view.params.x;
        let half_angle = acos(clamp(view.params.y, -1.0, 1.0));
        let fov = min(2.0 * half_angle + 0.05, 3.0);
        let near = max(range * 0.005, 0.02);
        view_projection = perspective(fov, near, range) * look_at(eye, eye - backward, vec3f(0.0, 1.0, 0.0));
        view.params.z = 2.0 * tan(fov * 0.5) * view.tile.w; // texel size at distance 1
    } else if (view.kind == SHADOW_POINT) {
        // Cube face: 90 degrees plus a margin so the PCF taps at face edges stay inside the tile.
        let eye = light_world[3].xyz;
        let range = view.params.x;
        let axis = cube_face_axis(u32(view.params.w));
        var up = vec3f(0.0, 1.0, 0.0);
        if (abs(axis.y) > 0.5) {
            up = vec3f(0.0, 0.0, 1.0);
        }
        let fov = 2.0 * atan(1.0 + 4.0 * view.tile.w);
        let near = max(range * 0.005, 0.02);
        view_projection = perspective(fov, near, range) * look_at(eye, eye + axis, up);
        view.params.z = 2.0 * tan(fov * 0.5) * view.tile.w;
    } else {
        // Bounding sphere of the camera frustum slice [split_near, split_far].
        let tx = frame.projection.x;
        let ty = frame.projection.y;
        let n = view.split_near;
        let f = view.split_far;
        // Centre on the view axis minimising the distance to the near and far corners.
        let k = tx * tx + ty * ty;
        let center_distance = min(f, 0.5 * (n + f) * (1.0 + k));
        let corner_near = vec3f(tx * n, ty * n, -n);
        let corner_far = vec3f(tx * f, ty * f, -f);
        let axis_point = vec3f(0.0, 0.0, -center_distance);
        let radius = max(length(corner_near - axis_point), length(corner_far - axis_point));
        let center = (frame.inverse_view * vec4f(axis_point, 1.0)).xyz;

        let texels = 1.0 / view.tile.w;
        let texel_world = 2.0 * radius / texels;
        // Light-space basis; snap the centre to whole texels along the light's x/y axes.
        let rotation = look_at(vec3f(0.0), -backward, vec3f(0.0, 1.0, 0.0));
        var light_center = (rotation * vec4f(center, 1.0)).xyz;
        light_center = vec3f(floor(light_center.xy / texel_world) * texel_world, light_center.z);
        let snapped = (transpose(mat3x3f(rotation[0].xyz, rotation[1].xyz, rotation[2].xyz)) * light_center);
        let caster_margin = 100.0; // casters between the light and the slice
        let eye = snapped + backward * (radius + caster_margin);
        view_projection = orthographic(radius, 0.0, 2.0 * radius + caster_margin) *
                          look_at(eye, snapped, vec3f(0.0, 1.0, 0.0));
        view.params.z = texel_world;
    }
    view.view_projection = view_projection;
    view.frustum = frustum_planes(view_projection);
    views[id.x] = view;
}
