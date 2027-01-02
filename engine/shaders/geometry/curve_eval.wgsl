// Samples a curve (GpuGeometry): `samples` points evenly spaced in the parameter, written as vec4f
// (xyz, 1) for the line pass and sweeps. Control points are weighted homogeneous (w*x, w*y, w*z, w).

struct CurveParams {
    degree : u32,
    count : u32,   // control points (after the periodic extension)
    samples : u32,
    _pad0 : u32,
    start : f32,
    end : f32,
    _pad1 : f32,
    _pad2 : f32,
}

@group(0) @binding(0) var<uniform> params : CurveParams;
@group(0) @binding(1) var<storage, read> nurbs_knots : array<f32>;
@group(0) @binding(2) var<storage, read> nurbs_points : array<vec4f>;
@group(0) @binding(3) var<storage, read_write> curve_samples : array<vec4f>;

#include "geometry/nurbs.wgsl"

@compute @workgroup_size(64)
fn sample_curve(@builtin(global_invocation_id) id : vec3u) {
    if (id.x >= params.samples) {
        return;
    }
    let f = f32(id.x) / f32(max(params.samples - 1u, 1u));
    let t = mix(params.start, params.end, f);
    let degree = nurbs_safe_degree(params.degree);
    let span = nurbs_find_span(params.count, degree, t, 0u);
    let n = nurbs_basis(span, t, degree, 0u);
    var a = vec4f(0.0);
    for (var j = 0u; j <= degree; j = j + 1u) {
        a = a + n[j] * nurbs_points[span - degree + j];
    }
    curve_samples[id.x] = vec4f(a.xyz / a.w, 1.0);
}
