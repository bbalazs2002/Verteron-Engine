#include "core/LogCapture.h"

namespace vt::editor {

namespace {
class CaptureSink final : public ILogSink {
public:
    explicit CaptureSink(std::shared_ptr<LogBuffer> buffer) : m_buffer(std::move(buffer)) {}
    void Write(LogLevel level, std::string_view message) override {
        m_console.Write(level, message);
        m_buffer->Append(level, message);
    }

private:
    ConsoleLogSink m_console;
    std::shared_ptr<LogBuffer> m_buffer;
};
} // namespace

void LogBuffer::Append(LogLevel level, std::string_view text) {
    const std::lock_guard lock(m_mutex);
    if (m_lines.size() >= m_capacity) {
        --m_counts[static_cast<usize>(m_lines.front().level)];
        m_lines.pop_front();
    }
    m_lines.push_back(Line{level, std::string(text), ++m_sequence});
    ++m_counts[static_cast<usize>(level)];
}

void LogBuffer::Snapshot(std::vector<Line>& out) const {
    const std::lock_guard lock(m_mutex);
    out.assign(m_lines.begin(), m_lines.end());
}

u64 LogBuffer::LastSequence() const {
    const std::lock_guard lock(m_mutex);
    return m_sequence;
}

void LogBuffer::Clear() {
    const std::lock_guard lock(m_mutex);
    m_lines.clear();
    for (usize& count : m_counts) {
        count = 0;
    }
}

usize LogBuffer::Count(LogLevel level) const {
    const std::lock_guard lock(m_mutex);
    return m_counts[static_cast<usize>(level)];
}

std::string LogLinesText(const std::vector<LogBuffer::Line>& lines) {
    std::string text;
    for (const LogBuffer::Line& line : lines) {
        switch (line.level) {
        case LogLevel::Warning: text += "warning: "; break;
        case LogLevel::Error: text += "error: "; break;
        case LogLevel::Fatal: text += "fatal: "; break;
        default: break;
        }
        text += line.text;
        text += '\n';
    }
    return text;
}

void InstallLogCapture(std::shared_ptr<LogBuffer> buffer) {
    Log::SetSink(std::make_unique<CaptureSink>(std::move(buffer)));
}

} // namespace vt::editor
