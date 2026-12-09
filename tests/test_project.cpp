#include <stdexcept>

#include "rcd/examples/two_storey_column.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/project/project_file.hpp"
#include "test_framework.hpp"

using namespace rcd;
using project::BarRecord;
using project::ProjectFile;
using project::RunRecord;

namespace {

RunRecord runOf(std::vector<BarRecord> bars) {
    RunRecord r;
    r.bars = std::move(bars);
    return r;
}

}  // namespace

TEST_CASE("Project: compare runs by bar id (added, changed, removed, marks to revise)") {
    const auto before = runOf({{"a", "M1", "P1", "s1"}, {"b", "M2", "P1", "s2"}, {"c", "M3", "P2", "s3"}});
    const auto after = runOf({{"a", "M1", "P1", "s1"}, {"b", "M2", "P1", "s2x"}, {"d", "M4", "P2", "s4"}});
    const auto c = project::compareRuns(before, after);
    CHECK(c.added == std::vector<std::string>{"d"});
    CHECK(c.changed == std::vector<std::string>{"b"});
    CHECK(c.removed == std::vector<std::string>{"c"});
    CHECK((c.marks == std::vector<std::string>{"M2", "M3", "M4"}));
    CHECK(project::compareRuns(after, after).empty());

    // Same bar, new mark only (e.g. renumbered): changed, and both marks need revising.
    const auto renumbered = runOf({{"a", "M9", "P1", "s1"}});
    const auto r = project::compareRuns(runOf({{"a", "M1", "P1", "s1"}}), renumbered);
    CHECK(r.changed == std::vector<std::string>{"a"});
    CHECK((r.marks == std::vector<std::string>{"M1", "M9"}));
}

TEST_CASE("Project: file stores the model and runs with keys and bars") {
    auto p = ProjectFile::open(":memory:", true);
    CHECK(!p.model().has_value());
    CHECK(!p.lastRun().has_value());
    const std::string json = exchange::modelToJson(examples::twoStoreyColumn());
    p.setModel(json);
    CHECK(p.model() == json);
    CHECK_THROWS(p.setModel("{\"schema\":\"not-a-model\"}"));
    CHECK(p.model() == json);  // a refused model leaves the stored one

    RunRecord first = runOf({{"b1", "01", "P1", "aa"}, {"b2", "02", "P1", "bb"}});
    first.at = "2026-12-08T10:00:00Z";
    first.errors = 1;
    first.openKeys = {"bar:01|02", "cover:02"};
    RunRecord second = runOf({{"b1", "01", "P1", "aa"}});
    second.at = "2026-12-08T11:00:00Z";
    second.note = "moved joint";
    CHECK(p.addRun(first) == 1);
    CHECK(p.addRun(second) == 2);

    const auto all = p.runs();
    CHECK(all.size() == 2);
    CHECK(all[0].id == 1 && all[0].errors == 1 && all[0].bars.size() == 2);
    CHECK((all[0].openKeys == std::vector<std::string>{"bar:01|02", "cover:02"}));
    CHECK(all[0].bars[1].mark == "02" && all[0].bars[1].signature == "bb");
    const auto last = p.lastRun();
    CHECK(last && last->id == 2 && last->note == "moved joint" && last->openKeys.empty());
    CHECK(p.run(1) && p.run(1)->at == "2026-12-08T10:00:00Z");
    CHECK(!p.run(3).has_value());
    CHECK(project::compareRuns(all[0], all[1]).removed == std::vector<std::string>{"b2"});
}

TEST_CASE("Project: opening something that is not a project file throws") {
    CHECK_THROWS(ProjectFile::open(":memory:"));  // no tables, not created
}

TEST_CASE("Project: recordOf a real run; a link size change revises every column bar") {
    Model m = examples::twoStoreyColumn();
    const auto run = runDetailing(m);
    const auto rec = project::recordOf(run, "t");
    CHECK(rec.bars.size() == run.bars.size());
    CHECK(rec.errors == 0);
    CHECK(project::compareRuns(rec, project::recordOf(runDetailing(m), "t")).empty());  // deterministic

    // H8 -> H10 links: links change size and the main bars move in 2 mm (cover to main = 40 + link).
    m.columns[0].design.linkDia = 10;
    const auto c = project::compareRuns(rec, project::recordOf(runDetailing(m), "t"));
    CHECK(c.added.empty() && c.removed.empty());
    CHECK(c.changed.size() == run.bars.size());
}
