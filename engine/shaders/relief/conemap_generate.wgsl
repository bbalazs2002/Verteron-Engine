// Cone map generation (port of the thesis' Comp_Conemap.comp; CPU reference: engine/render/Conemap.cpp).
// Input: heights (r32float, 0..1). Output layer: r = height, g = cone tangent (rounded down slightly so
// the 16-bit float storage never widens a cone).

struct Params {
    width : u32,
    height : u32,
    conservative : u32,
    max_tangent : f32,
    wrap : u32,        // 1: tileable map, neighbours wrap around the edges
    max_height : f32,  // the tallest texel of the map (early-exit bound)
}

// At most this many rings around a texel (its own bound, whatever the parameters; layers are 256 texels).
const CONEMAP_MAX_RINGS : i32 = 2048;

@group(0) @binding(0) var<uniform> params : Params;
@group(0) @binding(1) var heights : texture_2d<f32>;
@group(0) @binding(2) var output : texture_storage_2d<rgba16float, write>;

fn height_at(p : vec2i) -> f32 {
    return textureLoad(heights, p, 0).r;
}

@compute @workgroup_size(8, 8)
fn main(@builtin(global_invocation_id) id : vec3u) {
    let w = i32(params.width);
    let h = i32(params.height);
    if (i32(id.x) >= w || i32(id.y) >= h) {
        return;
    }
    let x = i32(id.x);
    let y = i32(id.y);
    let fx = height_at(vec2i(x, y));
    var min_tan = params.max_tangent;
    if (w >= 2 && h >= 2) {
        let scale = vec2f(1.0 / f32(w - 1), 1.0 / f32(h - 1));
        var half_diagonal = 0.0;
        if (params.conservative != 0u) {
            half_diagonal = sqrt(2.0) / (2.0 * f32(max(w - 1, h - 1)));
        }
        let rings = min(max(w, h), CONEMAP_MAX_RINGS);
        for (var r = 1; r < rings; r = r + 1) {
            let ring_distance = max(0.0, f32(r) * min(scale.x, scale.y) - half_diagonal);
            if (fx >= params.max_height || ring_distance / (params.max_height - fx) > min_tan) {
                break;
            }
            var any = false;
            for (var j = -r; j <= r; j = j + 1) {
                var candidates = array<vec2i, 4>(vec2i(x - r, y + j), vec2i(x + r, y + j), vec2i(x + j, y - r),
                                                 vec2i(x + j, y + r));
                var count = 4;
                if (j == -r || j == r) {
                    count = 2; // corners are covered by the vertical edges
                }
                for (var c = 0; c < count; c = c + 1) {
                    var n = candidates[c];
                    let offset = n - vec2i(x, y); // the distance never wraps
                    if (params.wrap != 0u) {
                        n = ((n % vec2i(w, h)) + vec2i(w, h)) % vec2i(w, h);
                    } else if (n.x < 0 || n.x >= w || n.y < 0 || n.y >= h) {
                        continue;
                    }
                    any = true;
                    let fy = height_at(n);
                    if (fy > fx) {
                        let d = vec2f(offset) * scale;
                        let distance = max(0.0, length(d) - half_diagonal);
                        min_tan = min(min_tan, distance / (fy - fx));
                    }
                }
            }
            if (!any) {
                break;
            }
        }
    }
    textureStore(output, vec2i(x, y), vec4f(fx, min_tan * 0.999, 0.0, 1.0));
}
