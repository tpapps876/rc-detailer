#include <algorithm>
#include <sstream>

#include "rcd/engine.hpp"
#include "rcd/examples/wall_slab.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/io/pour_view_svg.hpp"
#include "rcd/io/presentation.hpp"
#include "test_framework.hpp"

using namespace rcd;
using io::PresentationStyle;

namespace {

size_t occurrences(const std::string& s, const std::string& what) {
    size_t n = 0;
    for (auto p = s.find(what); p != std::string::npos; p = s.find(what, p + 1)) ++n;
    return n;
}

std::string pourView(const DetailingRun& run, const io::PresentationSettings& p, io::ViewContext v = {}) {
    std::ostringstream os;
    io::writePourViewSvg(os, run, "L1-bayA", {}, p, v);
    return os.str();
}

}  // namespace

TEST_CASE("Presentation: member > view > sheet > project") {
    io::PresentationSettings s;
    s.project = PresentationStyle::AllBars;
    s.sheets["GA-01"] = PresentationStyle::Typical;
    s.views["pour:F1"] = PresentationStyle::SingleLine;
    s.members["C1"] = PresentationStyle::AllBars;
    CHECK(io::resolveStyle(s, {"pour:L1", ""}, "B1") == PresentationStyle::AllBars);
    CHECK(io::resolveStyle(s, {"pour:L1", "GA-01"}, "B1") == PresentationStyle::Typical);
    CHECK(io::resolveStyle(s, {"pour:F1", "GA-01"}, "B1") == PresentationStyle::SingleLine);
    CHECK(io::resolveStyle(s, {"pour:F1", "GA-01"}, "C1") == PresentationStyle::AllBars);
}

TEST_CASE("Presentation: Typical draws one bar per set with an 'n x mark' range") {
    const auto run = runDetailing(examples::wallSlab());
    io::PresentationSettings all, typical;
    typical.project = PresentationStyle::Typical;
    const auto a = pourView(run, all), t = pourView(run, typical);
    CHECK(occurrences(t, "<polyline") < occurrences(a, "<polyline") / 5);
    CHECK(t.find("22 x S1/01") != std::string::npos);  // B1 set in bay A
}

TEST_CASE("Presentation: SingleLine draws every bar as a hairline") {
    const auto run = runDetailing(examples::wallSlab());
    io::PresentationSettings single;
    single.project = PresentationStyle::SingleLine;
    const auto a = pourView(run, {}), s = pourView(run, single);
    CHECK(occurrences(s, "<polyline") == occurrences(a, "<polyline"));
    CHECK(occurrences(s, "stroke-width='0.8' points") == occurrences(s, "<polyline"));
}

TEST_CASE("Presentation: per-member override inside a Typical view") {
    const auto run = runDetailing(examples::wallSlab());
    io::PresentationSettings p;
    p.project = PresentationStyle::Typical;
    p.members["W1"] = PresentationStyle::AllBars;
    const auto svg = pourView(run, p);
    CHECK(svg.find("x S1/") != std::string::npos);   // slab typical
    CHECK(svg.find("x W1/") == std::string::npos);   // wall drawn in full
}

TEST_CASE("Presentation: round-trips through the model JSON") {
    io::PresentationSettings p;
    p.project = PresentationStyle::SingleLine;
    p.sheets["GA-01"] = PresentationStyle::Typical;
    p.members["W1"] = PresentationStyle::AllBars;
    const auto text = exchange::withPresentation(exchange::modelToJson(examples::wallSlab()), p);
    const auto back = exchange::presentationFromJson(text);
    CHECK(back.project == PresentationStyle::SingleLine);
    CHECK(back.sheets.at("GA-01") == PresentationStyle::Typical);
    CHECK(back.members.at("W1") == PresentationStyle::AllBars);
    CHECK(exchange::modelFromJson(text).walls.size() == 1);  // model unaffected
    CHECK_THROWS(exchange::presentationFromJson(R"({"presentation":{"project":"Fancy"}})"));
}

#include "rcd/examples/two_storey_column.hpp"
#include "rcd/io/drawing_set.hpp"

TEST_CASE("Drawings: default set is one sheet per pour plus the column sheet") {
    const Model m = examples::twoStoreyColumn();
    const auto run = runDetailing(m);
    const auto set = io::defaultDrawingSet(run, m);
    CHECK(set.sheets.size() == 8);  // 7 pours + COLUMNS
    CHECK(set.sheets.front().id == "P1" && set.sheets.front().views[0].id == "pour:F1");
    CHECK(set.sheets.back().id == "COLUMNS" && set.sheets.back().views[0].kind == io::ViewKind::ColumnElevation);
    CHECK(io::validateDrawingSet(set, run, m).empty());
}

TEST_CASE("Drawings: sheet and view styles, validation, JSON round trip") {
    const Model m = examples::twoStoreyColumn();
    const auto run = runDetailing(m);
    io::DrawingSet set{{{"S01", "C1 base", {{"v-f1", io::ViewKind::PourView, "F1"},
                                             {"v-el", io::ViewKind::ColumnElevation, "C1"},
                                             {"v-bad", io::ViewKind::PourView, "NOPE"}}}}};
    const auto problems = io::validateDrawingSet(set, run, m);
    CHECK(problems.size() == 1 && problems[0].find("unknown pour NOPE") != std::string::npos);

    io::PresentationSettings p;
    p.sheets["S01"] = PresentationStyle::Typical;
    p.views["v-el"] = PresentationStyle::SingleLine;
    std::ostringstream os;
    io::writeSheetSvg(os, run, m, set.sheets[0], p);
    const std::string svg = os.str();
    CHECK(occurrences(svg, "<svg ") == 3);                 // the sheet + two drawable views
    CHECK(svg.find("Style: Typical") != std::string::npos);  // the sheet's style
    CHECK(svg.find("8 x C1/01") != std::string::npos);       // pour view drawn Typical (from the sheet)
    CHECK(svg.find("stroke-width='0.8'") != std::string::npos);  // elevation drawn SingleLine (its view)
    CHECK(svg.find("clip-v-f1") != std::string::npos);       // clip ids unique per view

    const std::string json = exchange::withDrawingSet(exchange::modelToJson(m), set);
    const auto back = exchange::drawingSetFromJson(json);
    CHECK(back && back->sheets.size() == 1 && back->sheets[0].views[1].kind == io::ViewKind::ColumnElevation);
    CHECK(!exchange::drawingSetFromJson(exchange::modelToJson(m)));  // absent -> default set
}

#include "rcd/examples/beam_frame.hpp"
#include "rcd/io/svg_elevation.hpp"

TEST_CASE("Drawings: beam and wall elevations") {
    // Default sets gain BEAMS / WALLS sheets.
    const Model beamModel = examples::beamFrame();
    const auto beamRun = runDetailing(beamModel);
    const auto beamSet = io::defaultDrawingSet(beamRun, beamModel);
    CHECK(beamSet.sheets.back().id == "BEAMS" && beamSet.sheets.back().views[0].kind == io::ViewKind::BeamElevation);

    const Model wallModel = examples::wallSlab();
    const auto wallRun = runDetailing(wallModel);
    const auto wallSet = io::defaultDrawingSet(wallRun, wallModel);
    CHECK(wallSet.sheets.back().id == "WALLS" && wallSet.sheets.back().views[0].target == "W1");

    // Every B1 bar is drawn; a wall shows its near face only (bars on the lower-y side).
    std::ostringstream b;
    io::writeMemberElevationSvg(b, beamRun, beamModel, "B1");
    const auto b1 = std::count_if(beamRun.bars.begin(), beamRun.bars.end(), [](const Bar& x) { return x.memberId == "B1"; });
    CHECK(b.str().find("Beam B1 elevation") != std::string::npos);
    CHECK(occurrences(b.str(), "<polyline") == static_cast<size_t>(b1));

    std::ostringstream w;
    io::writeMemberElevationSvg(w, wallRun, wallModel, "W1");
    const auto nearFace = std::count_if(wallRun.bars.begin(), wallRun.bars.end(), [](const Bar& x) {
        return x.memberId == "W1" && x.path[longestVerticalSegment(x.path)].y < 0;
    });
    CHECK(nearFace > 0);
    CHECK(occurrences(w.str(), "<polyline") == static_cast<size_t>(nearFace));

    // Kind must match the member; a column is not a beam/wall elevation target.
    io::DrawingSet bad{{{"S", "bad", {{"v", io::ViewKind::BeamElevation, "W1"}}}}};
    CHECK(io::validateDrawingSet(bad, wallRun, wallModel).size() == 1);
    bool threw = false;
    try {
        std::ostringstream o;
        io::writeMemberElevationSvg(o, beamRun, beamModel, "C1");
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);
}

#include <nlohmann/json.hpp>

TEST_CASE("Drawings: view regions frame the target for host apps") {
    const Model m = examples::beamFrame();
    const auto run = runDetailing(m);
    // B1 box (-200,-150,2400)-(6200,150,3000), grown 500 along its length and 300 above/below,
    // looking across its thickness (Y).
    const auto beam = io::viewRegion({"v", io::ViewKind::BeamElevation, "B1"}, run, m);
    CHECK(beam && beam->lookAlong == Axis::Y);
    CHECK(beam->box.min.x == -700 && beam->box.max.x == 6700);
    CHECK(beam->box.min.z == 2100 && beam->box.max.z == 3300);
    CHECK(beam->box.min.y == -150 && beam->box.max.y == 150);
    CHECK(!io::viewRegion({"v", io::ViewKind::BeamElevation, "NOPE"}, run, m));
}

TEST_CASE("Drawings: result JSON carries sheets, view regions, styles and typical bars") {
    const Model m = examples::beamFrame();
    const auto run = runDetailing(m);
    io::DrawingSet set{{{"S01", "B1", {{"v-b1", io::ViewKind::BeamElevation, "B1"},
                                       {"v-bad", io::ViewKind::BeamElevation, "NOPE"}}}}};
    io::PresentationSettings p;
    p.sheets["S01"] = PresentationStyle::Typical;
    p.members["B1"] = PresentationStyle::SingleLine;
    const auto j = nlohmann::json::parse(exchange::resultToJson(run, m, set, p));

    const auto& views = j.at("drawings").at("sheets").at(0).at("views");
    CHECK(views.size() == 1);  // the unknown target is dropped
    CHECK(views[0].at("style") == "Typical" && views[0].at("lookAlong") == "Y");
    CHECK(views[0].at("box").at("min").at(0) == -700.0);
    CHECK(j.at("memberStyles").at("B1") == "SingleLine");

    // One typical bar per (member, mark, pour) set.
    std::vector<const Bar*> all;
    for (const auto& b : run.bars) all.push_back(&b);
    const auto typical = std::count_if(j.at("bars").begin(), j.at("bars").end(),
                                       [](const nlohmann::json& b) { return b.at("typical").get<bool>(); });
    CHECK(typical == static_cast<std::ptrdiff_t>(io::typicalSets(all).size()));
}
