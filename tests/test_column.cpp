#include <algorithm>
#include <sstream>

#include "rcd/detailing/column_detailer.hpp"
#include "rcd/engine.hpp"
#include "rcd/hosting/pour_builder.hpp"
#include "rcd/examples/two_storey_column.hpp"
#include "rcd/io/schedule.hpp"
#include "test_framework.hpp"

using namespace rcd;

namespace {

std::vector<const Bar*> barsIn(const DetailingRun& run, const std::string& pour, BarRole role) {
    std::vector<const Bar*> out;
    for (const auto& b : run.bars)
        if (b.hostPourId == pour && b.role == role) out.push_back(&b);
    return out;
}

bool hasErrors(const DetailingRun& run) {
    return std::any_of(run.issues.begin(), run.issues.end(),
                       [](const Issue& i) { return i.severity == Severity::Error; });
}

}  // namespace

TEST_CASE("Example: pours built from break planes and combines") {
    const Model m = examples::twoStoreyColumn();
    const auto pours = hosting::buildPours(m.elements, m.pourRecipe);
    CHECK(pours.size() == 7);
    CHECK(pours.front().id == "F1");
    CHECK(std::any_of(pours.begin(), pours.end(), [](const Pour& p) {
        return p.id == "L1-bayA" && p.kind == PourKind::Horizontal;
    }));
}

TEST_CASE("Column: splice levels come from the pours") {
    const Model m = examples::twoStoreyColumn();
    const auto lv = detailing::spliceLevels(m.columns[0].column, hosting::buildPours(m.elements, m.pourRecipe));
    CHECK(lv.size() == 2);
    CHECK_NEAR(lv[0], 0, 1e-9);
    CHECK_NEAR(lv[1], 3000, 1e-9);  // top of L1 slab bay A, not the column element
}

TEST_CASE("Column: bars are hosted by the pour they are cast in") {
    const Model m = examples::twoStoreyColumn();
    const auto run = runDetailing(m);
    CHECK(!hasErrors(run));

    const auto starters = barsIn(run, "F1", BarRole::Starter);
    CHECK(starters.size() == 8);
    CHECK(starters[0]->projectsInto == "C1-lift1");
    CHECK_NEAR(starters[0]->projection, 1050, 1.0);  // lap above the base

    const auto lift1 = barsIn(run, "C1-lift1", BarRole::Main);
    CHECK(lift1.size() == 8);
    CHECK(lift1[0]->projectsInto == "L1-bayA");
    CHECK(lift1[0]->shape.dims[0] == 4050);  // 3000 + 1050 lap

    const auto lift2 = barsIn(run, "C1-lift2", BarRole::Main);
    CHECK(lift2.size() == 8);

    // Bay B never touches the column.
    CHECK(std::none_of(run.bars.begin(), run.bars.end(),
                       [](const Bar& b) { return b.hostPourId == "L1-bayB"; }));
}

TEST_CASE("Column: links in the slab depth belong to the slab pour") {
    const auto run = runDetailing(examples::twoStoreyColumn());
    const auto headLinks = barsIn(run, "L1-bayA", BarRole::Link);
    CHECK(!headLinks.empty());
    for (const auto* l : headLinks) {
        CHECK(l->path[0].z > 2750);
        CHECK(l->path[0].z < 3000);
    }
}

TEST_CASE("Column: laps meet EC2 l0 and link spacing is reduced in lap zones") {
    const auto run = runDetailing(examples::twoStoreyColumn());
    CHECK_NEAR(run.members.at("C1").lapLength, 1050, 1e-9);

    std::vector<double> zs;
    for (const auto& b : run.bars)
        if (b.role == BarRole::Link) zs.push_back(b.path[0].z);
    std::sort(zs.begin(), zs.end());
    double maxGap = 0, maxGapInLap = 0;
    for (size_t i = 1; i < zs.size(); ++i) {
        const double g = zs[i] - zs[i - 1];
        maxGap = std::max(maxGap, g);
        if (zs[i] > 3000 && zs[i] < 4050) maxGapInLap = std::max(maxGapInLap, g);
    }
    CHECK(maxGap <= 400 + 1e-9);
    CHECK(maxGapInLap <= 240 + 25 + 1e-9);  // 0.6 x 400, plus joint nudge
}

TEST_CASE("Column: lap check catches a short lap") {
    Bar lo, hi;
    lo.id = "lo";
    lo.path = {{0, 0, 0}, {0, 0, 1500}};
    hi.id = "hi";
    hi.path = {{0, 0, 1000}, {0, 0, 4000}};
    CHECK(detailing::checkLaps({lo, hi}, 1050).size() == 1);
    CHECK(detailing::checkLaps({lo, hi}, 500).empty());
}

TEST_CASE("Schedule: one BBS batch per pour, marks shared") {
    const auto run = runDetailing(examples::twoStoreyColumn());
    const auto rows = io::buildSchedule(run);
    CHECK(!rows.empty());
    CHECK(rows.front().pourId == "F1");
    CHECK(rows.front().shapeCode == "11");
    CHECK(rows.front().totalNumber == 8);
    CHECK(std::is_sorted(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
        return a.pourSequence < b.pourSequence;
    }));
    std::ostringstream csv;
    io::writeScheduleCsv(csv, rows);
    CHECK(csv.str().find("C1/01") != std::string::npos);
}

TEST_CASE("Export host: column links in the slab head stay on the column element") {
    const auto run = runDetailing(examples::twoStoreyColumn());
    for (const auto& b : run.bars) {
        if (b.role == BarRole::Starter) CHECK(b.sourceElementId == "F1");  // follows its pour
        else CHECK(b.sourceElementId == "C1");                              // incl. links in slab heads
    }
}
