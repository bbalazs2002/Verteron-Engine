#pragma once

// The engine shader library (engine/shaders/**.wgsl), compiled into the binary at build time under the
// logical root "engine/" (engine/shaders/scene/x.wgsl -> "engine/scene/x.wgsl").

#include <span>
#include <string_view>

#include "shader/ShaderPreprocessor.h"

namespace vt {

struct EmbeddedShaderFile {
    std::string_view path;
    std::string_view text;
};

std::span<const EmbeddedShaderFile> EngineShaderFiles();

// Serves "engine/..." from the embedded library and forwards "project/..." to an optional provider
// (the project's shader folder; none in the plain runtime).
class EngineShaderSource final : public IShaderSourceProvider {
public:
    explicit EngineShaderSource(IShaderSourceProvider* project = nullptr) : m_project(project) {}

    std::optional<std::string> Read(std::string_view path) override {
        if (path.starts_with("engine/")) {
            for (const EmbeddedShaderFile& file : EngineShaderFiles()) {
                if (file.path == path) {
                    return std::string(file.text);
                }
            }
            return std::nullopt;
        }
        return m_project != nullptr ? m_project->Read(path) : std::nullopt;
    }

private:
    IShaderSourceProvider* m_project;
};

} // namespace vt
