#include <algorithm>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "rcd/engine.hpp"
#include "rcd/examples/two_storey_column.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/log.hpp"
#include "rcd_capi.h"
#include "test_framework.hpp"

using namespace rcd;
using nlohmann::json;

namespace {

bool has(const std::vector<LogRecord>& records, LogLevel level, const std::string& stage, const std::string& message) {
    return std::any_of(records.begin(), records.end(), [&](const LogRecord& r) {
        return r.level == level && r.stage == stage && r.message == message;
    });
}

}  // namespace

TEST_CASE("Log: levels print as the issue severities do") {
    CHECK(toString(LogLevel::Debug) == "DEBUG");
    CHECK(toString(LogLevel::Info) == "INFO");
    CHECK(toString(LogLevel::Warning) == "WARNING");
    CHECK(toString(LogLevel::Error) == "ERROR");
}

TEST_CASE("Log: a logger writes to its sink in order; a default logger drops everything") {
    MemorySink sink;
    const Logger log(sink);
    CHECK(log.enabled());
    log.info("pours", "7 pours");
    log.warning("hosting", "late host");
    CHECK(sink.records().size() == 2);
    CHECK(sink.records()[0].stage == "pours");
    CHECK(sink.records()[0].message == "7 pours");
    CHECK(sink.records()[1].level == LogLevel::Warning);

    const Logger none;
    CHECK(!none.enabled());
    none.error("x", "dropped");  // no sink: nothing happens
}

TEST_CASE("Log: a stage logs done with its time, or failed when left by an exception") {
    MemorySink sink;
    const Logger log(sink);
    { const LogStage stage(log, "marks"); }
    CHECK(sink.records().size() == 1);
    CHECK(sink.records()[0].message == "done");
    CHECK(sink.records()[0].level == LogLevel::Info);
    CHECK(sink.records()[0].durationMs.has_value() && *sink.records()[0].durationMs >= 0);

    bool rethrown = false;
    try {
        const LogStage stage(log, "detail column C9", LogLevel::Debug);
        throw std::runtime_error("boom");
    } catch (const std::runtime_error&) {
        rethrown = true;  // the stage logs, it does not swallow
    }
    CHECK(rethrown);
    CHECK(sink.records().size() == 2);
    CHECK(sink.records()[1].level == LogLevel::Error);  // whatever the stage's own level
    CHECK(sink.records()[1].stage == "detail column C9");
    CHECK(sink.records()[1].message == "failed");
}

TEST_CASE("Log: a detailing run logs its stages, counts and each member") {
    MemorySink sink;
    const Model m = examples::twoStoreyColumn();
    const DetailingRun run = runDetailing(m, Logger(sink));
    const auto& r = sink.records();
    CHECK(!r.empty());
    CHECK(r.front().stage == "run");
    // Hand-checked: the example's recipe gives 7 pours (F1, C1 lifts 1-2, L1 bays A-B, roof, GF).
    CHECK(has(r, LogLevel::Info, "pours", "7 pours"));
    CHECK(has(r, LogLevel::Info, "pours", "done"));
    CHECK(has(r, LogLevel::Debug, "detail column C1", "done"));
    CHECK(has(r, LogLevel::Info, "detail", std::to_string(run.bars.size()) + " bars"));
    CHECK(has(r, LogLevel::Info, "checks", "done"));
    CHECK(r.back().stage == "run");
    CHECK(r.back().message == "done");
}

TEST_CASE("Log: a failing run names the failed stage") {
    Model m = examples::twoStoreyColumn();
    m.pourRecipe = {RenameOp{"missing", "x"}};  // no pour "missing": the recipe is invalid
    MemorySink sink;
    CHECK_THROWS(runDetailing(m, Logger(sink)));
    CHECK(has(sink.records(), LogLevel::Error, "pours", "failed"));
    CHECK(has(sink.records(), LogLevel::Error, "run", "failed"));
    CHECK(!has(sink.records(), LogLevel::Info, "checks", "done"));  // stopped at the pours
}

TEST_CASE("Log: rcd.log/1 JSON keeps order, levels and times to 0.1 ms") {
    const std::vector<LogRecord> records{{LogLevel::Info, "run", "3 bars"},
                                         {LogLevel::Error, "pours", "failed", 12.345}};
    const json j = json::parse(exchange::logToJson(records));
    CHECK(j["schema"] == "rcd.log/1");
    CHECK(j["records"].size() == 2);
    CHECK(j["records"][0]["level"] == "INFO");
    CHECK(!j["records"][0].contains("ms"));
    CHECK(j["records"][1]["level"] == "ERROR");
    CHECK(j["records"][1]["stage"] == "pours");
    CHECK_NEAR(j["records"][1]["ms"].get<double>(), 12.3, 1e-9);
}

TEST_CASE("C API: rcd_run_with_log returns the log on success and on failure") {
    char* model = rcd_example_model();
    char* result = nullptr;
    char* log = nullptr;
    CHECK(rcd_run_with_log(model, &result, &log) == RCD_OK);
    CHECK(json::parse(result)["schema"] == "rcd.result/1");
    const json ok = json::parse(log);
    CHECK(ok["schema"] == "rcd.log/1");
    CHECK(ok["records"][0]["stage"] == "capi");
    CHECK(ok["records"][0]["message"] == std::string("engine ") + rcd_version());
    CHECK(ok["records"].back()["stage"] == "write result");
    rcd_free(result);
    rcd_free(log);
    rcd_free(model);

    CHECK(rcd_run_with_log("{oops", &result, &log) == RCD_FORMAT_ERROR);
    const json bad = json::parse(log);
    CHECK(bad["records"].back()["level"] == "ERROR");
    CHECK(bad["records"].back()["stage"] == "capi");
    bool readFailed = false;
    for (const auto& rec : bad["records"])
        if (rec["stage"] == "read model" && rec["message"] == "failed") readFailed = true;
    CHECK(readFailed);
    rcd_free(result);
    rcd_free(log);

    CHECK(rcd_run_with_log(nullptr, &result, &log) == RCD_BAD_ARGUMENT);
    CHECK(json::parse(log)["records"].back()["message"] == "model_json is null");
    rcd_free(result);
    rcd_free(log);

    CHECK(rcd_run_with_log("{}", nullptr, &log) == RCD_BAD_ARGUMENT);
    CHECK(log == nullptr);
}
