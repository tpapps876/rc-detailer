#include <algorithm>

#include "rcd/detailing/marking.hpp"
#include "rcd/engine.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/io/schedule.hpp"
#include "test_framework.hpp"

using namespace rcd;

namespace {

// Two columns on two separate pads. Pads cast together in one pour; columns cast separately.
Model twoPads() {
    Model m;
    m.elements = {
        {"F1", ElementKind::Pad, {{-900, -900, -600}, {900, 900, 0}}, ""},
        {"F2", ElementKind::Pad, {{5100, -900, -600}, {6900, 900, 0}}, ""},
        {"C1", ElementKind::Column, {{-200, -200, 0}, {200, 200, 3000}}, ""},
        {"C2", ElementKind::Column, {{5800, -200, 0}, {6200, 200, 3000}}, ""},
    };
    m.pourRecipe = {
        CombineOp{{"F1", "F2"}, "Pads", std::nullopt},  // separate elements, one pour
        SequenceOp{"Pads", 1},
        SequenceOp{"C1", 2},
        SequenceOp{"C2", 3},
    };
    ColumnInput c1;
    c1.column = {"C1", "C1", 0, 0, 400, 400, 0, 3000};
    c1.design.barsAlongB = c1.design.barsAlongH = 3;  // 8 bars
    ColumnInput c2 = c1;
    c2.column = {"C2", "C2", 6000, 0, 400, 400, 0, 3000};
    m.columns = {c1, c2};
    return m;
}

const io::ScheduleRow* row(const std::vector<io::ScheduleRow>& rows, const std::string& pour,
                           const std::string& mark) {
    for (const auto& r : rows)
        if (r.pourId == pour && r.mark == mark) return &r;
    return nullptr;
}

}  // namespace

TEST_CASE("Pours: one pour can hold separate, non-touching elements") {
    const auto run = runDetailing(twoPads());
    CHECK(run.pours.size() == 3);
    CHECK(run.pours[0].id == "Pads");
    CHECK(run.pours[0].kind == PourKind::Foundation);
    CHECK(run.pours[0].sourceElements.size() == 2);
    const auto starters = std::count_if(run.bars.begin(), run.bars.end(), [](const Bar& b) {
        return b.role == BarRole::Starter && b.hostPourId == "Pads";
    });
    CHECK(starters == 16);  // both pads' starters cast in the one pour
}

TEST_CASE("Detail group: identical members share marks, cast separately") {
    Model m = twoPads();
    m.detailGroups = {{"G1", "Typical columns", {"C1", "C2"}}};
    const auto run = runDetailing(m);
    for (const auto& b : run.bars) CHECK(b.mark.rfind("G1/", 0) == 0);

    const auto rows = io::buildSchedule(run);
    const auto* starters = row(rows, "Pads", "G1/01");
    CHECK(starters != nullptr);
    if (starters) {
        CHECK(starters->numberOfMembers == 2);
        CHECK(starters->numberInEach == 8);
        CHECK(starters->totalNumber == 16);
        CHECK(starters->memberId == "C1 C2");
    }
    // Columns are cast in different pours: one member per BBS batch.
    const auto* c1Main = row(rows, "C1", "G1/02");
    CHECK(c1Main != nullptr && c1Main->numberOfMembers == 1 && c1Main->totalNumber == 8);
}

TEST_CASE("Detail group: a member that differs keeps its own marks") {
    Model m = twoPads();
    m.columns[1].design.barDia = 25;
    m.detailGroups = {{"G1", "Typical columns", {"C1", "C2"}}};
    const auto run = runDetailing(m);
    CHECK(std::any_of(run.issues.begin(), run.issues.end(), [](const Issue& i) {
        return i.severity == Severity::Warning && i.memberId == "C2";
    }));
    for (const auto& b : run.bars)
        CHECK(b.mark.rfind(b.memberId == "C1" ? "G1/" : "C2/", 0) == 0);
}

TEST_CASE("Detail group: member in two groups is an error") {
    const auto issues = detailing::validateGroups({{"G1", "", {"C1"}}, {"G2", "", {"C1"}}});
    CHECK(issues.size() == 1);
    CHECK(issues[0].severity == Severity::Error);
}

TEST_CASE("Detail group: round-trips through model JSON") {
    Model m = twoPads();
    m.detailGroups = {{"G1", "Typical columns", {"C1", "C2"}}};
    const Model back = exchange::modelFromJson(exchange::modelToJson(m));
    CHECK(back.detailGroups.size() == 1);
    CHECK(back.detailGroups[0].memberIds.size() == 2);
    CHECK(back.elements[0].kind == ElementKind::Pad);
}
