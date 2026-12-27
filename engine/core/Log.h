#pragma once

// Thread-safe logging with pluggable sinks.

#include <memory>
#include <string_view>

#include "core/Base.h"
#include "core/Format.h"

namespace vt {

enum class LogLevel : u8 { Trace, Debug, Info, Warning, Error, Fatal };

std::string_view ToString(LogLevel level);

// Receives formatted log messages. Implementations must be thread-safe or rely on the Log lock.
class ILogSink {
public:
    virtual ~ILogSink() = default;
    virtual void Write(LogLevel level, std::string_view message) = 0;
};

// Writes to stderr (native) or the browser console (web).
class ConsoleLogSink final : public ILogSink {
public:
    void Write(LogLevel level, std::string_view message) override;
};

// Global log front end. Sinks are owned by the log; the default sink is a ConsoleLogSink.
class Log {
public:
    static void SetMinimumLevel(LogLevel level);
    static LogLevel MinimumLevel();

    // Replaces all sinks with the given one (nullptr removes every sink).
    static void SetSink(std::unique_ptr<ILogSink> sink);

    static void Write(LogLevel level, std::string_view message);

    template <typename... Args>
    static void Write(LogLevel level, std::string_view fmt, const Args&... args) {
        if (level < MinimumLevel()) {
            return;
        }
        Write(level, std::string_view(Format(fmt, args...)));
    }
};

} // namespace vt

#define VT_LOG_TRACE(...) ::vt::Log::Write(::vt::LogLevel::Trace, __VA_ARGS__)
#define VT_LOG_DEBUG(...) ::vt::Log::Write(::vt::LogLevel::Debug, __VA_ARGS__)
#define VT_LOG_INFO(...) ::vt::Log::Write(::vt::LogLevel::Info, __VA_ARGS__)
#define VT_LOG_WARN(...) ::vt::Log::Write(::vt::LogLevel::Warning, __VA_ARGS__)
#define VT_LOG_ERROR(...) ::vt::Log::Write(::vt::LogLevel::Error, __VA_ARGS__)
