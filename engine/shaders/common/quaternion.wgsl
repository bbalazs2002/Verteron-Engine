#pragma once
// Quaternion helpers. Quaternions are stored as vec4f(x, y, z, w).

fn quat_to_mat3(q : vec4f) -> mat3x3f {
    let x2 = q.x + q.x;
    let y2 = q.y + q.y;
    let z2 = q.z + q.z;
    let xx = q.x * x2;
    let yy = q.y * y2;
    let zz = q.z * z2;
    let xy = q.x * y2;
    let xz = q.x * z2;
    let yz = q.y * z2;
    let wx = q.w * x2;
    let wy = q.w * y2;
    let wz = q.w * z2;
    return mat3x3f(
        vec3f(1.0 - (yy + zz), xy + wz, xz - wy),
        vec3f(xy - wz, 1.0 - (xx + zz), yz + wx),
        vec3f(xz + wy, yz - wx, 1.0 - (xx + yy)));
}

// Translation * rotation * scale as a column-major matrix.
fn compose_trs(position : vec3f, rotation : vec4f, scale : vec3f) -> mat4x4f {
    let r = quat_to_mat3(rotation);
    return mat4x4f(
        vec4f(r[0] * scale.x, 0.0),
        vec4f(r[1] * scale.y, 0.0),
        vec4f(r[2] * scale.z, 0.0),
        vec4f(position, 1.0));
}
