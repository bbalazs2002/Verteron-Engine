#include "core/Log.h"

#include <atomic>
#include <cstdio>
#include <mutex>

#if VT_PLATFORM_WEB
#include <emscripten/console.h>
#endif

namespace vt {

namespace {

struct LogState {
    std::mutex mutex;
    std::unique_ptr<ILogSink> sink = std::make_unique<ConsoleLogSink>();
    std::atomic<LogLevel> minimumLevel{VT_DEBUG ? LogLevel::Debug : LogLevel::Info};
};

LogState& State() {
    static LogState state;
    return state;
}

} // namespace

std::string_view ToString(LogLevel level) {
    switch (level) {
    case LogLevel::Trace:
        return "trace";
    case LogLevel::Debug:
        return "debug";
    case LogLevel::Info:
        return "info";
    case LogLevel::Warning:
        return "warning";
    case LogLevel::Error:
        return "error";
    case LogLevel::Fatal:
        return "fatal";
    }
    return "unknown";
}

void ConsoleLogSink::Write(LogLevel level, std::string_view message) {
#if VT_PLATFORM_WEB
    const std::string line = Format("[{}] {}", ToString(level), message);
    if (level >= LogLevel::Error) {
        emscripten_console_error(line.c_str());
    } else if (level == LogLevel::Warning) {
        emscripten_console_warn(line.c_str());
    } else {
        emscripten_console_log(line.c_str());
    }
#else
    const std::string_view name = ToString(level);
    std::fprintf(stderr, "[%.*s] %.*s\n", static_cast<int>(name.size()), name.data(), static_cast<int>(message.size()),
                 message.data());
#endif
}

void Log::SetMinimumLevel(LogLevel level) {
    State().minimumLevel.store(level, std::memory_order_relaxed);
}

LogLevel Log::MinimumLevel() {
    return State().minimumLevel.load(std::memory_order_relaxed);
}

void Log::SetSink(std::unique_ptr<ILogSink> sink) {
    LogState& state = State();
    std::lock_guard lock(state.mutex);
    state.sink = std::move(sink);
}

void Log::Write(LogLevel level, std::string_view message) {
    if (level < MinimumLevel()) {
        return;
    }
    LogState& state = State();
    std::lock_guard lock(state.mutex);
    if (state.sink) {
        state.sink->Write(level, message);
    }
}

} // namespace vt
