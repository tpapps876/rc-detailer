#pragma once
// Engine log: what the engine did on a run (stages, counts, timings) and where it failed.
// No I/O here. The engine writes records to a LogSink the front end supplies (a file, the
// rcd.log/1 JSON returned over the C API, the console); with no sink, nothing is kept.
// Detailing problems are still Issues in the result: the log is for diagnosing the run itself.
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rcd {

enum class LogLevel { Debug, Info, Warning, Error };

std::string_view toString(LogLevel level);

struct LogRecord {
    LogLevel level = LogLevel::Info;
    std::string stage;    // e.g. "pours", "detail column C1"
    std::string message;
    std::optional<double> durationMs{};  // on a stage's "done" record
};

// Where records go. Implemented by front ends (and MemorySink below).
class LogSink {
public:
    virtual ~LogSink() = default;
    virtual void write(const LogRecord& record) = 0;

protected:
    LogSink() = default;
    LogSink(const LogSink&) = default;
    LogSink& operator=(const LogSink&) = default;
};

// Keeps every record, in order (tests; the C API returns them as rcd.log/1).
class MemorySink final : public LogSink {
public:
    void write(const LogRecord& record) override { records_.push_back(record); }
    const std::vector<LogRecord>& records() const { return records_; }

private:
    std::vector<LogRecord> records_;
};

// Cheap handle passed by value or const reference through the engine. Does not own the sink;
// a default-constructed Logger drops everything, so callers that do not log pass nothing.
class Logger {
public:
    Logger() = default;
    explicit Logger(LogSink& sink) : sink_(&sink) {}

    void write(LogLevel level, std::string_view stage, std::string message) const;
    void debug(std::string_view stage, std::string message) const { write(LogLevel::Debug, stage, std::move(message)); }
    void info(std::string_view stage, std::string message) const { write(LogLevel::Info, stage, std::move(message)); }
    void warning(std::string_view stage, std::string message) const { write(LogLevel::Warning, stage, std::move(message)); }
    void error(std::string_view stage, std::string message) const { write(LogLevel::Error, stage, std::move(message)); }
    void write(LogRecord record) const;

    bool enabled() const { return sink_ != nullptr; }

private:
    LogSink* sink_ = nullptr;
};

// RAII scope for one stage of a run: on leaving it writes "done" with the elapsed time, or,
// when left by an exception, an Error "failed" record, so the log names the stage (and member)
// that threw. The exception itself is not caught.
class LogStage {
public:
    LogStage(Logger log, std::string stage, LogLevel level = LogLevel::Info);
    ~LogStage();
    LogStage(const LogStage&) = delete;
    LogStage& operator=(const LogStage&) = delete;

    const std::string& name() const { return stage_; }

private:
    Logger log_;
    std::string stage_;
    LogLevel level_;
    int uncaught_;
    std::chrono::steady_clock::time_point start_;
};

}  // namespace rcd
