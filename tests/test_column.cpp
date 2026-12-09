#include <algorithm>
#include <sstream>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"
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

TEST_CASE("EC2 9.5.3(6): bars to tie along a face") {
    // Bars at 100 c/c: corners reach 150, so 200 needs a tie; the furthest bar within 150 of it is 300.
    CHECK((ec2::barsToTie({0, 100, 200, 300, 400}) == std::vector<std::size_t>{3}));
    // 8 bars 0..700: tie 300 (reaches 200..450), then 500 is out of reach: tie 600 (the last corner reaches 550+).
    CHECK((ec2::barsToTie({0, 100, 200, 300, 400, 500, 600, 700}) == std::vector<std::size_t>{3, 6}));
    // 4 bars at 133 c/c: every bar within 150 of a corner.
    CHECK(ec2::barsToTie({0, 133, 267, 400}).empty());
    CHECK(ec2::barsToTie({0, 300}).empty());
}

TEST_CASE("BS 8666: cross-tie with 135 degree hooks (shape 99)") {
    // H8, 300 straight: per hook arc 0.75 pi (16 + 4) = 47.1 + projection max(80, 70) = 80.
    // 300 + 2 x 127.1 = 554.2 -> 555.
    const auto s = bs8666::crossTie(300, 8);
    CHECK(s.code == "99" && s.dims[0] == 555);
}

TEST_CASE("Column: cross-ties restrain middle bars more than 150 mm from a corner") {
    // 600 x 600, 5 H20 per face, H8 links, 40 cover: bars 58 in, 121 c/c (0, 121, 242, 363, 484
    // along a face). The middle bar (242) is 242 from a corner: tie bar 3 (363), one each way.
    Model m = examples::twoStoreyColumn();
    for (auto& e : m.elements)
        if (e.id == "C1") e.box = {{-300, -300, 0}, {300, 300, 6250}};
    auto& c = m.columns[0];
    c.column.b = c.column.h = 600;
    c.design.barDia = 20;
    c.design.linkDia = 8;
    c.design.cover = 40;
    c.design.barsAlongB = c.design.barsAlongH = 5;
    const auto run = runDetailing(m);
    std::vector<const Bar*> ties, links;
    for (const auto& b : run.bars) {
        if (b.id.find("C1-T-") == 0) ties.push_back(&b);
        if (b.id.find("C1-K-") == 0) links.push_back(&b);
    }
    CHECK(!links.empty() && ties.size() == 2 * links.size());
    // Across y beside bar x = -242 + 363 = 121, offset (20 + 8) / 2 = 14; link line to link line
    // (600 - 2 x 44 = 512): 512 + 2 x 127.1 = 766.2 -> 765, shape 99.
    const Bar& t = *ties[0];
    CHECK(t.path[0].x == 135 && t.path[1].x == 135 && t.path[0].y == -256 && t.path[1].y == 256);
    CHECK(t.shape.code == "99" && t.shape.dims[0] == 765);
    CHECK(ties[1]->path[0].y == 135 && ties[1]->path[0].z == links[0]->path[0].z + 16);
    for (const auto& i : run.issues) {
        CHECK(i.message.find("not generated yet") == std::string::npos);
        CHECK(i.key.rfind("bar:", 0) != 0);  // ties clash with nothing
    }
}
