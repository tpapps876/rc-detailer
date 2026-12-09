// The engineer's edits to generated bars (Model::barOverrides): remove, move, change size.
#include <algorithm>

#include "rcd/codes/bs8666.hpp"
#include "rcd/detailing/clash_resolver.hpp"
#include "rcd/detailing/overrides.hpp"
#include "rcd/engine.hpp"
#include "rcd/examples/two_storey_column.hpp"
#include "rcd/exchange/json_io.hpp"
#include "test_framework.hpp"

using namespace rcd;
using namespace rcd::detailing;

namespace {

Bar bar(const std::string& id, const std::string& member, int dia, std::vector<Vec3> path, BarShape shape = {}) {
    Bar b;
    b.id = b.mark = id;
    b.memberId = member;
    b.dia = dia;
    b.path = std::move(path);
    b.shape = shape.code.empty() ? bs8666::shapeFromPath(b.path, dia) : shape;
    return b;
}

BarOverride edit(const std::string& id, BarEdit e, Vec3 offset = {}, int dia = 0) { return {id, e, offset, dia, ""}; }

const Bar* find(const std::vector<Bar>& bars, const std::string& id) {
    const auto it = std::find_if(bars.begin(), bars.end(), [&](const Bar& b) { return b.id == id; });
    return it == bars.end() ? nullptr : &*it;
}

}  // namespace

TEST_CASE("Overrides: standard bar sizes (BS 8666 Table 2)") {
    CHECK(bs8666::standardSize(6) && bs8666::standardSize(16) && bs8666::standardSize(50));
    CHECK(!bs8666::standardSize(14) && !bs8666::standardSize(18) && !bs8666::standardSize(0));
}

TEST_CASE("Overrides: move, remove and resize") {
    std::vector<Bar> bars{bar("A", "S1", 12, {{0, 0, 0}, {1000, 0, 0}}),
                          bar("B", "S1", 12, {{0, 0, 0}, {1000, 0, 0}, {1000, 0, 500}}),
                          bar("C", "S1", 12, {{0, 200, 0}, {1000, 200, 0}})};
    const auto issues = applyOverrides(bars, {edit("A", BarEdit::Move, {0, 0, 25}), edit("C", BarEdit::Remove),
                                              edit("B", BarEdit::Diameter, {}, 16)});
    CHECK(bars.size() == 2 && !find(bars, "C"));
    // Move: the whole bar, z 0 -> 25.
    CHECK(bars[0].path[0].z == 25 && bars[0].path[1].z == 25 && bars[0].path[1].x == 1000 && bars[0].userEdited);
    // L-bar H12 -> H16 on the same centreline: legs 1000 + 16/2 = 1008 -> 1010, 500 + 8 = 508 -> 510.
    CHECK(bars[1].dia == 16 && bars[1].shape.code == "11" && bars[1].shape.dims[0] == 1010 &&
          bars[1].shape.dims[1] == 510 && bars[1].userEdited);
    CHECK(issues.size() == 3);
    CHECK(std::all_of(issues.begin(), issues.end(), [](const Issue& i) { return i.severity == Severity::Info; }));
    CHECK(issues[0].message == "Bar A moved (0, 0, 25) by the engineer");
}

TEST_CASE("Overrides: a closed link grows by the change in size") {
    // 51 at H8: A 400, B 250. H16 on the same centreline: 408 -> 410, 258 -> 260; C = 10 x 16 = 160.
    std::vector<Bar> bars{bar("L", "C1", 8, {{0, 0, 0}, {1, 0, 0}}, bs8666::closedLink(400, 250, 8))};
    applyOverrides(bars, {edit("L", BarEdit::Diameter, {}, 16)});
    CHECK(bars[0].shape.code == "51" && bars[0].shape.dims[0] == 410 && bars[0].shape.dims[1] == 260 &&
          bars[0].shape.dims[2] == 160 && bars[0].dia == 16);
}

TEST_CASE("Overrides: non-standard sizes, other shapes and stale overrides are reported") {
    std::vector<Bar> bars{bar("A", "S1", 12, {{0, 0, 0}, {1000, 0, 0}}),
                          bar("T", "C1", 10, {{0, 0, 0}, {300, 0, 0}}, bs8666::crossTie(300, 10))};
    const auto issues = applyOverrides(bars, {edit("A", BarEdit::Diameter, {}, 14), edit("T", BarEdit::Diameter, {}, 12),
                                              edit("GONE", BarEdit::Remove)});
    CHECK(issues.size() == 3);
    // H14 is not a standard size: not applied.
    CHECK(issues[0].severity == Severity::Warning && bars[0].dia == 12 && !bars[0].userEdited);
    // Shape 99 keeps its dimensions, with a warning to check the schedule.
    CHECK(issues[1].severity == Severity::Warning && bars[1].dia == 12 &&
          bars[1].shape.dims[0] == bs8666::crossTie(300, 10).dims[0]);
    CHECK(issues[2].severity == Severity::Warning && issues[2].message.find("stale") != std::string::npos);
}

TEST_CASE("Overrides: the clash resolver leaves an edited bar where the engineer put it") {
    // As the beam/slab case in test_junctions: beam H20 at z 60 (rank 2), slab H12 at z 70 (rank 1),
    // 10 apart, need 16. Normally the slab bar moves; edited, the beam bar moves instead.
    const checks::Concrete c{{Box3{{0, 0, 0}, {1000, 300, 400}}}, {}};
    const std::map<std::string, double> covers{{"B1", 30}, {"S1", 25}};
    const std::map<std::string, int> rank{{"B1", 2}, {"S1", 1}};
    std::vector<Bar> bars{bar("B", "B1", 20, {{40, 150, 60}, {960, 150, 60}}),
                          bar("S", "S1", 12, {{500, 40, 70}, {500, 260, 70}})};
    bars[1].userEdited = true;
    const auto notes = resolveClashes(bars, {}, c, covers, rank);
    CHECK(notes.size() == 1 && notes[0].message.find("bar B ") != std::string::npos);
    CHECK(bars[1].path[0].z == 70 && bars[1].path[1].z == 70);
    CHECK(checks::barClashes(bars).empty());
    // Both edited: nothing moves, the clash stays for the checks.
    bars = {bar("B", "B1", 20, {{40, 150, 60}, {960, 150, 60}}), bar("S", "S1", 12, {{500, 40, 70}, {500, 260, 70}})};
    bars[0].userEdited = bars[1].userEdited = true;
    CHECK(resolveClashes(bars, {}, c, covers, rank).empty() && checks::barClashes(bars).size() == 1);
}

TEST_CASE("Overrides: the engine applies them and they round-trip through the JSON") {
    Model m = examples::twoStoreyColumn();
    const auto before = runDetailing(m);
    const Bar& first = before.bars.front();
    const Bar& last = before.bars.back();
    m.barOverrides = {edit(first.id, BarEdit::Move, {0, 0, 10}), edit(last.id, BarEdit::Remove)};
    m.barOverrides[0].note = "TP: clear of the duct";
    const Model back = exchange::modelFromJson(exchange::modelToJson(m));
    CHECK(back.barOverrides.size() == 2 && back.barOverrides[0].offset.z == 10 &&
          back.barOverrides[0].note == "TP: clear of the duct" && back.barOverrides[1].edit == BarEdit::Remove);
    const auto after = runDetailing(back);
    CHECK(after.bars.size() == before.bars.size() - 1 && !find(after.bars, last.id));
    const Bar* moved = find(after.bars, first.id);
    CHECK(moved && moved->userEdited && moved->path[0].z == first.path[0].z + 10);
    CHECK(exchange::resultToJson(after, back).find("\"edited\": true") != std::string::npos);
    // A diameter edit without a size is rejected.
    CHECK_THROWS(exchange::modelFromJson(R"({"barOverrides": [{"bar": "X", "edit": "diameter"}]})"));
}
