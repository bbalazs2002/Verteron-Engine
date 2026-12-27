#include "shader/ShaderPreprocessor.h"

#include <algorithm>
#include <cctype>
#include <charconv>

namespace vt {

namespace {

constexpr u32 kMaxIncludeDepth = 32;
constexpr u32 kMaxExpansionDepth = 16;

bool IsIdentStart(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_';
}
bool IsIdentChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

std::string_view Trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

// Splits "word rest" into the first identifier-like word and the remainder.
std::pair<std::string_view, std::string_view> SplitWord(std::string_view text) {
    text = Trim(text);
    usize end = 0;
    while (end < text.size() && std::isspace(static_cast<unsigned char>(text[end])) == 0) {
        ++end;
    }
    return {text.substr(0, end), Trim(text.substr(end))};
}

bool IsValidIdentifier(std::string_view name) {
    if (name.empty() || !IsIdentStart(name.front())) {
        return false;
    }
    return std::all_of(name.begin(), name.end(), IsIdentChar);
}

// Removes a trailing // comment (directive lines may carry one).
std::string_view StripLineComment(std::string_view text) {
    const usize position = text.find("//");
    return position == std::string_view::npos ? text : text.substr(0, position);
}

// ------------------------------------------------------------------------------ #if expression parser

class ExpressionParser {
public:

    ExpressionParser(std::string_view text, const std::unordered_map<std::string, std::string>& macros, u32 depth)
        : m_text(text), m_macros(macros), m_depth(depth) {}

    bool Evaluate(i64& result, std::string& error) {
        result = Ternary();
        SkipSpaces();
        if (m_error.empty() && m_position != m_text.size()) {
            m_error = "unexpected '" + std::string(m_text.substr(m_position)) + "' in expression";
        }
        error = m_error;
        return m_error.empty();
    }

private:
    void SkipSpaces() {
        while (m_position < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_position])) != 0) {
            ++m_position;
        }
    }
    bool Accept(std::string_view token) {
        SkipSpaces();
        if (m_text.substr(m_position, token.size()) == token) {
            m_position += token.size();
            return true;
        }
        return false;
    }
    // Accepts an operator but not when it is the prefix of a longer one (e.g. '<' vs '<<' / '<=').
    bool AcceptExact(std::string_view token, std::string_view notFollowedBy) {
        SkipSpaces();
        if (m_text.substr(m_position, token.size()) != token) {
            return false;
        }
        const usize next = m_position + token.size();
        if (next < m_text.size() && notFollowedBy.find(m_text[next]) != std::string_view::npos) {
            return false;
        }
        m_position = next;
        return true;
    }
    void Fail(std::string message) {
        if (m_error.empty()) {
            m_error = std::move(message);
        }
    }

    i64 Ternary() {
        const i64 condition = LogicalOr();
        if (Accept("?")) {
            const i64 a = Ternary();
            if (!Accept(":")) {
                Fail("expected ':' in conditional expression");
                return 0;
            }
            const i64 b = Ternary();
            return condition != 0 ? a : b;
        }
        return condition;
    }
    i64 LogicalOr() {
        i64 value = LogicalAnd();
        while (Accept("||")) {
            const i64 rhs = LogicalAnd();
            value = (value != 0 || rhs != 0) ? 1 : 0;
        }
        return value;
    }
    i64 LogicalAnd() {
        i64 value = BitOr();
        while (Accept("&&")) {
            const i64 rhs = BitOr();
            value = (value != 0 && rhs != 0) ? 1 : 0;
        }
        return value;
    }
    i64 BitOr() {
        i64 value = BitXor();
        while (AcceptExact("|", "|")) {
            value |= BitXor();
        }
        return value;
    }
    i64 BitXor() {
        i64 value = BitAnd();
        while (Accept("^")) {
            value ^= BitAnd();
        }
        return value;
    }
    i64 BitAnd() {
        i64 value = Equality();
        while (AcceptExact("&", "&")) {
            value &= Equality();
        }
        return value;
    }
    i64 Equality() {
        i64 value = Relational();
        while (true) {
            if (Accept("==")) {
                value = value == Relational() ? 1 : 0;
            } else if (Accept("!=")) {
                value = value != Relational() ? 1 : 0;
            } else {
                return value;
            }
        }
    }
    i64 Relational() {
        i64 value = Shift();
        while (true) {
            if (Accept("<=")) {
                value = value <= Shift() ? 1 : 0;
            } else if (Accept(">=")) {
                value = value >= Shift() ? 1 : 0;
            } else if (AcceptExact("<", "<")) {
                value = value < Shift() ? 1 : 0;
            } else if (AcceptExact(">", ">")) {
                value = value > Shift() ? 1 : 0;
            } else {
                return value;
            }
        }
    }
    i64 Shift() {
        i64 value = Additive();
        while (true) {
            if (Accept("<<")) {
                const i64 amount = Additive();
                value = (amount >= 0 && amount < 63) ? value << amount : 0;
            } else if (Accept(">>")) {
                const i64 amount = Additive();
                value = (amount >= 0 && amount < 63) ? value >> amount : 0;
            } else {
                return value;
            }
        }
    }
    i64 Additive() {
        i64 value = Multiplicative();
        while (true) {
            if (Accept("+")) {
                value += Multiplicative();
            } else if (Accept("-")) {
                value -= Multiplicative();
            } else {
                return value;
            }
        }
    }
    i64 Multiplicative() {
        i64 value = Unary();
        while (true) {
            if (Accept("*")) {
                value *= Unary();
            } else if (Accept("/") || Accept("%")) {
                const bool modulo = m_text[m_position - 1] == '%';
                const i64 rhs = Unary();
                if (rhs == 0) {
                    Fail("division by zero in expression");
                    return 0;
                }
                value = modulo ? value % rhs : value / rhs;
            } else {
                return value;
            }
        }
    }
    i64 Unary() {
        if (AcceptExact("!", "=")) {
            return Unary() == 0 ? 1 : 0;
        }
        if (Accept("~")) {
            return ~Unary();
        }
        if (Accept("-")) {
            return -Unary();
        }
        if (Accept("+")) {
            return Unary();
        }
        return Primary();
    }
    i64 Primary() {
        SkipSpaces();
        if (Accept("(")) {
            const i64 value = Ternary();
            if (!Accept(")")) {
                Fail("expected ')'");
            }
            return value;
        }
        if (m_position >= m_text.size()) {
            Fail("unexpected end of expression");
            return 0;
        }
        const char c = m_text[m_position];
        if (std::isdigit(static_cast<unsigned char>(c)) != 0) {
            return Number();
        }
        if (IsIdentStart(c)) {
            const std::string_view name = Identifier();
            if (name == "defined") {
                const bool parenthesized = Accept("(");
                SkipSpaces();
                const std::string_view macro = Identifier();
                if (macro.empty()) {
                    Fail("expected a macro name after 'defined'");
                    return 0;
                }
                if (parenthesized && !Accept(")")) {
                    Fail("expected ')' after defined(NAME");
                }
                return m_macros.contains(std::string(macro)) ? 1 : 0;
            }
            if (name == "true") {
                return 1;
            }
            if (name == "false") {
                return 0;
            }
            const auto it = m_macros.find(std::string(name));
            if (it == m_macros.end()) {
                return 0; // undefined identifiers evaluate to 0, as in C
            }
            if (m_depth >= kMaxExpansionDepth) {
                Fail("macro expansion is too deep (recursive definition?)");
                return 0;
            }
            if (Trim(it->second).empty()) {
                return 0;
            }
            ExpressionParser nested(it->second, m_macros, m_depth + 1);
            i64 value = 0;
            std::string error;
            if (!nested.Evaluate(value, error)) {
                Fail("in macro '" + std::string(name) + "': " + error);
            }
            return value;
        }
        Fail(std::string("unexpected character '") + c + "' in expression");
        return 0;
    }
    i64 Number() {
        usize end = m_position;
        int base = 10;
        if (m_text.substr(m_position, 2) == "0x" || m_text.substr(m_position, 2) == "0X") {
            base = 16;
            m_position += 2;
            end = m_position;
        }
        while (end < m_text.size() && std::isxdigit(static_cast<unsigned char>(m_text[end])) != 0) {
            ++end;
        }
        i64 value = 0;
        const auto result = std::from_chars(m_text.data() + m_position, m_text.data() + end, value, base);
        if (result.ec != std::errc()) {
            Fail("invalid number");
        }
        m_position = static_cast<usize>(result.ptr - m_text.data());
        // WGSL literal suffixes (1u, 2i) are accepted for convenience.
        if (m_position < m_text.size() && (m_text[m_position] == 'u' || m_text[m_position] == 'i')) {
            ++m_position;
        }
        return value;
    }
    std::string_view Identifier() {
        const usize start = m_position;
        while (m_position < m_text.size() && IsIdentChar(m_text[m_position])) {
            ++m_position;
        }
        return m_text.substr(start, m_position - start);
    }

    std::string_view m_text;
    const std::unordered_map<std::string, std::string>& m_macros;
    u32 m_depth;
    usize m_position = 0;
    std::string m_error;
};

} // namespace

// ------------------------------------------------------------------------------------------ paths

std::optional<std::string> ShaderPreprocessor::NormalizePath(std::string_view path) {
    std::vector<std::string_view> parts;
    usize start = 0;
    while (start <= path.size()) {
        const usize end = std::min(path.find('/', start), path.size());
        const std::string_view part = path.substr(start, end - start);
        if (part == "..") {
            if (parts.size() <= 1) { // would leave the namespace root
                return std::nullopt;
            }
            parts.pop_back();
        } else if (!part.empty() && part != ".") {
            if (part.find('\\') != std::string_view::npos || part.find(':') != std::string_view::npos) {
                return std::nullopt;
            }
            parts.push_back(part);
        }
        start = end + 1;
    }
    if (parts.size() < 2 || (parts[0] != "engine" && parts[0] != "project")) {
        return std::nullopt;
    }
    std::string normalized;
    for (const std::string_view part : parts) {
        if (!normalized.empty()) {
            normalized += '/';
        }
        normalized += part;
    }
    return normalized;
}

std::optional<std::string> ShaderPreprocessor::ResolveInclude(std::string_view includingFile, std::string_view target,
                                                              bool angleBrackets) {
    if (target.empty() || target.front() == '/') {
        return std::nullopt;
    }
    if (angleBrackets) {
        if (!target.starts_with("engine/")) {
            return std::nullopt;
        }
        return NormalizePath(target);
    }
    if (target.starts_with("./") || target.starts_with("../")) {
        const usize slash = includingFile.rfind('/');
        const std::string_view directory = slash == std::string_view::npos ? "" : includingFile.substr(0, slash);
        return NormalizePath(std::string(directory) + "/" + std::string(target));
    }
    const usize rootEnd = includingFile.find('/');
    const std::string_view root = includingFile.substr(0, rootEnd);
    return NormalizePath(std::string(root) + "/" + std::string(target));
}

// ------------------------------------------------------------------------------------------ result

std::optional<std::pair<std::string_view, u32>> PreprocessedShader::MapLine(u32 outputLine) const {
    if (outputLine == 0 || outputLine > lineMap.size()) {
        return std::nullopt;
    }
    const SourceLocation& location = lineMap[outputLine - 1];
    return std::pair<std::string_view, u32>(files[location.file], location.line);
}

// ------------------------------------------------------------------------------------------ preprocessor

void ShaderPreprocessor::Report(PreprocessedShader& out, DiagnosticSeverity severity, const std::string& file, u32 line,
                                std::string message) {
    out.diagnostics.push_back(ShaderDiagnostic{severity, file, line, std::move(message)});
}

u32 ShaderPreprocessor::FileIndex(const std::string& path, PreprocessedShader& out) {
    const auto it = std::find(out.files.begin(), out.files.end(), path);
    if (it != out.files.end()) {
        return static_cast<u32>(it - out.files.begin());
    }
    out.files.push_back(path);
    return static_cast<u32>(out.files.size() - 1);
}

PreprocessedShader ShaderPreprocessor::Preprocess(std::string_view entryPath, const std::vector<ShaderDefine>& defines) {
    m_macros.clear();
    m_pragmaOnce.clear();
    m_includeStack.clear();
    PreprocessedShader out;
    for (const ShaderDefine& define : defines) {
        if (!IsValidIdentifier(define.name)) {
            Report(out, DiagnosticSeverity::Error, std::string(entryPath), 0,
                   "invalid define name '" + define.name + "'");
            continue;
        }
        m_macros[define.name] = define.value;
    }
    const std::optional<std::string> path = NormalizePath(entryPath);
    if (!path) {
        Report(out, DiagnosticSeverity::Error, std::string(entryPath), 0,
               "invalid shader path (must start with engine/ or project/)");
    } else {
        ProcessFile(*path, 0, out);
    }
    // Permutation values supplied by the caller must be declared ones.
    for (const ShaderPermutation& permutation : out.permutations) {
        const auto it = m_macros.find(permutation.name);
        if (it != m_macros.end() &&
            std::find(permutation.values.begin(), permutation.values.end(), it->second) == permutation.values.end()) {
            Report(out, DiagnosticSeverity::Warning, path.value_or(std::string(entryPath)), 0,
                   "value '" + it->second + "' is not a declared value of permutation " + permutation.name);
        }
    }
    out.ok = std::none_of(out.diagnostics.begin(), out.diagnostics.end(),
                          [](const ShaderDiagnostic& d) { return d.severity == DiagnosticSeverity::Error; });
    return out;
}

void ShaderPreprocessor::ProcessFile(const std::string& path, u32 depth, PreprocessedShader& out) {
    if (m_pragmaOnce.contains(path)) {
        return;
    }
    const std::optional<std::string> source = m_sources.Read(path);
    if (!source) {
        const std::string from = m_includeStack.empty() ? path : m_includeStack.back();
        Report(out, DiagnosticSeverity::Error, from, 0, "cannot open shader file '" + path + "'");
        return;
    }
    const u32 fileIndex = FileIndex(path, out);
    m_includeStack.push_back(path);

    std::vector<Conditional> conditionals;
    u32 blockDepth = 0;
    u32 lineNumber = 0;
    usize position = 0;
    const std::string& text = *source;
    while (position <= text.size()) {
        usize end = text.find('\n', position);
        if (end == std::string::npos) {
            end = text.size();
        }
        std::string_view line(text.data() + position, end - position);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        ++lineNumber;
        const bool lastLine = end == text.size();
        position = end + 1;
        if (lastLine && line.empty()) {
            break;
        }

        const bool active = conditionals.empty() || conditionals.back().active;
        const std::string_view trimmed = Trim(line);
        if (blockDepth == 0 && !trimmed.empty() && trimmed.front() == '#') {
            const auto [directive, rest] = SplitWord(trimmed.substr(1));
            const std::string_view argument = Trim(StripLineComment(rest));

            if (directive == "if" || directive == "ifdef" || directive == "ifndef") {
                bool condition = false;
                if (active) {
                    if (directive == "if") {
                        condition = EvaluateCondition(argument, path, lineNumber, out);
                    } else {
                        if (!IsValidIdentifier(argument)) {
                            Report(out, DiagnosticSeverity::Error, path, lineNumber,
                                   "#" + std::string(directive) + " expects a macro name");
                        }
                        const bool defined = m_macros.contains(std::string(argument));
                        condition = directive == "ifdef" ? defined : !defined;
                    }
                }
                conditionals.push_back(Conditional{active, active && condition, active && condition, false, lineNumber});
                continue;
            }
            if (directive == "elif" || directive == "else" || directive == "endif") {
                if (conditionals.empty()) {
                    Report(out, DiagnosticSeverity::Error, path, lineNumber,
                           "#" + std::string(directive) + " without #if");
                    continue;
                }
                Conditional& current = conditionals.back();
                if (directive == "endif") {
                    conditionals.pop_back();
                } else if (current.sawElse) {
                    Report(out, DiagnosticSeverity::Error, path, lineNumber,
                           "#" + std::string(directive) + " after #else");
                } else if (directive == "else") {
                    current.sawElse = true;
                    current.active = current.parentActive && !current.anyTaken;
                    current.anyTaken = current.anyTaken || current.active;
                } else {
                    const bool take = current.parentActive && !current.anyTaken &&
                                      EvaluateCondition(argument, path, lineNumber, out);
                    current.active = take;
                    current.anyTaken = current.anyTaken || take;
                }
                continue;
            }
            if (!active) {
                continue; // other directives in inactive regions are ignored
            }
            if (directive == "define") {
                const auto [name, value] = SplitWord(argument);
                if (!IsValidIdentifier(name)) {
                    Report(out, DiagnosticSeverity::Error, path, lineNumber,
                           name.find('(') != std::string_view::npos
                               ? "function-like macros are not supported; use a WGSL function"
                               : "#define expects a macro name");
                } else {
                    m_macros[std::string(name)] = std::string(value);
                }
            } else if (directive == "undef") {
                m_macros.erase(std::string(argument));
            } else if (directive == "include") {
                const bool angle = argument.size() >= 2 && argument.front() == '<' && argument.back() == '>';
                const bool quoted = argument.size() >= 2 && argument.front() == '"' && argument.back() == '"';
                if (!angle && !quoted) {
                    Report(out, DiagnosticSeverity::Error, path, lineNumber,
                           "#include expects <engine/...> or \"path\"");
                    continue;
                }
                const std::string_view target = argument.substr(1, argument.size() - 2);
                const std::optional<std::string> resolved = ResolveInclude(path, target, angle);
                if (!resolved) {
                    Report(out, DiagnosticSeverity::Error, path, lineNumber,
                           "invalid include path '" + std::string(target) +
                               "' (engine includes use <engine/...>; paths may not leave their root)");
                    continue;
                }
                if (std::find(m_includeStack.begin(), m_includeStack.end(), *resolved) != m_includeStack.end()) {
                    std::string chain;
                    for (const std::string& file : m_includeStack) {
                        chain += file + " -> ";
                    }
                    Report(out, DiagnosticSeverity::Error, path, lineNumber,
                           "circular include: " + chain + *resolved + " (add #pragma once or an include guard)");
                    continue;
                }
                if (depth + 1 >= kMaxIncludeDepth) {
                    Report(out, DiagnosticSeverity::Error, path, lineNumber, "includes are nested too deeply");
                    continue;
                }
                const usize diagnosticsBefore = out.diagnostics.size();
                ProcessFile(*resolved, depth + 1, out);
                // Attribute "cannot open" to the #include line.
                for (usize i = diagnosticsBefore; i < out.diagnostics.size(); ++i) {
                    if (out.diagnostics[i].line == 0 && out.diagnostics[i].file == path) {
                        out.diagnostics[i].line = lineNumber;
                    }
                }
            } else if (directive == "pragma") {
                const auto [kind, values] = SplitWord(argument);
                if (kind == "once") {
                    m_pragmaOnce.insert(path);
                } else if (kind == "permutation") {
                    ShaderPermutation permutation;
                    auto [name, remaining] = SplitWord(values);
                    permutation.name = name;
                    while (!remaining.empty()) {
                        auto [value, next] = SplitWord(remaining);
                        permutation.values.emplace_back(value);
                        remaining = next;
                    }
                    if (!IsValidIdentifier(permutation.name) || permutation.values.empty()) {
                        Report(out, DiagnosticSeverity::Error, path, lineNumber,
                               "#pragma permutation expects NAME value1 value2 ...");
                    } else {
                        if (!m_macros.contains(permutation.name)) {
                            m_macros[permutation.name] = permutation.values.front(); // default: first value
                        }
                        out.permutations.push_back(std::move(permutation));
                    }
                } else {
                    Report(out, DiagnosticSeverity::Warning, path, lineNumber,
                           "unknown #pragma '" + std::string(kind) + "' ignored");
                }
            } else if (directive == "error") {
                Report(out, DiagnosticSeverity::Error, path, lineNumber, std::string(argument));
            } else if (directive == "warning") {
                Report(out, DiagnosticSeverity::Warning, path, lineNumber, std::string(argument));
            } else {
                Report(out, DiagnosticSeverity::Error, path, lineNumber,
                       "unknown directive #" + std::string(directive));
            }
            continue;
        }

        if (!active) {
            // Keep the block-comment state in sync even in skipped regions.
            u32 depthCopy = blockDepth;
            (void)ExpandLine(line, depthCopy);
            blockDepth = depthCopy;
            continue;
        }
        out.code += ExpandLine(line, blockDepth);
        out.code += '\n';
        out.lineMap.push_back(SourceLocation{fileIndex, lineNumber});
    }

    for (const Conditional& open : conditionals) {
        Report(out, DiagnosticSeverity::Error, path, open.line, "unterminated #if (missing #endif)");
    }
    m_includeStack.pop_back();
}

bool ShaderPreprocessor::EvaluateCondition(std::string_view expression, const std::string& file, u32 line,
                                           PreprocessedShader& out) {
    if (Trim(expression).empty()) {
        Report(out, DiagnosticSeverity::Error, file, line, "#if expects an expression");
        return false;
    }
    ExpressionParser parser(expression, m_macros, 0);
    i64 value = 0;
    std::string error;
    if (!parser.Evaluate(value, error)) {
        Report(out, DiagnosticSeverity::Error, file, line, error);
        return false;
    }
    return value != 0;
}

std::string ShaderPreprocessor::ExpandText(std::string_view text, u32 depth) const {
    std::string result;
    usize i = 0;
    while (i < text.size()) {
        if (IsIdentStart(text[i]) && (i == 0 || !IsIdentChar(text[i - 1]))) {
            usize end = i;
            while (end < text.size() && IsIdentChar(text[end])) {
                ++end;
            }
            const std::string name(text.substr(i, end - i));
            const auto it = m_macros.find(name);
            if (it != m_macros.end() && depth < kMaxExpansionDepth) {
                result += ExpandText(it->second, depth + 1);
            } else {
                result += name;
            }
            i = end;
        } else {
            result += text[i++];
        }
    }
    return result;
}

std::string ShaderPreprocessor::ExpandLine(std::string_view text, u32& blockDepth) const {
    std::string result;
    usize i = 0;
    usize codeStart = 0;
    auto flushCode = [&](usize until) {
        if (until > codeStart) {
            result += ExpandText(text.substr(codeStart, until - codeStart), 0);
        }
    };
    while (i < text.size()) {
        if (blockDepth > 0) {
            if (text.substr(i, 2) == "/*") {
                ++blockDepth;
                i += 2;
            } else if (text.substr(i, 2) == "*/") {
                --blockDepth;
                i += 2;
                if (blockDepth == 0) {
                    result += text.substr(codeStart, i - codeStart); // the comment, unchanged
                    codeStart = i;
                }
            } else {
                ++i;
            }
            continue;
        }
        if (text.substr(i, 2) == "//") {
            flushCode(i);
            result += text.substr(i);
            return result;
        }
        if (text.substr(i, 2) == "/*") {
            flushCode(i);
            codeStart = i;
            blockDepth = 1;
            i += 2;
            continue;
        }
        ++i;
    }
    if (blockDepth > 0) {
        result += text.substr(codeStart); // comment continues on the next line
    } else {
        flushCode(text.size());
    }
    return result;
}

} // namespace vt
