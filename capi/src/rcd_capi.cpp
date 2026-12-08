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

}  // namespace

extern "C" {

const char* rcd_version(void) { return "0.2.0"; }

int rcd_run(const char* model_json, char** result_json) {
    if (!result_json) return RCD_BAD_ARGUMENT;
    *result_json = nullptr;
    if (!model_json) {
        *result_json = copyOut(errorJson("model_json is null"));
        return RCD_BAD_ARGUMENT;
    }
    try {
        *result_json = copyOut(rcd::exchange::runFromJson(model_json));
        return RCD_OK;
    } catch (const rcd::exchange::FormatError& e) {
        *result_json = copyOut(errorJson(e.what()));
        return RCD_FORMAT_ERROR;
    } catch (const std::invalid_argument& e) {
        *result_json = copyOut(errorJson(e.what()));
        return RCD_MODEL_ERROR;
    } catch (const std::exception& e) {
        *result_json = copyOut(errorJson(e.what()));
        return RCD_INTERNAL_ERROR;
    } catch (...) {
        *result_json = copyOut(errorJson("unknown error"));
        return RCD_INTERNAL_ERROR;
    }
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
