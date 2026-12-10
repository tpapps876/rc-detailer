#include "rcd/log.hpp"

#include <exception>

namespace rcd {

std::string_view toString(LogLevel level) {
    switch (level) {
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info: return "INFO";
        case LogLevel::Warning: return "WARNING";
        case LogLevel::Error: return "ERROR";
    }
    return "INFO";
}

void Logger::write(LogLevel level, std::string_view stage, std::string message) const {
    if (!sink_) return;
    write(LogRecord{level, std::string(stage), std::move(message)});
}

void Logger::write(LogRecord record) const {
    if (sink_) sink_->write(record);
}

LogStage::LogStage(Logger log, std::string stage, LogLevel level)
    : log_(log), stage_(std::move(stage)), level_(level), uncaught_(std::uncaught_exceptions()),
      start_(std::chrono::steady_clock::now()) {}

LogStage::~LogStage() {
    if (!log_.enabled()) return;
    const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start_;
    try {
        if (std::uncaught_exceptions() > uncaught_)
            log_.write(LogRecord{LogLevel::Error, stage_, "failed", elapsed.count()});
        else
            log_.write(LogRecord{level_, stage_, "done", elapsed.count()});
    } catch (...) {
        // A destructor must not throw (e.g. a sink out of memory): the record is lost.
    }
}

}  // namespace rcd
