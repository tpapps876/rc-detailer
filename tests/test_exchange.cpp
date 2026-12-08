#include <nlohmann/json.hpp>

#include "rcd/examples/two_storey_column.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd_capi.h"
#include "test_framework.hpp"

using namespace rcd;
using nlohmann::json;

TEST_CASE("Exchange: model JSON round-trips") {
    Model m = examples::twoStoreyColumn();
    m.elements[1].externalId = "revit-uid-C1";
    const std::string text = exchange::modelToJson(m);
    const Model back = exchange::modelFromJson(text);
    CHECK(back.elements.size() == m.elements.size());
    CHECK(back.elements[1].externalId == "revit-uid-C1");
    CHECK(back.pourRecipe.size() == m.pourRecipe.size());
    CHECK(back.columns.size() == 1);
    CHECK(back.columns[0].design.barsAlongB == 3);
    CHECK(exchange::modelToJson(back) == text);
}

TEST_CASE("Exchange: result has pours, hosted bars, export hosts and BBS") {
    Model m = examples::twoStoreyColumn();
    for (auto& e : m.elements) e.externalId = "uid-" + e.id;
    const json r = json::parse(exchange::resultToJson(runDetailing(m), m));
    CHECK(r["schema"] == exchange::kResultSchema);
    CHECK(r["pours"].size() == 6);
    CHECK(!r["bars"].empty());
    const auto& bar = r["bars"][0];
    CHECK(bar.contains("hostPour"));
    CHECK(bar["exportHost"]["externalId"].get<std::string>().rfind("uid-", 0) == 0);
    CHECK(bar["path"][0].size() == 3);
    CHECK(!r["schedule"].empty());
}

TEST_CASE("Exchange: null optional fields mean defaults (as sent by the Revit add-in)") {
    const Model m = exchange::modelFromJson(R"({"schema":"rcd.model/1","elements":[],
        "pourRecipe":[],"columns":[],"standard":null})");
    CHECK(m.standard.lapRounding == 25);
}

TEST_CASE("Exchange: bad input gives FormatError") {
    CHECK_THROWS(exchange::modelFromJson("not json"));
    CHECK_THROWS(exchange::modelFromJson(R"({"schema":"other/1","elements":[]})"));
    CHECK_THROWS(exchange::modelFromJson(
        R"({"schema":"rcd.model/1","elements":[{"id":"A","kind":"Blob","box":{"min":[0,0,0],"max":[1,1,1]}}]})"));
}

TEST_CASE("C API: run example and report errors") {
    char* model = rcd_example_model();
    CHECK(model != nullptr);
    char* result = nullptr;
    CHECK(rcd_run(model, &result) == RCD_OK);
    CHECK(json::parse(result)["schema"] == "rcd.result/1");
    rcd_free(result);
    rcd_free(model);

    CHECK(rcd_run("{oops", &result) == RCD_FORMAT_ERROR);
    CHECK(json::parse(result).contains("error"));
    rcd_free(result);

    const char* badRecipe = R"({"schema":"rcd.model/1","elements":[],
        "pourRecipe":[{"op":"rename","pour":"missing","name":"x"}]})";
    CHECK(rcd_run(badRecipe, &result) == RCD_MODEL_ERROR);
    rcd_free(result);

    CHECK(rcd_run(nullptr, &result) == RCD_BAD_ARGUMENT);
    rcd_free(result);
    CHECK(rcd_run("{}", nullptr) == RCD_BAD_ARGUMENT);
}
