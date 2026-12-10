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

using Job = std::string (*)(const std::string& modelJson, const rcd::Logger& log);

// Runs one engine job on the model, mapping exceptions to status codes. Failures are also logged,
// so the log alone says what went wrong.
Outcome run(Job job, const char* modelJson, const rcd::Logger& log) {
    const auto failed = [&](int status, const std::string& message) {
        log.error("capi", message);
        return Outcome{status, errorJson(message)};
    };
    if (!modelJson) return failed(RCD_BAD_ARGUMENT, "model_json is null");
    try {
        return {RCD_OK, job(modelJson, log)};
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

// Runs a job with the C API's out-parameter conventions (see rcd_capi.h).
int runJob(Job job, const char* modelJson, char** out, char** logJson) {
    if (logJson) *logJson = nullptr;
    if (!out) return RCD_BAD_ARGUMENT;
    rcd::MemorySink sink;
    const rcd::Logger log = logJson ? rcd::Logger(sink) : rcd::Logger();
    log.info("capi", std::string("engine ") + rcd_version());
    const Outcome outcome = run(job, modelJson, log);
    *out = copyOut(outcome.text);
    if (logJson) {
        try {
            *logJson = copyOut(rcd::exchange::logToJson(sink.records()));
        } catch (...) {
            *logJson = nullptr;  // the job's result still stands
        }
    }
    return outcome.status;
}

std::string detail(const std::string& modelJson, const rcd::Logger& log) {
    return rcd::exchange::runFromJson(modelJson, log);
}

std::string propose(const std::string& modelJson, const rcd::Logger& log) {
    return rcd::exchange::proposePoursFromJson(modelJson, log);
}

}  // namespace

extern "C" {

const char* rcd_version(void) { return "0.4.0"; }

int rcd_run(const char* model_json, char** result_json) {
    return rcd_run_with_log(model_json, result_json, nullptr);
}

int rcd_run_with_log(const char* model_json, char** result_json, char** log_json) {
    return runJob(detail, model_json, result_json, log_json);
}

int rcd_propose_pours(const char* model_json, char** recipe_json, char** log_json) {
    return runJob(propose, model_json, recipe_json, log_json);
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
