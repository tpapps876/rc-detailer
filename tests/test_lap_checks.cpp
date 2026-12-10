#include <algorithm>
#include <string>

#include "rcd/checks/lap_checks.hpp"
#include "rcd/engine.hpp"
#include "rcd/examples/beam_frame.hpp"
#include "rcd/examples/two_storey_column.hpp"
#include "rcd/examples/wall_slab.hpp"
#include "test_framework.hpp"

using namespace rcd;

namespace {

Bar vertical(const std::string& id, const std::string& mark, double z0, double z1, double x = 0) {
    Bar b;
    b.id = id;
    b.mark = mark;
    b.memberId = "C1";
    b.dia = 20;
    b.path = {{x, 0, z0}, {x, 0, z1}};
    return b;
}

std::vector<Issue> lapIssues(const DetailingRun& run) {
    std::vector<Issue> out;
    for (const auto& i : run.issues)
        if (i.key.rfind("lapfit:", 0) == 0 || i.key.rfind("lapinside:", 0) == 0) out.push_back(i);
    return out;
}

}  // namespace

// Hand check: A 0..1500, B 1000..2500, C 1400..3000 on one line. B and C start at joints 1000 and
// 1400: the stretch is 400, the lap (A over B) 500, so C starts inside the A-B lap.
TEST_CASE("lapFit: three bars at one section when the stretch is shorter than the lap") {
    const std::vector<Bar> bars{vertical("a", "C1/01", 0, 1500), vertical("b", "C1/02", 1000, 2500),
                                vertical("c", "C1/03", 1400, 3000)};
    const auto issues = checks::lapFit(bars);
    CHECK(issues.size() == 1);
    if (issues.empty()) return;
    CHECK(issues[0].severity == Severity::Warning);
    CHECK(issues[0].key == "lapfit:C1/01|C1/02|C1/03");
    CHECK(issues[0].message.find("400 mm, shorter than the 500 mm lap") != std::string::npos);
    CHECK(issues[0].barIds.size() == 3);
    CHECK(issues[0].at && std::abs(issues[0].at->z - 1450) < 1e-9);  // middle of 1400..1500
}

TEST_CASE("lapFit: ordinary laps, bars end to end and other lines are fine") {
    const std::vector<Bar> bars{vertical("a", "C1/01", 0, 1500), vertical("b", "C1/02", 1000, 3000),
                                vertical("c", "C1/03", 2500, 4000), vertical("d", "C1/04", 4000, 5000),
                                vertical("e", "C1/01", 0, 1500, 100), vertical("f", "C1/02", 1000, 3000, 100)};
    CHECK(checks::lapFit(bars).empty());
}

// Hand check: B 1000..1400 lies inside A 0..1500 (a 400 stretch after the joint, 500 lap).
TEST_CASE("lapFit: a bar wholly inside the bar it laps with") {
    const std::vector<Bar> bars{vertical("a", "C1/01", 0, 1500), vertical("b", "C1/02", 1000, 1400)};
    const auto issues = checks::lapFit(bars);
    CHECK(issues.size() == 1);
    if (issues.empty()) return;
    CHECK(issues[0].key == "lapinside:C1/02|C1/01");
    CHECK(issues[0].message.find("C1/02 (400 mm) lies wholly inside") != std::string::npos);
}

// Hand check: column 0..6000 on pad F1, slabs 2750..3000 and 3400..3600, proposed pours. Splices
// at 75, 3075 and 3675 (kicker tops); H20 C32 lap 1050. The lift 3075..3675 is 600 long, so the
// lift 1 bars (to 3075 + 1050 = 4125) pass the 3675 joint: three bars from 3675 to 4125.
TEST_CASE("lapFit: through the engine, a short column lift between two floors") {
    Model m;
    m.elements = {
        {"F1", ElementKind::Foundation, {{-750, -750, -500}, {750, 750, 0}}, ""},
        {"C1", ElementKind::Column, {{-200, -200, 0}, {200, 200, 6000}}, ""},
        {"S1", ElementKind::Slab, {{-2000, -2000, 2750}, {2000, 2000, 3000}}, ""},
        {"S2", ElementKind::Slab, {{-2000, -2000, 3400}, {2000, 2000, 3600}}, ""},
    };
    ColumnInput c;
    c.column = {"C1", "C1", 0, 0, 400, 400, 0, 6000};
    c.design.barDia = 20;
    c.design.barsAlongB = c.design.barsAlongH = 2;
    m.columns.push_back(c);
    m.pourRecipe = proposePours(m);
    const auto run = runDetailing(m);
    CHECK(run.members.at("C1").spliceLevels == (std::vector<double>{75, 3075, 3675}));
    const auto issues = lapIssues(run);
    CHECK(issues.size() == 1);
    if (issues.empty()) return;
    CHECK(issues[0].memberId == "C1");
    CHECK(issues[0].message.find("600 mm, shorter than the 1050 mm lap") != std::string::npos);
    CHECK(issues[0].barIds.size() == 12);  // 4 bar lines x 3 lifts
    CHECK(issues[0].at && std::abs(issues[0].at->z - 3900) < 1e-9);  // middle of 3675..4125

    // Approvable like a clash: the key is stable.
    m.clashRules.approved = {{issues[0].key, "checked: couplers on site"}};
    CHECK(lapIssues(runDetailing(m)).front().severity == Severity::Info);
}

TEST_CASE("lapFit: the examples (with openings and proposed pours too) have no lap findings") {
    Model withOpenings = examples::wallSlab();
    withOpenings.openings = {{"D1", "W1", {{2000, -100, 0}, {3000, 100, 2100}}, ""},
                             {"R1", "S1", {{4000, 1500, 2750}, {4600, 2100, 3000}}, ""}};
    for (auto m : {examples::twoStoreyColumn(), examples::beamFrame(), examples::wallSlab(), withOpenings}) {
        CHECK(lapIssues(runDetailing(m)).empty());
        m.pourRecipe = proposePours(m);
        CHECK(lapIssues(runDetailing(m)).empty());
    }
}
