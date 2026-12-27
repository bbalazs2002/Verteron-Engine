#include "asset/FileReader.h"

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

} // namespace vt
