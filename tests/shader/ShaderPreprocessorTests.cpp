#include <gtest/gtest.h>

#include <map>
#include <string>

#include "shader/ShaderPreprocessor.h"

namespace vt {
namespace {

class MapSources final : public IShaderSourceProvider {
public:
    std::optional<std::string> Read(std::string_view path) override {
        const auto it = files.find(std::string(path));
        if (it == files.end()) {
            return std::nullopt;
        }
        return it->second;
    }
    std::map<std::string, std::string> files;
};

class ShaderPreprocessorTest : public ::testing::Test {
protected:
    MapSources sources;
    ShaderPreprocessor preprocessor{sources};

    PreprocessedShader Run(const std::string& source, const std::vector<ShaderDefine>& defines = {}) {
        sources.files["project/main.wgsl"] = source;
        return preprocessor.Preprocess("project/main.wgsl", defines);
    }
    static std::string Errors(const PreprocessedShader& result) {
        std::string text;
        for (const auto& d : result.diagnostics) {
            text += d.file + ":" + std::to_string(d.line) + ": " + d.message + "\n";
        }
        return text;
    }
};

TEST_F(ShaderPreprocessorTest, ResolvesIncludePaths) {
    using P = ShaderPreprocessor;
    EXPECT_EQ(P::ResolveInclude("project/materials/rock.wgsl", "engine/shading/blinn_phong.wgsl", true),
              "engine/shading/blinn_phong.wgsl");
    EXPECT_EQ(P::ResolveInclude("project/materials/rock.wgsl", "common/noise.wgsl", false), "project/common/noise.wgsl");
    EXPECT_EQ(P::ResolveInclude("project/materials/water/water.wgsl", "../rock.wgsl", false),
              "project/materials/rock.wgsl");
    EXPECT_EQ(P::ResolveInclude("project/a/b.wgsl", "./c/d.wgsl", false), "project/a/c/d.wgsl");
    EXPECT_EQ(P::ResolveInclude("engine/shading/x.wgsl", "common/math.wgsl", false), "engine/common/math.wgsl");
    // Never outside the namespace root, never into another one by brackets.
    EXPECT_FALSE(P::ResolveInclude("project/a.wgsl", "../engine/x.wgsl", false));
    EXPECT_FALSE(P::ResolveInclude("project/a/b.wgsl", "../../x.wgsl", false));
    EXPECT_FALSE(P::ResolveInclude("project/a.wgsl", "project/x.wgsl", true));
    EXPECT_FALSE(P::ResolveInclude("project/a.wgsl", "/etc/passwd", false));
    EXPECT_FALSE(P::ResolveInclude("project/a.wgsl", "c:\\x.wgsl", false));
}

TEST_F(ShaderPreprocessorTest, IncludesAndMapsLines) {
    sources.files["engine/common/math.wgsl"] = "#pragma once\nconst PI = 3.14159;\n";
    sources.files["project/common/noise.wgsl"] =
        "#ifndef NOISE_WGSL\n#define NOISE_WGSL\n#include <engine/common/math.wgsl>\nfn noise() -> f32 { return PI; }\n#endif\n";
    const PreprocessedShader result = Run("#include \"common/noise.wgsl\"\n#include \"common/noise.wgsl\"\n"
                                          "#include <engine/common/math.wgsl>\nfn main() {}\n");
    ASSERT_TRUE(result.ok) << Errors(result);
    EXPECT_EQ(result.code, "const PI = 3.14159;\nfn noise() -> f32 { return PI; }\nfn main() {}\n");
    ASSERT_EQ(result.files.size(), 3u);
    const auto line2 = result.MapLine(2);
    ASSERT_TRUE(line2);
    EXPECT_EQ(line2->first, "project/common/noise.wgsl");
    EXPECT_EQ(line2->second, 4u);
    EXPECT_EQ(result.MapLine(3)->first, "project/main.wgsl");
    EXPECT_EQ(result.MapLine(3)->second, 4u);
    EXPECT_FALSE(result.MapLine(4));
}

TEST_F(ShaderPreprocessorTest, EvaluatesConditionals) {
    const std::string source = "#if defined(SHADOWS) && QUALITY >= 2\nhigh\n#elif QUALITY == 1 || !defined QUALITY\n"
                               "low\n#else\nnone\n#endif\n#ifdef SHADOWS\nshadows\n#endif\n"
                               "#if (1 << 3) == 8 && 7 % 4 == 3 && -2 < 0 && (0 ? 0 : 5) == 5 && (6 & 3) == 2\nmath\n#endif\n";
    EXPECT_EQ(Run(source, {{"SHADOWS", "1"}, {"QUALITY", "2"}}).code, "high\nshadows\nmath\n");
    EXPECT_EQ(Run(source, {{"QUALITY", "1"}}).code, "low\nmath\n");
    EXPECT_EQ(Run(source).code, "low\nmath\n");
    EXPECT_EQ(Run(source, {{"QUALITY", "0"}}).code, "none\nmath\n");
}

TEST_F(ShaderPreprocessorTest, NestedConditionalsInsideInactiveRegionsStayInactive) {
    const std::string source = "#if 0\n#if 1\nA\n#else\nB\n#endif\n#elif 1\nC\n#endif\n";
    const PreprocessedShader result = Run(source);
    ASSERT_TRUE(result.ok) << Errors(result);
    EXPECT_EQ(result.code, "C\n");
}

TEST_F(ShaderPreprocessorTest, ExpandsObjectMacrosOutsideComments) {
    const PreprocessedShader result =
        Run("#define SIZE 64\n#define HALF (SIZE / 2)\n@workgroup_size(SIZE) // SIZE stays\n"
            "/* SIZE\n   SIZE */ let x = HALF; let SIZEX = 1;\n");
    ASSERT_TRUE(result.ok) << Errors(result);
    EXPECT_EQ(result.code, "@workgroup_size(64) // SIZE stays\n/* SIZE\n   SIZE */ let x = (64 / 2); let SIZEX = 1;\n");
}

TEST_F(ShaderPreprocessorTest, DirectivesInsideBlockCommentsAreIgnored) {
    const PreprocessedShader result = Run("/* outer /* nested */\n#error not a directive\n*/\nfn f() {}\n");
    ASSERT_TRUE(result.ok) << Errors(result);
}

TEST_F(ShaderPreprocessorTest, PermutationsDeclareDefaults) {
    const std::string source = "#pragma permutation SHADING_MODEL BLINN_PHONG GGX\n"
                               "#define BLINN_PHONG 0\n#define GGX 1\n#if SHADING_MODEL == GGX\nggx\n#else\nblinn\n#endif\n";
    PreprocessedShader result = Run(source);
    ASSERT_TRUE(result.ok) << Errors(result);
    EXPECT_EQ(result.code, "blinn\n");
    ASSERT_EQ(result.permutations.size(), 1u);
    EXPECT_EQ(result.permutations[0].values.size(), 2u);
    EXPECT_EQ(Run(source, {{"SHADING_MODEL", "GGX"}}).code, "ggx\n");
    result = Run(source, {{"SHADING_MODEL", "PBR"}});
    ASSERT_EQ(result.diagnostics.size(), 1u);
    EXPECT_EQ(result.diagnostics[0].severity, DiagnosticSeverity::Warning);
}

TEST_F(ShaderPreprocessorTest, ReportsErrorsWithLocations) {
    struct Case {
        const char* source;
        const char* expected;
        u32 line;
    };
    const Case cases[] = {
        {"a\n#include \"missing.wgsl\"\n", "cannot open", 2},
        {"#if\n#endif\n", "expects an expression", 1},
        {"#if 1 +\n#endif\n", "unexpected end", 1},
        {"#if 1 / 0\n#endif\n", "division by zero", 1},
        {"a\n#endif\n", "without #if", 2},
        {"#if 1\n#else\n#else\n#endif\n", "after #else", 3},
        {"#ifdef X\n", "unterminated", 1},
        {"#define MAX(a, b) a\n", "function-like", 1},
        {"#frobnicate\n", "unknown directive", 1},
        {"#error custom message\n", "custom message", 1},
        {"#include <project/x.wgsl>\n", "invalid include path", 1},
        {"#define A B\n#define B A\n#if A\n#endif\n", "too deep", 3},
    };
    for (const Case& c : cases) {
        const PreprocessedShader result = Run(c.source);
        EXPECT_FALSE(result.ok) << c.source;
        ASSERT_FALSE(result.diagnostics.empty()) << c.source;
        EXPECT_NE(result.diagnostics[0].message.find(c.expected), std::string::npos)
            << c.source << " -> " << result.diagnostics[0].message;
        EXPECT_EQ(result.diagnostics[0].line, c.line) << c.source;
    }
}

TEST_F(ShaderPreprocessorTest, DetectsCircularIncludes) {
    sources.files["project/a.wgsl"] = "#include \"b.wgsl\"\n";
    sources.files["project/b.wgsl"] = "#include \"a.wgsl\"\n";
    const PreprocessedShader result = preprocessor.Preprocess("project/a.wgsl");
    EXPECT_FALSE(result.ok);
    EXPECT_NE(Errors(result).find("circular include"), std::string::npos) << Errors(result);
}

TEST_F(ShaderPreprocessorTest, WarningsDoNotFail) {
    const PreprocessedShader result = Run("#warning heads up\n#pragma unknown_thing\nfn f() {}\n");
    EXPECT_TRUE(result.ok);
    EXPECT_EQ(result.diagnostics.size(), 2u);
}

} // namespace
} // namespace vt

#include "shader/EmbeddedShaders.h"

namespace vt {
namespace {

// Every file of the engine shader library preprocesses cleanly (includes resolve, no #error).
TEST(EngineShaderLibrary, AllFilesPreprocess) {
    EngineShaderSource sources;
    ShaderPreprocessor preprocessor(sources);
    ASSERT_FALSE(EngineShaderFiles().empty());
    for (const EmbeddedShaderFile& file : EngineShaderFiles()) {
        const PreprocessedShader result = preprocessor.Preprocess(file.path);
        EXPECT_TRUE(result.ok) << file.path;
        EXPECT_TRUE(result.diagnostics.empty()) << file.path << ": " << result.diagnostics.front().message;
        EXPECT_EQ(result.code.find('#'), std::string::npos) << file.path; // no directive survives
    }
}

} // namespace
} // namespace vt
