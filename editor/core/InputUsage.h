#pragma once

// Where the game code uses input actions (the Input panel, docs/Architecture.md 11.6). The game code asks for
// actions by name (registry.Action("Jump")), so the editor scans the project's sources (src/) for string literals:
// every literal equal to an action's name is a place that uses it (comments do not count), and the literals passed
// to an Action(...) call are the names the code asks for (shown when the input map lacks them).

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/Base.h"

namespace vt::editor {

struct CodePlace {
    std::string file; // project path, e.g. "src/game.cpp"
    u32 line = 0;     // 1-based
    friend bool operator==(const CodePlace&, const CodePlace&) = default;
};

struct InputUsage {
    std::map<std::string, std::vector<CodePlace>, std::less<>> literals;  // every string literal
    std::map<std::string, std::vector<CodePlace>, std::less<>> requested; // literals given to Action(...)

    // The places that use an action (its name as a string literal).
    const std::vector<CodePlace>& PlacesOf(std::string_view name) const;
    friend bool operator==(const InputUsage&, const InputUsage&) = default;
};

struct SourceText {
    std::string path; // project path
    std::string text;
};

InputUsage ScanInputUsage(const std::vector<SourceText>& sources);
// Reads the C++ sources under <root>/src/ and scans them.
InputUsage ScanProjectInputUsage(const std::string& root);
// "src/game.cpp:12, src/player.cpp:40" (at most `limit` places, then "and n more").
std::string DescribePlaces(const std::vector<CodePlace>& places, usize limit = 6);

} // namespace vt::editor
