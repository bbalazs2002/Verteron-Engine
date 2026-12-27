#pragma once

// Abstract read access to source files. Importers depend on this interface only, so the same code
// reads from the local workspace (File System Access API), server blobs, or the native file system.

#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "core/Base.h"

namespace vt {

class IFileReader {
public:
    virtual ~IFileReader() = default;
    // Returns the whole file, or nullopt if it does not exist or cannot be read.
    virtual std::optional<std::string> ReadText(std::string_view path) = 0;
};

// Abstract write access (asset .meta files, project data). Same rationale as IFileReader.
class IFileWriter {
public:
    virtual ~IFileWriter() = default;
    virtual bool WriteText(std::string_view path, std::string_view content) = 0;
    virtual bool Remove(std::string_view path) = 0;
};

// Native file system implementation (tools, tests, native builds).
class NativeFileReader final : public IFileReader {
public:
    std::optional<std::string> ReadText(std::string_view path) override;
};

class NativeFileWriter final : public IFileWriter {
public:
    bool WriteText(std::string_view path, std::string_view content) override;
    bool Remove(std::string_view path) override;
};

// In-memory file system: the browser has no file system, and tests need a deterministic one.
class MemoryFileSystem final : public IFileReader, public IFileWriter {
public:
    std::optional<std::string> ReadText(std::string_view path) override;
    bool WriteText(std::string_view path, std::string_view content) override;
    bool Remove(std::string_view path) override;
    bool Exists(std::string_view path) const { return m_files.contains(std::string(path)); }
    usize FileCount() const { return m_files.size(); }

private:
    std::map<std::string, std::string, std::less<>> m_files;
};

} // namespace vt
