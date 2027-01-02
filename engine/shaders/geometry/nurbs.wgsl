#pragma once
// B-spline basis evaluation in f32 (The NURBS Book A2.1, A2.2), mirroring engine/geometry/curves/Nurbs.cpp.
// First derivatives come from the basis of degree - 1 at the same span:
//   N'(k, p) = p * (N(k, p - 1) / (U[k + p] - U[k]) - N(k + 1, p - 1) / (U[k + p + 1] - U[k + 1])).
// The includer declares `nurbs_knots : array<f32>` (one or more knot vectors, addressed by an offset).

const NURBS_MAX_DEGREE : u32 = 15u;

struct NurbsBasis {
    n : array<f32, 16>, // N(span - degree + j)
    d : array<f32, 16>, // their first derivatives
}

fn nurbs_knot(offset : u32, i : u32) -> f32 {
    return nurbs_knots[offset + i];
}

// The degree the arrays below can hold (GpuGeometry refuses higher ones; this keeps every loop bounded anyway).
fn nurbs_safe_degree(degree : u32) -> u32 {
    return min(degree, NURBS_MAX_DEGREE);
}

// The span i with U[i] <= t < U[i + 1], clamped to [degree, count - 1].
fn nurbs_find_span(count : u32, degree : u32, t : f32, offset : u32) -> u32 {
    if (count <= degree) {
        return degree; // not a valid curve (GpuGeometry refuses it): no wrap-around of count - 1
    }
    let last = count - 1u;
    if (t >= nurbs_knot(offset, last + 1u)) {
        return last;
    }
    var low = degree;
    var high = last + 1u;
    if (t <= nurbs_knot(offset, degree)) {
        var span = degree;
        loop {
            if (span >= last || nurbs_knot(offset, span + 1u) > t) {
                break;
            }
            span = span + 1u;
        }
        return span;
    }
    var mid = (low + high) / 2u;
    for (var iteration = 0u; iteration < 32u; iteration = iteration + 1u) {
        if (t < nurbs_knot(offset, mid)) {
            high = mid;
        } else if (t >= nurbs_knot(offset, mid + 1u)) {
            low = mid;
        } else {
            break;
        }
        mid = (low + high) / 2u;
    }
    return mid;
}

// The degree + 1 non-zero basis functions at t.
fn nurbs_basis(span : u32, t : f32, degree : u32, offset : u32) -> array<f32, 16> {
    var n : array<f32, 16>;
    var left : array<f32, 16>;
    var right : array<f32, 16>;
    n[0] = 1.0;
    for (var j = 1u; j <= degree; j = j + 1u) {
        left[j] = t - nurbs_knot(offset, span + 1u - j);
        right[j] = nurbs_knot(offset, span + j) - t;
        var saved = 0.0;
        for (var r = 0u; r < j; r = r + 1u) {
            let denominator = right[r + 1u] + left[j - r];
            var temp = 0.0;
            if (denominator != 0.0) {
                temp = n[r] / denominator;
            }
            n[r] = saved + right[r + 1u] * temp;
            saved = left[j - r] * temp;
        }
        n[j] = saved;
    }
    return n;
}

fn nurbs_basis_derivatives(span : u32, t : f32, degree : u32, offset : u32) -> NurbsBasis {
    var result : NurbsBasis;
    result.n = nurbs_basis(span, t, degree, offset);
    if (degree == 0u) {
        return result;
    }
    let lower = nurbs_basis(span, t, degree - 1u, offset); // N(span - degree + 1 + r, degree - 1)
    let p = f32(degree);
    for (var j = 0u; j <= degree; j = j + 1u) {
        let k = span - degree + j;
        var a = 0.0;
        var b = 0.0;
        if (j >= 1u) {
            let denominator = nurbs_knot(offset, k + degree) - nurbs_knot(offset, k);
            if (denominator != 0.0) {
                a = lower[j - 1u] / denominator;
            }
        }
        if (j < degree) {
            let denominator = nurbs_knot(offset, k + degree + 1u) - nurbs_knot(offset, k + 1u);
            if (denominator != 0.0) {
                b = lower[j] / denominator;
            }
        }
        result.d[j] = p * (a - b);
    }
    return result;
}
