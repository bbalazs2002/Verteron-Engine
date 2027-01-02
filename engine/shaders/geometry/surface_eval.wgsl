// Evaluates a surface (GpuGeometry) on a resolution.x x resolution.y grid straight into its range of the
// mesh pool's vertex buffer (PackedVertex: position, normal, uv = 8 floats). The normal is
// normalize(cross(dv, du)) like engine/geometry/curves/Nurbs.cpp; where it degenerates (a pole) the normal of
// a point slightly towards the middle of the domain is used.

struct SurfaceParams {
    degree : vec2u,
    count : vec2u,      // control points per direction (after periodic extension)
    resolution : vec2u,
    knot_offset_v : u32, // the v knots follow the u knots in nurbs_knots
    first_vertex : u32,  // in PackedVertex units
    start : vec2f,
    end : vec2f,
}

@group(0) @binding(0) var<uniform> params : SurfaceParams;
@group(0) @binding(1) var<storage, read> nurbs_knots : array<f32>;
@group(0) @binding(2) var<storage, read> nurbs_points : array<vec4f>;
@group(0) @binding(3) var<storage, read_write> vertices : array<f32>;

#include "geometry/nurbs.wgsl"

struct SurfacePoint {
    position : vec3f,
    du : vec3f,
    dv : vec3f,
}

fn evaluate(u : f32, v : f32) -> SurfacePoint {
    let pu = nurbs_safe_degree(params.degree.x);
    let pv = nurbs_safe_degree(params.degree.y);
    let span_u = nurbs_find_span(params.count.x, pu, u, 0u);
    let span_v = nurbs_find_span(params.count.y, pv, v, params.knot_offset_v);
    let bu = nurbs_basis_derivatives(span_u, u, pu, 0u);
    let bv = nurbs_basis_derivatives(span_v, v, pv, params.knot_offset_v);
    var a = vec4f(0.0);
    var au = vec4f(0.0);
    var av = vec4f(0.0);
    for (var l = 0u; l <= pv; l = l + 1u) {
        var row = vec4f(0.0);
        var row_u = vec4f(0.0);
        let base = (span_v - pv + l) * params.count.x + (span_u - pu);
        for (var k = 0u; k <= pu; k = k + 1u) {
            let point = nurbs_points[base + k];
            row = row + bu.n[k] * point;
            row_u = row_u + bu.d[k] * point;
        }
        a = a + bv.n[l] * row;
        au = au + bv.n[l] * row_u;
        av = av + bv.d[l] * row;
    }
    var result : SurfacePoint;
    result.position = a.xyz / a.w;
    result.du = (au.xyz - au.w * result.position) / a.w;
    result.dv = (av.xyz - av.w * result.position) / a.w;
    return result;
}

@compute @workgroup_size(8, 8)
fn evaluate_surface(@builtin(global_invocation_id) id : vec3u) {
    if (id.x >= params.resolution.x || id.y >= params.resolution.y) {
        return;
    }
    let f = vec2f(id.xy) / vec2f(max(params.resolution - vec2u(1u), vec2u(1u)));
    let uv = mix(params.start, params.end, f);
    let point = evaluate(uv.x, uv.y);
    var normal = cross(point.dv, point.du);
    let scale = length(point.du) * length(point.dv);
    if (!(length(normal) > 1e-6 * scale) || scale == 0.0) {
        let centre = 0.5 * (params.start + params.end);
        let inner = evaluate(mix(uv.x, centre.x, 0.01), mix(uv.y, centre.y, 0.01));
        normal = cross(inner.dv, inner.du);
    }
    if (length(normal) > 0.0) {
        normal = normalize(normal);
    } else {
        normal = vec3f(0.0, 1.0, 0.0);
    }
    let base = (params.first_vertex + id.y * params.resolution.x + id.x) * 8u;
    vertices[base + 0u] = point.position.x;
    vertices[base + 1u] = point.position.y;
    vertices[base + 2u] = point.position.z;
    vertices[base + 3u] = normal.x;
    vertices[base + 4u] = normal.y;
    vertices[base + 5u] = normal.z;
    vertices[base + 6u] = f.x;
    vertices[base + 7u] = f.y;
}
