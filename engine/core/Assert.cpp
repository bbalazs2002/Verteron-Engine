#include "core/Assert.h"

#include <cstdlib>

#include "core/Log.h"

namespace vt::detail {

void AssertionFailed(const char* expression, std::string_view message, const char* file, int line) {
    Log::Write(LogLevel::Fatal, std::string_view(Format("Assertion failed: {} ({}) at {}:{}", expression, message, file, line)));
    std::abort();
}

} // namespace vt::detail
