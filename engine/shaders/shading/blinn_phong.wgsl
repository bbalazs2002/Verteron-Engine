#pragma once
// Blinn-Phong shading model (IShadingModel "BLINN_PHONG").
#include "shading/lighting.wgsl"

fn shade_light(surface : Surface, light : LightSample) -> vec3f {
    let n_dot_l = dot(surface.normal, light.direction);
    if (n_dot_l <= 0.0) {
        return vec3f(0.0);
    }
    let half_vector = normalize(light.direction + surface.view);
    let specular = pow(max(dot(surface.normal, half_vector), 0.0), surface.material.specular.w);
    return light.radiance * n_dot_l * (surface.material.diffuse.rgb + surface.material.specular.rgb * specular);
}

fn shade_ambient(surface : Surface, ambient : vec3f) -> vec3f {
    return (surface.material.diffuse.rgb + surface.material.ambient.rgb) * ambient;
}
