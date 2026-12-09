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

namespace {
const io::SheetDef* sheetOf(const io::DrawingSet& set, const std::string& id) {
    for (const auto& s : set.sheets)
        if (s.id == id) return &s;
    return nullptr;
}
}  // namespace

TEST_CASE("Drawings: default set is one sheet per pour plus the column sheet") {
    const Model m = examples::twoStoreyColumn();
    const auto run = runDetailing(m);
    const auto set = io::defaultDrawingSet(run, m);
    CHECK(set.sheets.size() == 9);  // 7 pours + COLUMNS + SECTIONS (no slabs)
    CHECK(set.sheets.front().id == "P1" && set.sheets.front().views[0].id == "pour:F1");
    CHECK(set.sheets[7].id == "COLUMNS" && set.sheets[7].views[0].kind == io::ViewKind::ColumnElevation);
    CHECK(set.sheets.back().id == "SECTIONS" && set.sheets.back().views[0].id == "section:C1");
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
    const auto* beams = sheetOf(beamSet, "BEAMS");
    CHECK(beams && beams->views[0].kind == io::ViewKind::BeamElevation);

    const Model wallModel = examples::wallSlab();
    const auto wallRun = runDetailing(wallModel);
    const auto wallSet = io::defaultDrawingSet(wallRun, wallModel);
    const auto* walls = sheetOf(wallSet, "WALLS");
    CHECK(walls && walls->views[0].target == "W1");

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

TEST_CASE("Drawings: beam and column sections") {
    const Model m = examples::beamFrame();
    const auto run = runDetailing(m);
    auto memberBars = [](const std::vector<const Bar*>& bars, const std::string& id, BarRole role) {
        return std::count_if(bars.begin(), bars.end(), [&](const Bar* b) { return b->memberId == id && b->role == role; });
    };

    // B1 mid-span: 3H20 bottom + 2H16 top cut as dots, one link projected.
    const auto beamCut = io::sectionCut({"s", io::ViewKind::Section, "B1"}, run, m);
    CHECK(beamCut && beamCut->normal == Axis::X && beamCut->at == 3000);  // box x -200..6200
    const auto beam = io::sectionContent(run, *beamCut);
    CHECK(memberBars(beam.crossing, "B1", BarRole::Main) == 5);
    CHECK(memberBars(beam.projected, "B1", BarRole::Link) == 1);

    // Region for Revit: the slice beyond the cut, 1000 either side of the beam, 300 above/below.
    const auto region = io::viewRegion({"s", io::ViewKind::Section, "B1"}, run, m);
    CHECK(region && region->lookAlong == Axis::X);
    CHECK(region->box.min.x == 3000 && region->box.max.x == 3300);
    CHECK(region->box.min.y == -1150 && region->box.max.y == 1150);
    CHECK(region->box.min.z == 2100 && region->box.max.z == 3300);

    // Explicit cut position: 500 from the start.
    io::ViewDef at500{"s", io::ViewKind::Section, "B1"};
    at500.at = 500;
    CHECK(io::sectionCut(at500, run, m)->at == 300);

    // C1 at mid-height, looking down: 4 corner bars as dots, the nearest link below.
    const auto colCut = io::sectionCut({"c", io::ViewKind::Section, "C1"}, run, m);
    CHECK(colCut && colCut->normal == Axis::Z && colCut->lookDown);
    const auto col = io::sectionContent(run, *colCut);
    CHECK(memberBars(col.crossing, "C1", BarRole::Main) == 4);
    CHECK(memberBars(col.projected, "C1", BarRole::Link) == 1);

    std::ostringstream os;
    io::writeSectionSvg(os, run, *beamCut);
    CHECK(occurrences(os.str(), "<circle class='cut'") == beam.crossing.size());

    CHECK(!io::sectionCut({"x", io::ViewKind::Section, "NOPE"}, run, m));
    io::DrawingSet bad{{{"S", "bad", {{"x", io::ViewKind::SlabPlan, "B1"}}}}};
    CHECK(io::validateDrawingSet(bad, run, m).size() == 1);
}

TEST_CASE("Drawings: slab bottom and top mat plans") {
    const Model m = examples::wallSlab();
    const auto run = runDetailing(m);
    // S1 is 2750..3000: bottom plan slice 2700..2875 (mid-depth), top 2875..3050.
    io::ViewDef bottomView{"b", io::ViewKind::SlabPlan, "S1"};
    io::ViewDef topView{"t", io::ViewKind::SlabPlan, "S1"};
    topView.mat = io::SlabMat::Top;
    const auto bottom = io::sectionCut(bottomView, run, m), top = io::sectionCut(topView, run, m);
    CHECK(bottom && bottom->sliceMin() == 2700 && bottom->sliceMax() == 2875);
    CHECK(top && top->sliceMin() == 2875 && top->sliceMax() == 3050);
    const auto region = io::viewRegion(topView, run, m);
    CHECK(region && region->lookAlong == Axis::Z && region->box.max.z == 3050);

    // Every S1 bar lying wholly below mid-depth is in the bottom plan, every one above in the top.
    size_t below = 0, above = 0;
    for (const auto& b : run.bars) {
        if (b.memberId != "S1") continue;
        const bool lo = std::all_of(b.path.begin(), b.path.end(), [](Vec3 p) { return p.z < 2875; });
        const bool hi = std::all_of(b.path.begin(), b.path.end(), [](Vec3 p) { return p.z > 2875; });
        below += lo ? 1 : 0;
        above += hi ? 1 : 0;
    }
    const auto b = io::sectionContent(run, *bottom), t = io::sectionContent(run, *top);
    CHECK(below > 0 && above > 0);
    CHECK(b.projected.size() == below && t.projected.size() == above);
    CHECK(std::all_of(b.projected.begin(), b.projected.end(), [](const Bar* x) { return x->memberId == "S1"; }));
    // Wall verticals running up into the slab are cut as dots in the bottom plan.
    CHECK(std::any_of(b.crossing.begin(), b.crossing.end(), [](const Bar* x) { return x->memberId == "W1"; }));

    // Default set has the SLABS sheet; views round-trip through the model JSON with mat and at.
    const auto set = io::defaultDrawingSet(run, m);
    const auto* slabs = sheetOf(set, "SLABS");
    CHECK(slabs && slabs->views.size() == 2 && slabs->views[1].mat == io::SlabMat::Top);
    io::DrawingSet custom{{{"S", "s", {topView, {"w", io::ViewKind::Section, "W1"}}}}};
    custom.sheets[0].views[1].at = 1200;
    const auto back = exchange::drawingSetFromJson(exchange::withDrawingSet(exchange::modelToJson(m), custom));
    CHECK(back && back->sheets[0].views[0].mat == io::SlabMat::Top);
    CHECK(back->sheets[0].views[1].at && *back->sheets[0].views[1].at == 1200);
}

TEST_CASE("Drawings: located issues are ringed where their bars are drawn") {
    const Model m = examples::beamFrame();
    auto run = runDetailing(m);
    const Bar* b1 = nullptr;
    for (const auto& b : run.bars)
        if (b.memberId == "B1" && b.role == BarRole::Main && !b1) b1 = &b;
    CHECK(b1 != nullptr);
    run.issues.push_back({Severity::Warning, "B1", "Bar clash: test", {b1->id}, io::barMidpoint(*b1)});

    std::ostringstream el, col;
    io::writeMemberElevationSvg(el, run, m, "B1");
    io::writeColumnElevationSvg(col, run, m.columns[0].column);
    CHECK(occurrences(el.str(), "class='issue'") == 1);
    CHECK(occurrences(col.str(), "class='issue'") == 0);  // B1's bar is not drawn there

    const auto j = nlohmann::json::parse(exchange::resultToJson(run, m));
    const auto& last = j.at("issues").back();
    CHECK(last.at("bars").at(0) == b1->id && last.at("at").size() == 3);
}

TEST_CASE("Drawings: far-face wall elevations") {
    const Model m = examples::wallSlab();
    const auto run = runDetailing(m);
    const auto set = io::defaultDrawingSet(run, m);
    const auto* walls = sheetOf(set, "WALLS");
    CHECK(walls && walls->views.size() == 2 && walls->views[1].id == "elevation:W1:far" &&
          walls->views[1].face == io::WallFace::Far);

    // The far face draws the bars on the high-y side, seen from there.
    std::ostringstream far;
    io::writeMemberElevationSvg(far, run, m, "W1", {}, {}, true);
    const auto farFace = std::count_if(run.bars.begin(), run.bars.end(), [](const Bar& x) {
        return x.memberId == "W1" && x.path[longestVerticalSegment(x.path)].y > 0;
    });
    CHECK(farFace > 0 && occurrences(far.str(), "<polyline") == static_cast<size_t>(farFace));
    CHECK(far.str().find("Wall W1 far face elevation") != std::string::npos);

    const auto region = io::viewRegion(walls->views[1], run, m);
    CHECK(region && region->fromHigh && region->lookAlong == Axis::Y);
    CHECK(!io::viewRegion(walls->views[0], run, m)->fromHigh);

    const auto back = exchange::drawingSetFromJson(exchange::withDrawingSet(exchange::modelToJson(m), set));
    CHECK(back && sheetOf(*back, "WALLS")->views[1].face == io::WallFace::Far);
}

#include "rcd/hosting/export_host.hpp"

TEST_CASE("Hosting: element cuts where pours meet (for Revit parts)") {
    const Model m = examples::wallSlab();
    const auto run = runDetailing(m);
    auto cutsOf = [&](const std::string& id) {
        for (const auto& e : run.elements)
            if (e.id == id) return hosting::elementCuts(e, run.pours);
        return std::vector<hosting::ElementCut>{};
    };
    // W1: the slab soffit (z 2750, whole wall) and the bay joint through its head only
    // (x 2500, z 2750..3000). S1: the bay joint only: W1's head is cast with the slab, so its
    // faces inside S1 are not cuts. F1 is one pour.
    const auto w = cutsOf("W1"), s = cutsOf("S1");
    CHECK(w.size() == 2);
    CHECK(w[0].plane.axis == Axis::X && w[0].plane.value == 2500);
    CHECK(w[0].extent.min.z == 2750 && w[0].extent.max.z == 3000 && w[0].extent.min.y == -100);
    CHECK(w[1].plane.axis == Axis::Z && w[1].plane.value == 2750);
    CHECK(w[1].extent.min.x == 0 && w[1].extent.max.x == 6000);
    CHECK(s.size() == 1 && s[0].plane.axis == Axis::X && s[0].plane.value == 2500);
    CHECK(cutsOf("F1").empty());

    const auto j = nlohmann::json::parse(exchange::resultToJson(run, m));
    CHECK(j.at("partCuts").size() == 2);

    // The cut signature follows the cuts: same run, same signature; move the bay joint, new one.
    CHECK(exchange::cutsSignature(s) == exchange::cutsSignature(cutsOf("S1")));
    Model moved = m;
    for (auto& op : moved.pourRecipe)
        if (auto* split = std::get_if<SplitOp>(&op); split && split->plane.axis == Axis::X) split->plane.value = 3000;
    const auto run2 = runDetailing(moved);
    for (const auto& e : run2.elements)
        if (e.id == "S1") CHECK(exchange::cutsSignature(hosting::elementCuts(e, run2.pours)) != exchange::cutsSignature(s));
}

TEST_CASE("Exchange: bar signature changes only with the bar's geometry or host") {
    const Model m = examples::beamFrame();
    const auto a = runDetailing(m), b = runDetailing(m);
    CHECK(exchange::barSignature(a.bars[0]) == exchange::barSignature(b.bars[0]));
    CHECK(exchange::barSignature(a.bars[0]).size() == 16);
    Bar moved = a.bars[0];
    moved.path[0].z += 1;
    CHECK(exchange::barSignature(moved) != exchange::barSignature(a.bars[0]));
    Bar rehosted = a.bars[0];
    rehosted.hostPourId = "other";
    CHECK(exchange::barSignature(rehosted) != exchange::barSignature(a.bars[0]));
}

TEST_CASE("Presentation: BarRange draws ranges and labels only") {
    const auto run = runDetailing(examples::wallSlab());
    io::PresentationSettings range, typical;
    range.project = PresentationStyle::BarRange;
    typical.project = PresentationStyle::Typical;
    const auto r = pourView(run, range), t = pourView(run, typical);
    CHECK(occurrences(r, "<polyline") == 0);           // no bars at all
    CHECK(r.find("22 x S1/01") != std::string::npos);  // same sets and counts as Typical
    CHECK(occurrences(r, " x S1/") >= occurrences(t, " x S1/"));  // plus a label per single-bar set
    CHECK(io::parsePresentationStyle("BarRange") == PresentationStyle::BarRange);
}

TEST_CASE("Presentation: SectionOnly bars appear only as section cut dots") {
    const Model m = examples::wallSlab();
    const auto run = runDetailing(m);
    io::PresentationSettings p;
    p.members["W1"] = PresentationStyle::SectionOnly;
    const auto v = pourView(run, p);
    CHECK(v.find("x W1/") == std::string::npos && v.find("(W1-") == std::string::npos);
    CHECK(v.find("(S1-") != std::string::npos);  // the slab still drawn
    // A section through the wall: its bars are still cut (dots), none projected.
    const auto cut = io::sectionCut({"w", io::ViewKind::Section, "W1"}, run, m);
    CHECK(cut.has_value());
    std::ostringstream os;
    io::writeSectionSvg(os, run, *cut, p);
    const auto svg = os.str();
    size_t wallDots = 0;
    for (const auto* b : io::sectionContent(run, *cut).crossing) wallDots += b->memberId == "W1";
    CHECK(wallDots > 0 && occurrences(svg, "<circle class='cut'") >= wallDots);
    // No projected wall bar.
    for (auto pos = svg.find("<polyline"); pos != std::string::npos; pos = svg.find("<polyline", pos + 1))
        CHECK(svg.substr(pos, svg.find("</polyline>", pos) - pos).find("(W1-") == std::string::npos);
}
