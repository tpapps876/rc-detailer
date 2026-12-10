#include <algorithm>
#include <string>
#include <tuple>

#include <nlohmann/json.hpp>

#include "rcd/engine.hpp"
#include "rcd/examples/beam_frame.hpp"
#include "rcd/examples/two_storey_column.hpp"
#include "rcd/examples/wall_slab.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/hosting/pour_builder.hpp"
#include "rcd/hosting/pour_proposal.hpp"
#include "rcd_capi.h"
#include "test_framework.hpp"

using namespace rcd;

namespace {

const Pour* find(const std::vector<Pour>& pours, const std::string& id) {
    const auto it = std::find_if(pours.begin(), pours.end(), [&](const Pour& p) { return p.id == id; });
    return it == pours.end() ? nullptr : &*it;
}

std::vector<std::string> order(const std::vector<Pour>& pours) {
    std::vector<std::string> ids;
    for (const auto& p : pours) ids.push_back(p.id);
    return ids;
}

bool hasSource(const Pour& p, const std::string& element) {
    return std::find(p.sourceElements.begin(), p.sourceElements.end(), element) != p.sourceElements.end();
}

}  // namespace

// Hand check (two storey column example): F1 base -600..0, C1 0..6250, ground slab GF 0..200,
// S1 2750..3000, S2 6000..6250. C1 sits in GF from 0 to 200, its kicker 200..275 is cast with GF;
// lift 1 is 275..2750 (S1 soffit); node 2750..3000 + kicker to 3075 with S1; lift 2 3075..6000;
// the head 6000..6250 with S2. F1 gets no kicker (the ground slab owns the column base).
TEST_CASE("proposePours: floors, column nodes, kickers and lifts by level") {
    const auto elements = examples::twoStoreyColumn().elements;
    const auto pours = hosting::buildPours(elements, hosting::proposePours(elements));

    CHECK((order(pours) == std::vector<std::string>{"F1", "L1", "C1-lift1", "L2", "C1-lift2", "L3"}));
    const Pour* lift1 = find(pours, "C1-lift1");
    const Pour* lift2 = find(pours, "C1-lift2");
    const Pour* l1 = find(pours, "L1");
    const Pour* l2 = find(pours, "L2");
    const Pour* l3 = find(pours, "L3");
    CHECK(lift1 && lift2 && l1 && l2 && l3);
    if (!(lift1 && lift2 && l1 && l2 && l3)) return;
    CHECK_NEAR(lift1->solid.bounds().min.z, 275, 1e-9);
    CHECK_NEAR(lift1->solid.bounds().max.z, 2750, 1e-9);
    CHECK_NEAR(lift2->solid.bounds().min.z, 3075, 1e-9);
    CHECK_NEAR(lift2->solid.bounds().max.z, 6000, 1e-9);
    CHECK(lift1->kind == PourKind::Vertical);
    CHECK(l2->kind == PourKind::Horizontal);
    CHECK(hasSource(*l1, "GF") && hasSource(*l1, "C1"));
    CHECK(hasSource(*l2, "S1") && hasSource(*l2, "C1"));
    CHECK(hasSource(*l3, "S2") && hasSource(*l3, "C1"));
    CHECK(lift1->name == "C1 lift 1 (+275 to +2750)");
    CHECK(l2->name == "Floor 2 (+3000)");
    CHECK(find(pours, "F1")->name == "Base F1");
    // Column concrete is all cast: lifts 2475 + 2925, nodes and kickers 275 + 325 + 250 = 6250.
    double column = 0;
    for (const auto& p : pours)
        for (const auto& piece : p.solid.pieces())
            if (std::abs(piece.bounds().max.x - 200) < 1e-9 && std::abs(piece.bounds().min.x + 200) < 1e-9)
                column += piece.bounds().max.z - piece.bounds().min.z;
    CHECK_NEAR(column, 6250, 1e-6);
}

// Hand check (beam frame): columns 0..3000, beam B1 2400..3000 and slab S1 2750..3000 are one
// floor. Each column is split at the beam soffit (2400, the deepest touching member) and its head
// is cast with the floor; no kicker (nothing above the floor).
TEST_CASE("proposePours: column lift stops at the deepest beam soffit") {
    const auto elements = examples::beamFrame().elements;
    const auto pours = hosting::buildPours(elements, hosting::proposePours(elements));
    CHECK((order(pours) == std::vector<std::string>{"C1-lift1", "C2-lift1", "L1"}));
    CHECK_NEAR(find(pours, "C1-lift1")->solid.bounds().max.z, 2400, 1e-9);
    const Pour* l1 = find(pours, "L1");
    CHECK(l1 && hasSource(*l1, "B1") && hasSource(*l1, "S1") && hasSource(*l1, "C2"));
}

// Hand check: wall 0..8000 on base F (top 0): kicker 0..75 with the base; 7925 left in
// ceil(7925 / 3500) = 3 equal lifts of 2641.67: joints at 2716.67 and 5358.33.
TEST_CASE("proposePours: long walls get equal lifts, base gets the kicker") {
    const std::vector<ConcreteElement> elements{
        {"F", ElementKind::Foundation, {{-500, -500, -500}, {5500, 700, 0}}, ""},
        {"W", ElementKind::Wall, {{0, 0, 0}, {5000, 200, 8000}}, ""},
    };
    const auto pours = hosting::buildPours(elements, hosting::proposePours(elements));
    CHECK((order(pours) == std::vector<std::string>{"F", "W-lift1", "W-lift2", "W-lift3"}));
    CHECK_NEAR(find(pours, "F")->solid.bounds().max.z, 75, 1e-9);
    CHECK(find(pours, "F")->kind == PourKind::Foundation);
    CHECK_NEAR(find(pours, "W-lift1")->solid.bounds().max.z, 75 + 7925.0 / 3, 1e-6);
    CHECK_NEAR(find(pours, "W-lift2")->solid.bounds().max.z, 75 + 2 * 7925.0 / 3, 1e-6);

    hosting::PourRules rules;
    rules.kickerHeight = 0;
    rules.maxWallLift = 10000;
    const auto one = hosting::buildPours(elements, hosting::proposePours(elements, rules));
    CHECK((order(one) == std::vector<std::string>{"F", "W-lift1"}));
    CHECK_NEAR(find(one, "W-lift1")->solid.bounds().min.z, 0, 1e-9);
}

TEST_CASE("proposePours: long ids (Revit UniqueIds) get short pour ids") {
    const std::string col = "a1b2c3d4-0000-1111-2222-333344445555-0004f2a1";
    const std::string slab = "a1b2c3d4-0000-1111-2222-333344445555-0004f2b7";
    const std::vector<ConcreteElement> elements{
        {col, ElementKind::Column, {{0, 0, 0}, {300, 300, 3000}}, ""},
        {slab, ElementKind::Slab, {{-2000, -2000, 2750}, {2000, 2000, 3000}}, ""},
    };
    const auto pours = hosting::buildPours(elements, hosting::proposePours(elements));
    CHECK((order(pours) == std::vector<std::string>{"C1-lift1", "L1"}));
    CHECK(find(pours, "C1-lift1")->sourceElements.front() == col);
}

TEST_CASE("proposePours: settings come from the company standard") {
    DetailingStandard s;
    CHECK_NEAR(hosting::PourRules::from(s).kickerHeight, 75, 1e-9);
    s.kickerHeight = 100;
    s.maxWallLift = 3000;
    const auto r = hosting::PourRules::from(s);
    CHECK_NEAR(r.kickerHeight, 100, 1e-9);
    CHECK_NEAR(r.maxWallLift, 3000, 1e-9);
}

TEST_CASE("proposePours: the examples detail with the proposed recipe") {
    for (auto m : {examples::twoStoreyColumn(), examples::beamFrame(), examples::wallSlab()}) {
        m.pourRecipe = proposePours(m);
        const auto run = runDetailing(m);
        CHECK(!run.pours.empty());
        CHECK(!run.bars.empty());
        CHECK(std::none_of(run.issues.begin(), run.issues.end(),
                           [](const Issue& i) { return i.severity == Severity::Error; }));
    }
    // Two storey column: its foot (0..275) is cast with the ground slab and kicker, so its bars
    // start at 275, and splice again on the L1 kicker at 3075.
    auto column = examples::twoStoreyColumn();
    column.pourRecipe = proposePours(column);
    CHECK(runDetailing(column).members.at("C1").spliceLevels == (std::vector<double>{275, 3075}));
    // Wall W1 on strip footing F1 (top 0): its verticals start on the 75 mm kicker.
    auto wall = examples::wallSlab();
    wall.pourRecipe = proposePours(wall);
    CHECK(runDetailing(wall).members.at("W1").spliceLevels == std::vector<double>{75});
}

TEST_CASE("proposePours: through JSON and the C API (rcd.recipe/1), standard settings honoured") {
    Model m = examples::twoStoreyColumn();
    m.standard.kickerHeight = 100;
    char* recipe = nullptr;
    char* log = nullptr;
    CHECK(rcd_propose_pours(exchange::modelToJson(m).c_str(), &recipe, &log) == RCD_OK);
    const auto j = nlohmann::json::parse(recipe);
    CHECK(j["schema"] == "rcd.recipe/1");
    // The recipe replays as a model's own: lift 1 now starts on the 100 mm kicker (200 + 100).
    auto doc = nlohmann::json::parse(exchange::modelToJson(m));
    doc["pourRecipe"] = j["pourRecipe"];
    const auto pours = runDetailing(exchange::modelFromJson(doc.dump())).pours;
    CHECK_NEAR(find(pours, "C1-lift1")->solid.bounds().min.z, 300, 1e-9);
    bool logged = false;
    const auto records = nlohmann::json::parse(log)["records"];
    for (const auto& r : records)
        if (r["stage"] == "propose pours" && r["message"] == "done") logged = true;
    CHECK(logged);
    rcd_free(recipe);
    rcd_free(log);

    CHECK(rcd_propose_pours("{oops", &recipe, nullptr) == RCD_FORMAT_ERROR);
    CHECK(nlohmann::json::parse(recipe).contains("error"));
    rcd_free(recipe);
}

// Hand check: storey columns C1a 0..3000 and C1b 3000..6000 on pad F1 (top 0), slab S1 2750..3000.
// Proposed: kicker 0..75 cast with F1, kicker 3000..3075 cast with floor L1. So C1a's bars start
// at 75 (starters in F1 up to 75 + lap 1050 = 1125, H20 C32) and C1b's at 3075 (starters in L1
// up to 4125): laps sit above the kickers, not at the slab top.
TEST_CASE("proposePours: vertical bars start above kickers cast with the base or floor") {
    Model m;
    m.elements = {
        {"F1", ElementKind::Foundation, {{-750, -750, -500}, {750, 750, 0}}, ""},
        {"C1a", ElementKind::Column, {{-200, -200, 0}, {200, 200, 3000}}, ""},
        {"S1", ElementKind::Slab, {{-2000, -2000, 2750}, {2000, 2000, 3000}}, ""},
        {"C1b", ElementKind::Column, {{-200, -200, 3000}, {200, 200, 6000}}, ""},
    };
    for (const auto& [id, z0, z1] : {std::tuple{"C1a", 0.0, 3000.0}, std::tuple{"C1b", 3000.0, 6000.0}}) {
        ColumnInput c;
        c.column = {id, id, 0, 0, 400, 400, z0, z1};
        c.design.barDia = 20;
        c.design.barsAlongB = c.design.barsAlongH = 2;
        m.columns.push_back(c);
    }
    m.pourRecipe = proposePours(m);
    const auto run = runDetailing(m);
    CHECK(run.members.at("C1a").spliceLevels == std::vector<double>{75});
    CHECK(run.members.at("C1b").spliceLevels == std::vector<double>{3075});
    CHECK_NEAR(run.members.at("C1a").lapLength, 1050, 1e-9);
    auto starterTop = [&](const std::string& member, const std::string& pour) {
        for (const auto& b : run.bars)
            if (b.memberId == member && b.role == BarRole::Starter) {
                CHECK(b.hostPourId == pour);
                return b.path.back().z;
            }
        return -1.0;
    };
    CHECK_NEAR(starterTop("C1a", "F1"), 1125, 1e-9);
    CHECK_NEAR(starterTop("C1b", "L1"), 4125, 1e-9);
}
