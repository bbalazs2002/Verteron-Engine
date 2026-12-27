#pragma once

// Abstract read access to source files. Importers depend on this interface only, so the same code
// reads from the local workspace (File System Access API), server blobs, or the native file system.

#include <optional>
#include <string>
#include <string_view>

namespace vt {

class IFileReader {
public:
    virtual ~IFileReader() = default;
    // Returns the whole file, or nullopt if it does not exist or cannot be read.
    virtual std::optional<std::string> ReadText(std::string_view path) = 0;
};

// Native file system implementation (tools, tests, native builds).
class NativeFileReader final : public IFileReader {
public:
    std::optional<std::string> ReadText(std::string_view path) override;
};

} // namespace vt
