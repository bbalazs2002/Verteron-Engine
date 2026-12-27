#include "asset/FileReader.h"

#include <cstdio>
#include <fstream>
#include <sstream>

namespace vt {

std::optional<std::string> NativeFileReader::ReadText(std::string_view path) {
    std::ifstream file{std::string(path), std::ios::binary};
    if (!file) {
        return std::nullopt;
    }
    std::ostringstream content;
    content << file.rdbuf();
    return content.str();
}

bool NativeFileWriter::WriteText(std::string_view path, std::string_view content) {
    // Write to a temporary file and rename, so a crash never leaves a half-written file behind.
    const std::string target(path);
    const std::string temporary = target + ".tmp";
    {
        std::ofstream file{temporary, std::ios::binary | std::ios::trunc};
        if (!file) {
            return false;
        }
        file.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!file) {
            return false;
        }
    }
    return std::rename(temporary.c_str(), target.c_str()) == 0;
}

bool NativeFileWriter::Remove(std::string_view path) {
    return std::remove(std::string(path).c_str()) == 0;
}

std::optional<std::string> MemoryFileSystem::ReadText(std::string_view path) {
    const auto it = m_files.find(path);
    if (it == m_files.end()) {
        return std::nullopt;
    }
    return it->second;
}

bool MemoryFileSystem::WriteText(std::string_view path, std::string_view content) {
    m_files.insert_or_assign(std::string(path), std::string(content));
    return true;
}

bool MemoryFileSystem::Remove(std::string_view path) {
    const auto it = m_files.find(path);
    if (it == m_files.end()) {
        return false;
    }
    m_files.erase(it);
    return true;
}

} // namespace vt
