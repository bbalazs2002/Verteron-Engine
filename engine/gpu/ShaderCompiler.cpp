#include "gpu/ShaderCompiler.h"

#include "core/Log.h"

namespace vt {

namespace {
std::string_view ToStringView(wgpu::StringView text) {
    return text.data == nullptr ? std::string_view() : std::string_view(text.data, text.length);
}
} // namespace

ShaderCompiler::ShaderCompiler(wgpu::Device device, IShaderSourceProvider& sources)
    : m_device(std::move(device)), m_preprocessor(sources) {}

wgpu::ShaderModule ShaderCompiler::Compile(std::string_view path, const std::vector<ShaderDefine>& defines) {
    auto shader = std::make_shared<PreprocessedShader>(m_preprocessor.Preprocess(path, defines));
    for (const ShaderDiagnostic& d : shader->diagnostics) {
        if (d.severity == DiagnosticSeverity::Error) {
            VT_LOG_ERROR("shader {}:{}: {}", d.file, d.line, d.message);
        } else {
            VT_LOG_WARN("shader {}:{}: {}", d.file, d.line, d.message);
        }
    }
    if (!shader->ok) {
        return nullptr;
    }

    const std::string label(path);
    wgpu::ShaderSourceWGSL source;
    source.code = shader->code.c_str();
    wgpu::ShaderModuleDescriptor descriptor;
    descriptor.nextInChain = &source;
    descriptor.label = label.c_str();
    wgpu::ShaderModule module = m_device.CreateShaderModule(&descriptor);

    // The callback keeps the source map alive until the messages arrive.
    module.GetCompilationInfo(
        wgpu::CallbackMode::AllowSpontaneous,
        [shader, label](wgpu::CompilationInfoRequestStatus status, const wgpu::CompilationInfo* info) {
            if (status != wgpu::CompilationInfoRequestStatus::Success || info == nullptr) {
                return;
            }
            for (usize i = 0; i < info->messageCount; ++i) {
                const wgpu::CompilationMessage& message = info->messages[i];
                std::string location = label + ":" + std::to_string(message.lineNum);
                if (const auto mapped = shader->MapLine(static_cast<u32>(message.lineNum))) {
                    location = std::string(mapped->first) + ":" + std::to_string(mapped->second);
                }
                const std::string_view text = ToStringView(message.message);
                switch (message.type) {
                case wgpu::CompilationMessageType::Error:
                    VT_LOG_ERROR("WGSL {}:{}: {}", location, message.linePos, text);
                    break;
                case wgpu::CompilationMessageType::Warning:
                    VT_LOG_WARN("WGSL {}:{}: {}", location, message.linePos, text);
                    break;
                default:
                    VT_LOG_INFO("WGSL {}:{}: {}", location, message.linePos, text);
                    break;
                }
            }
        });
    return module;
}

} // namespace vt
