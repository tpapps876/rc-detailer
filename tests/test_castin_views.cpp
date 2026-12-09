#include <algorithm>
#include <sstream>

#include "rcd/checks/clash.hpp"
#include "rcd/detailing/column_detailer.hpp"
#include "rcd/engine.hpp"
#include "rcd/examples/two_storey_column.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/hosting/pour_builder.hpp"
#include "rcd/hosting/pour_relations.hpp"
#include "rcd/io/pour_view_svg.hpp"
#include "test_framework.hpp"

using namespace rcd;

namespace {

const CastInItem& item(const DetailingRun& run, const std::string& id) {
    return *std::find_if(run.castIns.begin(), run.castIns.end(), [&](const CastInItem& c) { return c.id == id; });
}

}  // namespace

TEST_CASE("Cast-ins: placed in the pour they are cast in") {
    const auto run = runDetailing(examples::twoStoreyColumn());
    CHECK(item(run, "SL1").pourId == "L1-bayB");  // sleeve at x=3000 is in bay B
    CHECK(item(run, "AP1").pourId == "Roof-slab");
    CHECK(item(run, "D1").pourId == "GF");
}

TEST_CASE("Cast-ins: item touching a pour face is cast in that pour") {
    std::vector<CastInItem> items{{"BP1", CastInType::BasePlate, {{-150, -150, 0}, {150, 150, 20}}, "", "", "", false}};
    const std::vector<Pour> pours =
        hosting::buildPours({{"F1", ElementKind::Pad, {{-900, -900, -600}, {900, 900, 0}}, ""}}, {});
    CHECK(hosting::assignCastInPours(items, pours).empty());
    CHECK(items[0].pourId == "F1");
    items[0].envelope = {{5000, 5000, 0}, {5100, 5100, 10}};
    CHECK(hosting::assignCastInPours(items, pours).size() == 1);  // in no pour
}

TEST_CASE("Cast-ins: override keeps the user's pour") {
    Model m = examples::twoStoreyColumn();
    m.castIns[0].pourId = "L1-bayA";
    m.castIns[0].pourOverridden = true;
    CHECK(item(runDetailing(m), "SL1").pourId == "L1-bayA");
}

TEST_CASE("Cast-ins: clash with a bar is reported") {
    Bar bar;
    bar.id = "B1";
    bar.dia = 20;
    bar.path = {{0, 0, 0}, {0, 0, 1000}};
    const CastInItem near{"HD1", CastInType::HoldingDownBolt, {{8, -10, 100}, {40, 10, 500}}, "", "", "", false};
    const CastInItem far{"HD2", CastInType::HoldingDownBolt, {{100, -10, 100}, {120, 10, 500}}, "", "", "", false};
    CHECK(checks::keepOutClashes({bar}, {checks::keepOutOf(near)}).size() == 1);  // 8 mm from centreline < 10 mm bar radius
    CHECK(checks::keepOutClashes({bar}, {checks::keepOutOf(far)}).empty());
    CHECK(checks::keepOutClashes({bar}, {checks::keepOutOf(far, 100)}).size() == 1);  // within 100 mm clearance
}

TEST_CASE("Column: slab cast after the column lift is not a splice level") {
    const Model m = examples::twoStoreyColumn();  // ground slab GF (0-200) is poured last
    const auto lv = detailing::spliceLevels(m.columns[0].column, hosting::buildPours(m.elements, m.pourRecipe));
    CHECK(lv.size() == 2);
    CHECK_NEAR(lv[1], 3000, 1e-9);
}

TEST_CASE("Interactions: pad interfaces with column lift (bars) and ground slab (joint)") {
    const auto run = runDetailing(examples::twoStoreyColumn());
    const auto inter = hosting::interactions("F1", run.pours, run.bars);
    auto find = [&](const std::string& id) {
        return std::find_if(inter.begin(), inter.end(), [&](const auto& pi) { return pi.pourId == id; });
    };
    CHECK(find("C1-lift1") != inter.end() && find("C1-lift1")->barsOut == 8);
    CHECK(find("GF") != inter.end() && find("GF")->touches && find("GF")->barsOut == 0);
    CHECK(find("Roof-slab") == inter.end());
}

TEST_CASE("Pour view: focus pour drawn solid, interacting pours faded") {
    const auto run = runDetailing(examples::twoStoreyColumn());
    std::ostringstream svg;
    io::writePourViewSvg(svg, run, "F1");
    const auto s = svg.str();
    CHECK(s.find("Pad base F1 (this pour)") != std::string::npos);
    CHECK(s.find("Ground slab") != std::string::npos);
    CHECK(s.find("stroke-dasharray") != std::string::npos);
    CHECK_THROWS(io::writePourViewSvg(svg, run, "nope"));
}

TEST_CASE("Exchange: cast-ins round-trip and come back with their pour") {
    const Model m = examples::twoStoreyColumn();
    const Model back = exchange::modelFromJson(exchange::modelToJson(m));
    CHECK(back.castIns.size() == 3);
    CHECK(back.castIns[0].type == CastInType::Sleeve);
    const std::string result = exchange::resultToJson(runDetailing(m), m);
    CHECK(result.find("\"pour\": \"L1-bayB\"") != std::string::npos);
    CHECK(result.find("\"interactions\"") != std::string::npos);
}
