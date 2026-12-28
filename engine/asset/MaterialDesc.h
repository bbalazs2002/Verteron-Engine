#pragma once

// Shading-model independent description of an imported material. The first shading model is a
// simplified Blinn-Phong; the descriptor is versioned so microfacet / PBR parameters can be added.

#include <string>

#include <glm/glm.hpp>

#include "core/Base.h"

namespace vt {

// How a height map shapes the surface (Architecture 7.6). LinearSearch: fixed steps plus a binary
// refinement, needs only the height; ConeStep: cone step mapping, needs the cone map (faster, exact).
enum class ReliefMode : u32 { None = 0, LinearSearch = 1, ConeStep = 2 };

struct MaterialDesc {
    static constexpr u32 kVersion = 3;

    std::string name;

    // Blinn-Phong parameters (MTL: Ka, Kd, Ks, Ns, Ke, d).
    glm::vec3 ambient{0.0f};
    glm::vec3 diffuse{0.8f};
    glm::vec3 specular{0.0f};
    glm::vec3 emission{0.0f};
    f32 shininess = 32.0f;
    f32 opacity = 1.0f;

    // Texture paths relative to the source file (empty = none).
    std::string diffuseMap;   // map_Kd
    std::string specularMap;  // map_Ks
    std::string shininessMap; // map_Ns
    std::string normalMap;    // norm (or map_Bump / bump)
    std::string heightMap;    // disp: relief mapping (cone step mapping)
    std::string emissionMap;  // map_Ke
    // Relief from heightMap: method, depth of the relief in uv units, and uv tiling.
    ReliefMode reliefMode = ReliefMode::ConeStep;
    f32 reliefScale = 0.05f;
    f32 uvScale = 1.0f;
};

} // namespace vt
