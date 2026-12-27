#pragma once

// Shading model strategy (Architecture: replaceable shading). A model is a WGSL file that provides
// `shade_light` and `shade_ambient` (see engine/shaders/shading/blinn_phong.wgsl), selected in
// engine/shaders/shading/forward.wgsl through the SHADING_MODEL permutation. Adding a model (e.g. PBR)
// means a new WGSL file, a branch in forward.wgsl and a class here.

#include <string_view>

namespace vt {

class IShadingModel {
public:
    virtual ~IShadingModel() = default;
    virtual std::string_view Name() const = 0;
    // Value of the SHADING_MODEL permutation.
    virtual std::string_view PermutationValue() const = 0;
};

class BlinnPhongShadingModel final : public IShadingModel {
public:
    std::string_view Name() const override { return "Blinn-Phong"; }
    std::string_view PermutationValue() const override { return "BLINN_PHONG"; }
};

} // namespace vt
