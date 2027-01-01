#pragma once

// Keeps the most recent log messages for the Output Log panel and forwards everything to the console.
// Bounded: the oldest lines are dropped (an endless editor session must not grow memory).

#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core/Log.h"

namespace vt::editor {

class LogBuffer {
public:
    struct Line {
        LogLevel level;
        std::string text;
        u64 sequence; // increasing; panels detect new lines with it
    };

    explicit LogBuffer(usize capacity = 2000) : m_capacity(capacity) {}
    void Append(LogLevel level, std::string_view text);
    // Copies the lines (the panel draws from its own copy, without holding the lock).
    void Snapshot(std::vector<Line>& out) const;
    u64 LastSequence() const;
    void Clear();
    usize Count(LogLevel level) const;

private:
    mutable std::mutex m_mutex;
    std::deque<Line> m_lines;
    usize m_capacity;
    u64 m_sequence = 0;
    usize m_counts[6] = {};
};

// Lines as clipboard text, one per line; warnings and errors keep their level as a prefix ("warning: ...").
std::string LogLinesText(const std::vector<LogBuffer::Line>& lines);

// Installs a sink that writes to `buffer` and to the console (replaces the log's sinks).
void InstallLogCapture(std::shared_ptr<LogBuffer> buffer);

} // namespace vt::editor
