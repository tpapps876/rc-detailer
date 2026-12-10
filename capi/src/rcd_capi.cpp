#include "rcd_capi.h"

#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>

#include "rcd/examples/two_storey_column.hpp"
#include "rcd/exchange/json_io.hpp"

namespace {

// Strings are allocated here and freed by rcd_free, so caller and DLL never
// mix allocators (important across the .NET / MSVC CRT boundary).
char* copyOut(const std::string& s) {
    char* p = static_cast<char*>(std::malloc(s.size() + 1));
    if (p) std::memcpy(p, s.c_str(), s.size() + 1);
    return p;
}

std::string errorJson(const std::string& message) {
    std::string escaped;
    for (char c : message) {
        if (c == '"' || c == '\\') escaped += '\\';
        if (c == '\n') {
            escaped += "\\n";
            continue;
        }
        escaped += c;
    }
    return "{\"error\": \"" + escaped + "\"}";
}

struct Outcome {
    int status;
    std::string text;  // result JSON, or {"error": ...}
};

// Runs the engine, mapping exceptions to status codes. Failures are also logged, so the log
// alone says what went wrong.
Outcome run(const char* modelJson, const rcd::Logger& log) {
    const auto failed = [&](int status, const std::string& message) {
        log.error("capi", message);
        return Outcome{status, errorJson(message)};
    };
    if (!modelJson) return failed(RCD_BAD_ARGUMENT, "model_json is null");
    try {
        return {RCD_OK, rcd::exchange::runFromJson(modelJson, log)};
    } catch (const rcd::exchange::FormatError& e) {
        return failed(RCD_FORMAT_ERROR, e.what());
    } catch (const std::invalid_argument& e) {
        return failed(RCD_MODEL_ERROR, e.what());
    } catch (const std::exception& e) {
        return failed(RCD_INTERNAL_ERROR, e.what());
    } catch (...) {
        return failed(RCD_INTERNAL_ERROR, "unknown error");
    }
}

}  // namespace

extern "C" {

const char* rcd_version(void) { return "0.3.0"; }

int rcd_run(const char* model_json, char** result_json) {
    return rcd_run_with_log(model_json, result_json, nullptr);
}

int rcd_run_with_log(const char* model_json, char** result_json, char** log_json) {
    if (log_json) *log_json = nullptr;
    if (!result_json) return RCD_BAD_ARGUMENT;
    rcd::MemorySink sink;
    const rcd::Logger log = log_json ? rcd::Logger(sink) : rcd::Logger();
    log.info("capi", std::string("engine ") + rcd_version());
    const Outcome outcome = run(model_json, log);
    *result_json = copyOut(outcome.text);
    if (log_json) {
        try {
            *log_json = copyOut(rcd::exchange::logToJson(sink.records()));
        } catch (...) {
            *log_json = nullptr;  // the run's result still stands
        }
    }
    return outcome.status;
}

char* rcd_example_model(void) {
    try {
        return copyOut(rcd::exchange::modelToJson(rcd::examples::twoStoreyColumn()));
    } catch (...) {
        return nullptr;
    }
}

void rcd_free(char* p) { std::free(p); }

}  // extern "C"
