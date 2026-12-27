#pragma once

// WGSL preprocessor (Architecture 9). WGSL has no preprocessor of its own; this one gives engine and user
// shaders includes, conditional compilation and permutations, and keeps a source map so that compiler
// messages point at the original file and line.
//
// Directives: #include <engine/...> | "path", #define NAME [value], #undef, #if, #ifdef, #ifndef, #elif,
// #else, #endif, #pragma once, #pragma permutation NAME v1 v2 ..., #error, #warning.
// Object-like macros only (WGSL has functions and override constants for the rest).
//
// Logical paths: every file lives in a namespace root, "engine/..." (the engine shader library,
// read-only) or "project/..." (the project's shaders/ folder). Include resolution:
//   <engine/x.wgsl>   -> "engine/x.wgsl"
//   "./x", "../x"     -> relative to the including file
//   "dir/x.wgsl"      -> relative to the including file's namespace root
// A path may never leave its namespace root.

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/Base.h"

namespace vt {

class IShaderSourceProvider {
public:
    virtual ~IShaderSourceProvider() = default;
    // `path` is a normalized logical path ("engine/..." or "project/...").
    virtual std::optional<std::string> Read(std::string_view path) = 0;
};

enum class DiagnosticSeverity : u8 { Warning, Error };

struct ShaderDiagnostic {
    DiagnosticSeverity severity = DiagnosticSeverity::Error;
    std::string file;
    u32 line = 0; // 1-based; 0 if not tied to a line
    std::string message;
};

struct ShaderPermutation {
    std::string name;
    std::vector<std::string> values;
};

struct SourceLocation {
    u32 file = 0; // index into PreprocessedShader::files
    u32 line = 0; // 1-based
};

struct PreprocessedShader {
    bool ok = false;
    std::string code;
    std::vector<std::string> files;          // every file that contributed (for hot-reload dependencies)
    std::vector<SourceLocation> lineMap;     // per output line (index = output line - 1)
    std::vector<ShaderDiagnostic> diagnostics;
    std::vector<ShaderPermutation> permutations;

    // Maps a 1-based line of `code` back to its source; nullopt if out of range.
    std::optional<std::pair<std::string_view, u32>> MapLine(u32 outputLine) const;
};

struct ShaderDefine {
    std::string name;
    std::string value = "1";
};

class ShaderPreprocessor {
public:
    explicit ShaderPreprocessor(IShaderSourceProvider& sources) : m_sources(sources) {}

    PreprocessedShader Preprocess(std::string_view entryPath, const std::vector<ShaderDefine>& defines = {});

    // Normalizes `path` (resolves "." and ".."); returns nullopt if it escapes its namespace root or the
    // root is not "engine" or "project".
    static std::optional<std::string> NormalizePath(std::string_view path);
    // Resolves an include target as written (`target`, without quotes/brackets) from `includingFile`.
    static std::optional<std::string> ResolveInclude(std::string_view includingFile, std::string_view target,
                                                     bool angleBrackets);

private:
    struct Conditional {
        bool parentActive;  // the enclosing region is active
        bool active;        // this branch is active
        bool anyTaken;      // a branch of this #if chain was already taken
        bool sawElse;
        u32 line;
    };

    void ProcessFile(const std::string& path, u32 depth, PreprocessedShader& out);
    bool EvaluateCondition(std::string_view expression, const std::string& file, u32 line, PreprocessedShader& out);
    // Expands object-like macros outside comments; `blockDepth` carries WGSL's nestable block comments
    // across lines.
    std::string ExpandLine(std::string_view text, u32& blockDepth) const;
    std::string ExpandText(std::string_view text, u32 depth) const;
    void Report(PreprocessedShader& out, DiagnosticSeverity severity, const std::string& file, u32 line,
                std::string message);
    u32 FileIndex(const std::string& path, PreprocessedShader& out);

    IShaderSourceProvider& m_sources;
    std::unordered_map<std::string, std::string> m_macros;
    std::unordered_set<std::string> m_pragmaOnce;
    std::vector<std::string> m_includeStack;
};

} // namespace vt
