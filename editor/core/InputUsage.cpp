#include "core/InputUsage.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

#include "asset/FileReader.h"
#include "core/Format.h"

namespace vt::editor {

namespace {

bool IsIdentifierChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

// True if the text before `quote` (skipping spaces) is "Action(" as a whole word: a call that asks for an action.
bool AfterActionCall(std::string_view text, usize quote) {
    usize i = quote;
    while (i > 0 && (text[i - 1] == ' ' || text[i - 1] == '\t' || text[i - 1] == '\n' || text[i - 1] == '\r')) {
        --i;
    }
    if (i == 0 || text[i - 1] != '(') {
        return false;
    }
    --i;
    while (i > 0 && (text[i - 1] == ' ' || text[i - 1] == '\t')) {
        --i;
    }
    constexpr std::string_view kCall = "Action";
    if (i < kCall.size() || text.substr(i - kCall.size(), kCall.size()) != kCall) {
        return false;
    }
    const usize start = i - kCall.size();
    return start == 0 || !IsIdentifierChar(text[start - 1]);
}

void ScanOne(const SourceText& source, InputUsage& usage) {
    const std::string_view text = source.text;
    u32 line = 1;
    usize i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '\n') {
            ++line;
            ++i;
        } else if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            while (i < text.size() && text[i] != '\n') {
                ++i;
            }
        } else if (c == '/' && i + 1 < text.size() && text[i + 1] == '*') {
            i += 2;
            while (i + 1 < text.size() && !(text[i] == '*' && text[i + 1] == '/')) {
                line += text[i] == '\n' ? 1u : 0u;
                ++i;
            }
            i += 2;
        } else if (c == '\'') { // a character literal: skip it ('"' must not start a string)
            ++i;
            while (i < text.size() && text[i] != '\'' && text[i] != '\n') {
                i += text[i] == '\\' ? 2 : 1;
            }
            ++i;
        } else if (c == '"') {
            const usize quote = i;
            const u32 startLine = line;
            std::string value;
            ++i;
            while (i < text.size() && text[i] != '"' && text[i] != '\n') {
                if (text[i] == '\\' && i + 1 < text.size()) {
                    value += text[i + 1]; // escapes kept as the plain character (names have none)
                    i += 2;
                } else {
                    value += text[i++];
                }
            }
            ++i;
            if (!value.empty()) {
                const CodePlace place{source.path, startLine};
                usage.literals[value].push_back(place);
                if (AfterActionCall(text, quote)) {
                    usage.requested[value].push_back(place);
                }
            }
        } else {
            ++i;
        }
    }
}

bool IsSourceFile(const std::filesystem::path& path) {
    const std::string ext = path.extension().string();
    return ext == ".cpp" || ext == ".cc" || ext == ".h" || ext == ".hpp" || ext == ".inl";
}

} // namespace

const std::vector<CodePlace>& InputUsage::PlacesOf(std::string_view name) const {
    static const std::vector<CodePlace> kNone;
    const auto it = literals.find(name);
    return it != literals.end() ? it->second : kNone;
}

InputUsage ScanInputUsage(const std::vector<SourceText>& sources) {
    InputUsage usage;
    for (const SourceText& source : sources) {
        ScanOne(source, usage);
    }
    return usage;
}

InputUsage ScanProjectInputUsage(const std::string& root) {
    namespace fs = std::filesystem;
    std::error_code error;
    const fs::path base(root);
    std::vector<SourceText> sources;
    NativeFileReader reader;
    for (fs::recursive_directory_iterator it(base / "src", error), end; !error && it != end; it.increment(error)) {
        if (!it->is_regular_file(error) || !IsSourceFile(it->path())) {
            continue;
        }
        if (std::optional<std::string> text = reader.ReadText(it->path().string())) {
            sources.push_back({fs::relative(it->path(), base, error).generic_string(), std::move(*text)});
        }
    }
    std::sort(sources.begin(), sources.end(), [](const SourceText& a, const SourceText& b) { return a.path < b.path; });
    return ScanInputUsage(sources);
}

std::string DescribePlaces(const std::vector<CodePlace>& places, usize limit) {
    std::string text;
    for (usize i = 0; i < places.size() && i < limit; ++i) {
        text += (i > 0 ? ", " : "") + places[i].file + ":" + std::to_string(places[i].line);
    }
    if (places.size() > limit) {
        text += Format(" and {} more", places.size() - limit);
    }
    return text;
}

} // namespace vt::editor
