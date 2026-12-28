// Hierarchical depth (Hi-Z) pyramid for occlusion culling: every texel holds the farthest depth of the
// pixels it covers. Level 0 has the size of the depth buffer; level L has max(1, floor(size(L-1) / 2))
// texels per axis, and a texel covers texels 2x, 2x+1 of the level below plus 2x+2 when that level's size is
// odd and x is the last texel, so pixel p always lies under texel min(p >> L, size(L) - 1).

@group(0) @binding(0) var depth_source : texture_depth_2d;
@group(0) @binding(1) var level_source : texture_2d<f32>;
@group(0) @binding(2) var level_target : texture_storage_2d<r32float, write>;

@compute @workgroup_size(8, 8)
fn copy_depth(@builtin(global_invocation_id) id : vec3u) {
    let size = textureDimensions(level_target);
    if (id.x >= size.x || id.y >= size.y) {
        return;
    }
    textureStore(level_target, vec2i(id.xy), vec4f(textureLoad(depth_source, vec2i(id.xy), 0), 0.0, 0.0, 0.0));
}

@compute @workgroup_size(8, 8)
fn downsample(@builtin(global_invocation_id) id : vec3u) {
    let size = textureDimensions(level_target);
    if (id.x >= size.x || id.y >= size.y) {
        return;
    }
    let source_size = vec2i(textureDimensions(level_source));
    let base = vec2i(id.xy) * 2;
    var last_texel = base + vec2i(1);
    // The last texel of an axis also covers the odd row/column left over by the floor division.
    if (id.x == size.x - 1u && (source_size.x & 1) == 1) {
        last_texel.x = last_texel.x + 1;
    }
    if (id.y == size.y - 1u && (source_size.y & 1) == 1) {
        last_texel.y = last_texel.y + 1;
    }
    last_texel = min(last_texel, source_size - vec2i(1));
    var farthest = 0.0;
    for (var y = base.y; y <= last_texel.y; y = y + 1) {
        for (var x = base.x; x <= last_texel.x; x = x + 1) {
            farthest = max(farthest, textureLoad(level_source, vec2i(x, y), 0).r);
        }
    }
    textureStore(level_target, vec2i(id.xy), vec4f(farthest, 0.0, 0.0, 0.0));
}
