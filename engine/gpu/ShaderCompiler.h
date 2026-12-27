#pragma once

// Builds WebGPU shader modules from preprocessed WGSL. Preprocessor diagnostics and the browser's WGSL
// compiler messages are logged with the original file and line (via the preprocessor's source map).

#include <memory>
#include <string>
#include <vector>

#include <webgpu/webgpu_cpp.h>

#include "shader/ShaderPreprocessor.h"

namespace vt {

class ShaderCompiler {
public:
    ShaderCompiler(wgpu::Device device, IShaderSourceProvider& sources);

    // Returns a null module if preprocessing failed (the errors are logged). WGSL compile errors are
    // reported asynchronously; the module is then invalid and pipelines using it fail validation.
    wgpu::ShaderModule Compile(std::string_view path, const std::vector<ShaderDefine>& defines = {});

private:
    wgpu::Device m_device;
    ShaderPreprocessor m_preprocessor;
};

} // namespace vt
