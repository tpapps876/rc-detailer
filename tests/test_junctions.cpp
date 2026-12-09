#include <algorithm>
#include <cmath>

#include "rcd/codes/bs8666.hpp"
#include "rcd/detailing/column_detailer.hpp"
#include "rcd/detailing/junctions.hpp"
#include "rcd/engine.hpp"
#include "rcd/examples/beam_frame.hpp"
#include "rcd/examples/wall_slab.hpp"
#include "rcd/exchange/json_io.hpp"
#include "test_framework.hpp"

using namespace rcd;

namespace {

// Beam frame with a designed slab: T1/T2 H12 at 25 cover, so the top mat is 49 deep.
Model beamFrameWithSlab() {
    Model m = examples::beamFrame();
    SlabInput s;
    s.id = s.elementId = "S1";
    m.slabs.push_back(s);
    return m;
}

std::vector<const Bar*> barsWith(const DetailingRun& run, const std::string& idPart) {
    std::vector<const Bar*> out;
    for (const auto& b : run.bars)
        if (b.id.find(idPart) != std::string::npos) out.push_back(&b);
    return out;
}

bool hasIssue(const DetailingRun& run, const std::string& member, const std::string& text) {
    return std::any_of(run.issues.begin(), run.issues.end(), [&](const Issue& i) {
        return i.memberId == member && i.message.find(text) != std::string::npos;
    });
}

}  // namespace

TEST_CASE("Junctions: slab top mat depth and lookup") {
    SlabDesign d;  // cover 25, T1/T2 H12
    CHECK_NEAR(detailing::topMatDepth(d), 49, 1e-9);
    d.t2.spacing = 0;  // no T2 layer
    CHECK_NEAR(detailing::topMatDepth(d), 37, 1e-9);

    const Model m = beamFrameWithSlab();
    const auto over = detailing::slabTopMatAt(0, 0, 3000, m.slabs, m.elements, m.zones);
    CHECK(over && over->slabId == "S1" && std::abs(over->soffitZ - 2750) < 1e-9);
    CHECK(!detailing::slabTopMatAt(0, 0, 2900, m.slabs, m.elements, m.zones));   // not flush
    CHECK(!detailing::slabTopMatAt(9000, 0, 3000, m.slabs, m.elements, m.zones));  // outside in plan
}

TEST_CASE("Junctions: slab free edges") {
    const Model m = examples::wallSlab();
    const auto& slab = m.elements[2];
    const auto free = detailing::freeEdges(slab, m.elements);
    CHECK(free.size() == 3);  // the Y-min edge sits on wall W1
    CHECK(std::none_of(free.begin(), free.end(),
                       [](const detailing::FreeEdge& e) { return e.normal == Axis::Y && !e.atMax; }));
}

TEST_CASE("Junctions: beam top bars and links drop below the slab top mat") {
    const auto run = runDetailing(beamFrameWithSlab());
    // Top cover 49 (slab mat) instead of 30: H16 top bars at 3000 - 49 - 8 - 8 = 2935.
    const auto tops = barsWith(run, "B1-T");
    CHECK(!tops.empty());
    for (const auto* b : tops) CHECK_NEAR(b->path[1].z, 2935, 1e-9);
    // Link: A = 300 - 2x30 = 240, B = 600 - 30 - 49 = 521 -> 520.
    const auto links = barsWith(run, "B1-K-");
    CHECK(!links.empty());
    CHECK_NEAR(links[0]->shape.dims[0], 240, 1e-9);
    CHECK_NEAR(links[0]->shape.dims[1], 520, 1e-9);
    CHECK(hasIssue(run, "B1", "dropped below the S1 top mat"));
}

TEST_CASE("EC2 8.4.4: column head bob leg") {
    // H16, C32: lb,rqd = 16/4 x 434.8/3.175 = 547.8; x0.7 = 383.4; less 193 embedded = 190.4.
    CHECK_NEAR(detailing::headBobLeg(16, 32, 500, 193, true), 190.4, 0.2);
    // Deep embedment: the minimum leg r + d + 5d = 32 + 16 + 80 = 128 governs.
    CHECK_NEAR(detailing::headBobLeg(16, 32, 500, 400, true), 128, 1e-9);
}

TEST_CASE("Junctions: column top bars bob into the slab under its top mat") {
    const auto run = runDetailing(beamFrameWithSlab());
    const auto top = barsWith(run, "C1-L1-");
    CHECK(top.size() == 4);
    for (const auto* b : top) {
        CHECK(b->shape.code == "11");
        CHECK_NEAR(b->shape.dims[1], 200, 1e-9);           // 190.4 rounded up to 25
        CHECK_NEAR(b->path.back().z, 3000 - 49 - 8, 1e-9);  // under the slab top mat
        // The slab runs well past C1, so the bob points outwards, out of the bar's face.
        CHECK(std::abs(b->path.back().x) > std::abs(b->path[1].x));
    }
    CHECK(hasIssue(run, "C1", "Top bars bobbed 200 into S1"));
    // Without a slab design the column keeps straight bars to cover.
    const auto plain = runDetailing(examples::beamFrame());
    CHECK(barsWith(plain, "C1-L1-")[0]->shape.code == "00");
}

TEST_CASE("EC2 9.3.1.4: free-edge U-bars") {
    const auto run = runDetailing(examples::wallSlab());
    const auto xmin = barsWith(run, "S1-U-Xmin-");
    // B1 positions across 4028 mm at 200 max -> 22 bars, a U-bar between each pair.
    CHECK(xmin.size() == 21);
    CHECK(xmin[0]->shape.code == "21");
    CHECK_NEAR(xmin[0]->shape.dims[0], 500, 1e-9);  // leg 2h
    CHECK_NEAR(xmin[0]->shape.dims[1], 200, 1e-9);  // 2970 - 2781 + 12 = 201 -> 200
    CHECK_NEAR(bs8666::totalLength(xmin[0]->shape, 12), 1152, 1e-9);
    CHECK(barsWith(run, "S1-U-Ymin-").empty());  // on the wall
    CHECK(barsWith(run, "S1-U-Ymax-").size() == 35);

    Model off = examples::wallSlab();
    off.slabs[0].design.freeEdgeUBars = false;
    CHECK(barsWith(runDetailing(off), "S1-U-").empty());
    const Model back = exchange::modelFromJson(exchange::modelToJson(off));
    CHECK(!back.slabs[0].design.freeEdgeUBars);
}

namespace {

// Primary PB (600 deep, along X) with secondary SB (450 deep, along Y) framing into its side.
Model primarySecondary() {
    Model m;
    m.elements = {
        {"PB", ElementKind::Beam, {{0, -150, 2400}, {6000, 150, 3000}}, ""},
        {"SB", ElementKind::Beam, {{2850, 150, 2550}, {3150, 5000, 3000}}, ""},
    };
    m.pourRecipe = {CombineOp{{"PB", "SB"}, "L1", std::nullopt}};
    for (const char* id : {"PB", "SB"}) {
        BeamInput b;
        b.id = b.elementId = id;
        m.beams.push_back(b);  // defaults: 3H20 bottom, 2H16 top, H8 links, cover 30
    }
    return m;
}

}  // namespace

TEST_CASE("Junctions: wall head bobs into the slab under its top mat") {
    const auto run = runDetailing(examples::wallSlab());
    // Slab extends to +Y, so both faces bob that way. H12, C32: 0.7 lb,rqd = 287.6.
    const auto v = barsWith(run, "W1-V1-");
    const Bar* outer = v.front();  // Y- face, away from the slab: under the T2 mat at 3000-45-6
    const Bar* inner = v.back();   // slab-side face, one bar lower
    CHECK_NEAR(outer->path[1].z, 2949, 1e-9);
    CHECK_NEAR(inner->path[1].z, 2937, 1e-9);
    CHECK(outer->path[2].y > outer->path[1].y && inner->path[2].y > inner->path[1].y);
    CHECK_NEAR(outer->shape.dims[1], 100, 1e-9);  // 287.6 - 199 = 88.6 < min 96 -> 100
    CHECK_NEAR(inner->shape.dims[1], 125, 1e-9);  // 287.6 - 187 = 100.6 -> 125
    // Horizontals stay below the lower bob: top one at 2850 (50 + 14 x 200).
    double zH = 0;
    for (const auto* b : barsWith(run, "W1-H-")) zH = std::max(zH, b->path[0].z);
    CHECK_NEAR(zH, 2850, 1e-9);
}

TEST_CASE("Junctions: secondary beam bars pass inside the primary's and anchor into it") {
    const auto run = runDetailing(primarySecondary());
    // PB top bars at 3000 - 30 - 8 - 8 = 2954; SB top bars one H16 lower: 2938.
    const auto sbTop = barsWith(run, "SB-T");
    CHECK(!sbTop.empty());
    CHECK_NEAR(sbTop[0]->path[1].z, 2938, 1e-9);
    CHECK_NEAR(barsWith(run, "PB-T")[0]->path[1].z, 2954, 1e-9);
    // SB bottom bars already sit above PB's (2598 > 2448 + 20): unchanged.
    const auto sbBot = barsWith(run, "SB-B");
    CHECK_NEAR(sbBot[0]->path[1].z, 2598, 1e-9);
    // Start anchored inside PB's bars: -150 + 30 + 8 + 20 = -92; end at cover: 4970.
    // Straight 4970 + 92 = 5062 -> 5060; bob legs 2920 - 2598 + 20 = 342 -> 340.
    CHECK(sbBot[0]->shape.code == "21");
    CHECK_NEAR(sbBot[0]->shape.dims[1], 5060, 1e-9);
    CHECK_NEAR(sbBot[0]->shape.dims[0], 340, 1e-9);
    CHECK_NEAR(sbBot[0]->path.front().y, -82, 1e-9);  // bob leg centreline: -92 + 10
    // SB links wrap the moved bars: 2584 to 2950 centrelines -> B = 374 -> 375.
    CHECK_NEAR(barsWith(run, "SB-K-")[0]->shape.dims[1], 375, 1e-9);
    CHECK(hasIssue(run, "SB", "Secondary to PB"));
    CHECK(!hasIssue(run, "PB", "Secondary"));
}

#include "rcd/checks/clash.hpp"
#include "rcd/examples/two_storey_column.hpp"

namespace {

Bar straightBar(const std::string& id, const std::string& member, int dia, Vec3 a, Vec3 b) {
    Bar bar;
    bar.id = bar.mark = id;
    bar.memberId = member;
    bar.dia = dia;
    bar.path = {a, b};
    return bar;
}

int clashCount(const DetailingRun& run) {
    return static_cast<int>(std::count_if(run.issues.begin(), run.issues.end(), [](const Issue& i) {
        return i.message.find("Bar clash") != std::string::npos;
    }));
}

}  // namespace

TEST_CASE("Geometry: segment to segment distance") {
    CHECK_NEAR(segmentDistance({0, 0, 0}, {100, 0, 0}, {50, -50, 10}, {50, 50, 10}), 10, 1e-9);  // crossing
    CHECK_NEAR(segmentDistance({0, 0, 0}, {100, 0, 0}, {20, 30, 40}, {80, 30, 40}), 50, 1e-9);   // parallel
    CHECK_NEAR(segmentDistance({0, 0, 0}, {100, 0, 0}, {130, 40, 0}, {200, 40, 0}), 50, 1e-9);  // end to end 3-4-5
}

TEST_CASE("Checks: bar to bar clashes") {
    // H20 and H16 crossing: need (20 + 16) / 2 = 18 between centres.
    const Bar a = straightBar("A", "M1", 20, {0, 0, 0}, {1000, 0, 0});
    CHECK(checks::barClashes({a, straightBar("B", "M2", 16, {500, -500, 10}, {500, 500, 10})}).size() == 1);
    CHECK(checks::barClashes({a, straightBar("B", "M2", 16, {500, -500, 18}, {500, 500, 18})}).empty());  // touching
    // Coaxial overlap: a lap within one member, a clash between members.
    CHECK(checks::barClashes({a, straightBar("C", "M1", 20, {600, 0, 0}, {1600, 0, 0})}).empty());
    CHECK(checks::barClashes({a, straightBar("C", "M2", 20, {600, 0, 0}, {1600, 0, 0})}).size() == 1);
}

TEST_CASE("Junctions: no bar clashes in the examples and junction models") {
    CHECK(clashCount(runDetailing(examples::twoStoreyColumn())) == 0);
    CHECK(clashCount(runDetailing(examples::beamFrame())) == 0);
    CHECK(clashCount(runDetailing(examples::wallSlab())) == 0);
    CHECK(clashCount(runDetailing(beamFrameWithSlab())) == 0);
    CHECK(clashCount(runDetailing(primarySecondary())) == 0);
}

namespace {

// Through wall TW along X; stem SW along Y meets its side (T) or its end (L corner).
Model wallJunction(bool corner) {
    Model m;
    m.elements = {{"TW", ElementKind::Wall, {{0, -100, 0}, {6000, 100, 3000}}, ""},
                  corner ? ConcreteElement{"SW", ElementKind::Wall, {{-100, -100, 0}, {100, 4000, 3000}}, ""}
                         : ConcreteElement{"SW", ElementKind::Wall, {{2900, 100, 0}, {3100, 4000, 3000}}, ""}};
    m.pourRecipe = {CombineOp{{"TW", "SW"}, "W", std::nullopt}};
    for (const char* id : {"TW", "SW"}) {
        WallInput w;
        w.id = w.elementId = id;  // V H12@200, H H10@200, cover 30
        m.walls.push_back(w);
    }
    return m;
}

}  // namespace

TEST_CASE("Junctions: wall T-junction, stem horizontals turn along the far face") {
    const auto run = runDetailing(wallJunction(false));
    CHECK(clashCount(run) == 0);
    const auto sw = barsWith(run, "SW-H-");
    CHECK(!sw.empty());
    const Bar* h = sw[0];
    // Turn just inside TW's far verticals: -100 + 30 + 10 + 12 + 5 = -43.
    CHECK_NEAR(h->path[1].y, -43, 1e-9);
    // Lap H10, C32, good bond: 1.5 x 342.3 = 513.5 -> 525; leg turns away from SW's centre.
    CHECK(h->shape.code == "11");
    CHECK_NEAR(h->shape.dims[1], 525, 1e-9);
    CHECK_NEAR(h->shape.dims[0], 4020, 1e-9);  // -48 to 3970 = 4018 -> 4020
    CHECK(h->path[0].x < h->path[1].x);         // x = 2935 face turns to -X
    // SW horizontals sit one bar above TW's: 50 -> 60.
    CHECK_NEAR(h->path[0].z, 60, 1e-9);
    // SW verticals stop at TW's face: first at 100 + 30 + 10 + 6 = 146.
    double yMin = 1e9;
    for (const auto* b : barsWith(run, "SW-V1-")) yMin = std::min(yMin, b->path[0].y);
    CHECK_NEAR(yMin, 146, 1e-9);
}

TEST_CASE("Junctions: a chain of walls sees each wall's moved levels") {
    // TW <- SW (T) <- CW: CW (x 3100..5000, y 2000..2200) frames into SW's side. SW's
    // horizontals moved up off TW's (50 -> 60), so CW keeps clear of SW's real band 55..65 and
    // stays at 50 (before: it dodged TW's unmoved band 45..55 up to 60, onto SW's bars).
    Model m = wallJunction(false);
    m.elements.push_back({"CW", ElementKind::Wall, {{3100, 2000, 0}, {5000, 2200, 3000}}, ""});
    m.pourRecipe = {CombineOp{{"TW", "SW", "CW"}, "W", std::nullopt}};
    WallInput cw;
    cw.id = cw.elementId = "CW";
    m.walls.push_back(cw);
    const auto run = runDetailing(m);
    CHECK(clashCount(run) == 0);
    const auto sw = barsWith(run, "SW-H-"), c = barsWith(run, "CW-H-");
    CHECK(!sw.empty() && !c.empty());
    CHECK_NEAR(sw[0]->path[0].z, 60, 1e-9);
    CHECK_NEAR(c[0]->path[0].z, 50, 1e-9);
}

TEST_CASE("Junctions: a closed ring of walls still details") {
    // Four walls, each one's end framing into the next one's side: the chain loops back.
    Model m;
    m.elements = {{"N", ElementKind::Wall, {{0, 3800, 0}, {3800, 4000, 3000}}, ""},
                  {"E", ElementKind::Wall, {{3800, 200, 0}, {4000, 4000, 3000}}, ""},
                  {"S", ElementKind::Wall, {{200, 0, 0}, {4000, 200, 3000}}, ""},
                  {"W", ElementKind::Wall, {{0, 0, 0}, {200, 3800, 3000}}, ""}};
    m.pourRecipe = {CombineOp{{"N", "E", "S", "W"}, "R", std::nullopt}};
    for (const char* id : {"N", "E", "S", "W"}) {
        WallInput w;
        w.id = w.elementId = id;
        m.walls.push_back(w);
    }
    const auto run = runDetailing(m);
    CHECK(!barsWith(run, "N-H-").empty() && !barsWith(run, "W-H-").empty());
}

TEST_CASE("Junctions: wall L corner, both faces turn the same way without crossing") {
    const auto run = runDetailing(wallJunction(true));
    CHECK(clashCount(run) == 0);
    const auto sw = barsWith(run, "SW-H-");
    // Outer face (x = -65) turns at -43 back across the wall; the inner face (x = 65) one bar earlier.
    CHECK_NEAR(sw[0]->path[1].y, -43, 1e-9);
    CHECK_NEAR(sw[1]->path[1].y, -33, 1e-9);
    CHECK(sw[0]->path[0].x > 0 && sw[1]->path[0].x > 0);  // both legs run along TW
}

#include "rcd/detailing/openings.hpp"

namespace {

// Wall example with a door in W1 (to the wall base) and a riser in S1.
Model withOpenings() {
    Model m = examples::wallSlab();
    m.openings = {{"D1", "W1", {{2000, -100, 0}, {3000, 100, 2100}}, ""},
                  {"R1", "S1", {{4000, 1500, 2750}, {4600, 2100, 3000}}, ""}};
    return m;
}

}  // namespace

TEST_CASE("Openings: cut a bar at a zone") {
    Bar b = straightBar("A", "M", 12, {0, 0, 0}, {1000, 0, 0});
    const Box3 zone{{400, -50, -50}, {600, 50, 50}};
    const auto pieces = detailing::cutBar(b, zone);
    CHECK(pieces.size() == 2);
    CHECK_NEAR(pieces[0].path.back().x, 400, 1e-9);
    CHECK_NEAR(pieces[1].path.front().x, 600, 1e-9);
    CHECK_NEAR(pieces[1].shape.dims[0], 400, 1e-9);
    // An L-bar keeps its bob on the piece that holds it: 11 -> 00 + 11.
    b.path = {{0, 0, 0}, {1000, 0, 0}, {1000, 0, 300}};
    const auto l = detailing::cutBar(b, zone);
    CHECK(l.size() == 2 && l[0].shape.code == "00" && l[1].shape.code == "11");
    CHECK_NEAR(l[1].shape.dims[0], 405, 1e-9);  // 600 to 1000 = 400, + 6 to the outside of the bend = 406 -> 405
    CHECK(detailing::cutBar(b, {{-10, -50, -50}, {1010, 50, 350}}).empty());  // swallowed
}

TEST_CASE("Openings: trimmer positions step off existing bars") {
    // H12: pitch 12 + 25 = 37. Start 1469 going down; a bar at 1465.5 pushes it to 1428.5.
    const auto pos = detailing::trimmerPositions(2, 1469, -1, 12, {1465.5, 1268.4}, 0, 5000);
    CHECK(pos.size() == 2);
    CHECK_NEAR(pos[0], 1428.5, 1e-9);
    CHECK_NEAR(pos[1], 1391.5, 1e-9);
    CHECK(detailing::trimmerPositions(3, 40, -1, 12, {}, 0, 5000).size() == 2);  // 40, 3 then out of room
}

TEST_CASE("Openings: slab riser and wall door get trimmers, no clashes") {
    const auto run = runDetailing(withOpenings());
    CHECK(clashCount(run) == 0);
    // No slab or wall bar passes through an opening (grown by cover).
    for (const auto& b : run.bars) {
        if (b.memberId == "S1")
            CHECK(lengthInside(b.path, Solid({{{3975, 1475, 2700}, {4625, 2125, 3050}}})) < 1e-6);
        if (b.memberId == "W1" && b.role != BarRole::Starter)
            CHECK(lengthInside(b.path, Solid({{{1970, -200, 0}, {3030, 200, 2130}}})) < 1e-6);
    }
    // Slab B1 trimmers: H12, lbd = 410.8 -> 425 each side: 4000 - 425 to 4600 + 425 = 1450.
    const auto tr = barsWith(run, "S1-TR-R1-");
    CHECK(tr.size() == 16);  // 2 each side in each of the four mats
    CHECK(std::any_of(tr.begin(), tr.end(), [](const Bar* b) { return b->dia == 12 && b->shape.dims[0] == 1450; }));
    // Door to the wall base: horizontal trimmers above only, verticals both jambs.
    const auto wt = barsWith(run, "W1-TR-D1-");
    CHECK(std::none_of(wt.begin(), wt.end(), [](const Bar* b) {
        return b->path[0].z == b->path[1].z && b->path[0].z < 2100;  // no horizontal trimmer below
    }));
    CHECK(hasIssue(run, "W1", "Opening D1"));

    const Model back = exchange::modelFromJson(exchange::modelToJson(withOpenings()));
    CHECK(back.openings.size() == 2 && back.openings[1].elementId == "S1");
}

TEST_CASE("Junctions: user override of the primary beam") {
    Model m = primarySecondary();
    m.junctions = {{"PB", "SB", "SB"}};  // make the shallower SB primary
    const auto run = runDetailing(m);
    CHECK(hasIssue(run, "PB", "Secondary to SB"));
    CHECK(!hasIssue(run, "SB", "Secondary"));
    // PB's top bars now pass under SB's: 2954 - 16 = 2938. SB keeps its own: 2954, ends at cover.
    CHECK_NEAR(barsWith(run, "PB-T")[0]->path[1].z, 2938, 1e-9);
    CHECK_NEAR(barsWith(run, "SB-T")[0]->path[1].z, 2954, 1e-9);
    CHECK(clashCount(run) == 0);
}

TEST_CASE("Junctions: user override of the through wall at an L corner") {
    Model m = wallJunction(true);
    m.junctions = {{"TW", "SW", "SW"}};  // SW runs through, TW becomes the stem
    const auto run = runDetailing(m);
    CHECK(hasIssue(run, "TW", "Horizontals run into SW"));
    CHECK(!hasIssue(run, "SW", "Horizontals run into"));
    // TW turns just inside SW's far verticals: -100 + 30 + 10 + 12 + 5 = -43.
    const auto tw = barsWith(run, "TW-H-");
    CHECK(std::any_of(tw.begin(), tw.end(), [](const Bar* b) { return std::abs(b->path[1].x + 43) < 1e-9; }));
    CHECK(clashCount(run) == 0);
}

TEST_CASE("Junctions: bad overrides are reported and round-trip through JSON") {
    Model m = primarySecondary();
    m.junctions = {{"PB", "XX", "PB"}, {"PB", "SB", "ZZ"}};
    const auto run = runDetailing(m);
    CHECK(hasIssue(run, "PB", "unknown beam or wall"));
    CHECK(hasIssue(run, "PB", "primary must be one of the pair"));
    const Model back = exchange::modelFromJson(exchange::modelToJson(m));
    CHECK(back.junctions.size() == 2 && back.junctions[1].primary == "ZZ");
}

TEST_CASE("Openings: diagonal bars at the corners") {
    const auto run = runDetailing(withOpenings());
    // Riser: 4 corners x 2 faces. Door to the wall base: only its 2 top corners x 2 faces.
    const auto sd = barsWith(run, "S1-DG-R1-");
    const auto wd = barsWith(run, "W1-DG-D1-");
    CHECK(sd.size() == 8);
    CHECK(wd.size() == 4);
    // H12 (largest bar in the member), 2 x lbd = 2 x 425 = 850, at 45 degrees.
    for (const auto* b : wd) {
        CHECK(b->dia == 12);
        CHECK_NEAR(b->shape.dims[0], 850, 1e-9);
        CHECK_NEAR(std::abs(b->path[1].x - b->path[0].x), std::abs(b->path[1].z - b->path[0].z), 1e-6);
        CHECK(b->path[0].z > 1500);  // top corners only
        // Just inside the verticals (+-54, H12): +-42.
        CHECK_NEAR(std::abs(b->path[0].y), 42, 1e-9);
    }
    // Slab: above B2 (2792 + 5 + 6 = 2803) and below T2 (2960 - 5 - 6 = 2949).
    CHECK(std::any_of(sd.begin(), sd.end(), [](const Bar* b) { return std::abs(b->path[0].z - 2803) < 1e-9; }));
    CHECK(std::any_of(sd.begin(), sd.end(), [](const Bar* b) { return std::abs(b->path[0].z - 2949) < 1e-9; }));

    Model off = withOpenings();
    off.standard.openingDiagonals = false;
    CHECK(barsWith(runDetailing(off), "-DG-").empty());
}

#include <iostream>

#include "rcd/checks/cover.hpp"
#include "rcd/codes/ec2.hpp"

TEST_CASE("EC2 4.4.1: least cover of a fixed bar") {
    CHECK(ec2::minPlacedCover(40, 20) == 30);  // c_nom 40 - delta c_dev 10
    CHECK(ec2::minPlacedCover(25, 32) == 32);  // c_min,b = bar diameter governs
    CHECK(ec2::minPlacedCover(15, 8) == 10);   // never below 10 mm
}

TEST_CASE("Checks: bar vs concrete cover") {
    // 1000 x 400 x 400 block; a 600 x 400 x 200 block on top at one end (an L in elevation).
    checks::Concrete c{{Box3{{0, 0, 0}, {1000, 400, 400}}, Box3{{0, 0, 400}, {600, 400, 600}}}, {}};
    CHECK_NEAR(c.depth({500, 200, 100}), 100, 1e-9);  // nearest face is the soffit
    CHECK_NEAR(c.depth({300, 200, 400}), 200, 1e-9);  // across the joint between boxes: y faces 200 away
    CHECK_NEAR(c.depth({550, 50, 500}), 50, 1e-9);    // upper block: 50 to the end face and side
    CHECK(c.depth({800, 200, 500}) == 0);              // outside (above the lower block's end)

    // A 600 x 400 hole through the lower block: the void's faces count as surface.
    checks::Concrete holed{c.solid, {Box3{{700, 0, 100}, {900, 400, 300}}}};
    CHECK(!holed.contains({800, 200, 200}));
    CHECK_NEAR(holed.depth({650, 200, 200}), 50, 1e-9);

    const std::map<std::string, double> nominal{{"M", 40}};
    // H20 at 40 from the soffit: cover 30 = 40 - 10 is allowed; at 38 it is 28 < 30.
    CHECK(checks::concreteCover({straightBar("A", "M", 20, {100, 200, 40}, {900, 200, 40})}, c, nominal).empty());
    const auto low = checks::concreteCover({straightBar("A", "M", 20, {100, 200, 38}, {900, 200, 38})}, c, nominal);
    CHECK(low.size() == 1 && low[0].severity == Severity::Warning && low[0].message.find("28 mm cover") != std::string::npos);
    // Running through the hole, or out of the end: an error.
    const auto hole = checks::concreteCover({straightBar("A", "M", 20, {100, 200, 200}, {950, 200, 200})}, holed, nominal);
    CHECK(hole.size() == 1 && hole[0].severity == Severity::Error);
    const auto out = checks::concreteCover({straightBar("A", "M", 20, {100, 200, 200}, {1100, 200, 200})}, c, nominal);
    CHECK(out.size() == 1 && out[0].message.find("100 mm outside") != std::string::npos);
}

namespace {
std::vector<std::string> coverProblems(const DetailingRun& run) {
    std::vector<std::string> out;
    for (const auto& i : run.issues)
        if (i.message.find("cover, below") != std::string::npos || i.message.find("leave the concrete") != std::string::npos) {
            std::cerr << "  " << i.memberId << ": " << i.message << '\n';
            out.push_back(i.message);
        }
    return out;
}
}  // namespace

TEST_CASE("Checks: examples and junction models keep their bars in the concrete with cover") {
    CHECK(coverProblems(runDetailing(examples::twoStoreyColumn())).empty());
    CHECK(coverProblems(runDetailing(examples::beamFrame())).empty());
    CHECK(coverProblems(runDetailing(examples::wallSlab())).empty());
    CHECK(coverProblems(runDetailing(beamFrameWithSlab())).empty());
    CHECK(coverProblems(runDetailing(primarySecondary())).empty());
    CHECK(coverProblems(runDetailing(wallJunction(false))).empty());
    CHECK(coverProblems(runDetailing(wallJunction(true))).empty());
    CHECK(coverProblems(runDetailing(withOpenings())).empty());
}

TEST_CASE("Checks: clash and cover issues carry their bars and location") {
    // H20 along x at z=0 crossed by H16 at z=10: worst point midway, (500, 0, 5).
    const auto clash = checks::barClashes({straightBar("A", "M1", 20, {0, 0, 0}, {1000, 0, 0}),
                                           straightBar("B", "M2", 16, {500, -500, 10}, {500, 500, 10})});
    CHECK(clash.size() == 1 && clash[0].barIds == std::vector<std::string>({"A", "B"}));
    CHECK(clash[0].at && clash[0].at->x == 500 && clash[0].at->y == 0 && clash[0].at->z == 5);

    // Cover: the bar's worst point is at its end, 100 mm past the block.
    checks::Concrete c{{Box3{{0, 0, 0}, {1000, 400, 400}}}, {}};
    const auto out = checks::concreteCover({straightBar("A", "M", 20, {100, 200, 200}, {1100, 200, 200})}, c, {});
    CHECK(out.size() == 1 && out[0].barIds == std::vector<std::string>({"A"}) && out[0].at->x == 1100);
}

#include "rcd/detailing/clash_resolver.hpp"
#include "rcd/exchange/json_io.hpp"

namespace {
Bar linkAt(double x) {
    Bar link = straightBar("L", "B", 8, {x, 34, 34}, {x, 266, 34});
    link.role = BarRole::Link;
    link.path = {{x, 34, 34}, {x, 266, 34}, {x, 266, 466}, {x, 34, 466}, {x, 34, 34}};
    return link;
}
}  // namespace

TEST_CASE("Clash resolver: nudges a link along its member") {
    // 1000 x 300 x 500 block. H8 link in the plane x = 500; an H20 slab bar along y at (505, z 45)
    // is sqrt(5^2 + 11^2) = 12.1 < (8 + 20) / 2 = 14 from the link's bottom leg.
    const checks::Concrete c{{Box3{{0, 0, 0}, {1000, 300, 500}}}, {}};
    std::vector<Bar> bars{linkAt(500), straightBar("S", "S1", 20, {505, 60, 45}, {505, 240, 45})};
    const std::map<std::string, double> covers{{"B", 30}, {"S1", 25}};
    const std::map<std::string, int> rank{{"B", 2}, {"S1", 1}};
    const auto notes = detailing::resolveClashes(bars, {}, c, covers, rank);
    // +5 (x 505) is right on top of it; -5 (x 495): sqrt(10^2 + 11^2) = 14.9 clears.
    CHECK(notes.size() == 1 && notes[0].message.find("link L") != std::string::npos);
    CHECK(notes[0].message.find("moved 5 mm") != std::string::npos);
    CHECK(bars[0].path[0].x == 495 && bars[1].path[0].x == 505);  // the slab bar stays
    CHECK(checks::barClashes(bars).empty());
}

TEST_CASE("Clash resolver: steps the lower-priority bar, keeping cover") {
    // Beam H20 along x at z 60 and slab H12 along y at z 70: 10 apart, need (20 + 12) / 2 = 16.
    const std::map<std::string, double> covers{{"B1", 30}, {"S1", 25}};
    const std::map<std::string, int> rank{{"B1", 2}, {"S1", 1}};
    auto run = [&](double top) {
        const checks::Concrete c{{Box3{{0, 0, 0}, {1000, 300, top}}}, {}};
        std::vector<Bar> bars{straightBar("B", "B1", 20, {40, 150, 60}, {960, 150, 60}),
                              straightBar("S", "S1", 12, {500, 40, 70}, {500, 260, 70})};
        const auto notes = detailing::resolveClashes(bars, {}, c, covers, rank);
        return std::pair{notes, bars};
    };
    // Deep block: away first, +5 (z 75) gives 15 < 15.5; +10 (z 80) gives 20: stepped over.
    const auto [deepNotes, deep] = run(500);
    CHECK(deepNotes.size() == 1 && deep[1].path[0].z == 80 && deep[0].path[0].z == 60);
    // 100 deep: over the top leaves 100 - 80 - 6 = 14 < 15 cover (25 - 10), and so on up;
    // the first move under that clears is -30 (z 40, 20 c/c, 34 bottom cover).
    const auto [thinNotes, thin] = run(100);
    CHECK(thinNotes.size() == 1 && thin[1].path[0].z == 40);
    CHECK(thinNotes[0].message.find("moved 30 mm over/under") != std::string::npos);
}

TEST_CASE("Clash resolver: standard switch round-trips through the model JSON") {
    Model m = examples::beamFrame();
    m.standard.autoResolveClashes = false;
    m.standard.maxLinkShift = 30;
    const Model back = exchange::modelFromJson(exchange::modelToJson(m));
    CHECK(!back.standard.autoResolveClashes && back.standard.maxLinkShift == 30);
}

TEST_CASE("Clash resolver: moves a bar across its mat clear of a cast-in") {
    // 1000 x 1000 x 300 slab; H12 along x at y 500, z 40 runs through a sleeve
    // x 400..600, y 480..560. Clear zone (sleeve + 6 radius): y 474..566.
    const checks::Concrete c{{Box3{{0, 0, 0}, {1000, 1000, 300}}}, {}};
    CastInItem sleeve;
    sleeve.id = "SL1";
    sleeve.type = CastInType::Sleeve;
    sleeve.envelope = {{400, 480, 0}, {600, 560, 300}};
    std::vector<Bar> bars{straightBar("S", "S1", 12, {40, 500, 40}, {960, 500, 40})};
    const auto notes = detailing::resolveClashes(bars, {checks::keepOutOf(sleeve)}, c, {{"S1", 25}}, {});
    // Smallest clear move in the mat (y, before z): -30 to y 470 (+70 the other way).
    CHECK(notes.size() == 1 && notes[0].message.find("moved 30 mm clear of cast-in Sleeve SL1") != std::string::npos);
    CHECK(bars[0].path[0].y == 470 && bars[0].path[0].z == 40);
    CHECK(checks::keepOutClashes(bars, {checks::keepOutOf(sleeve)}).empty());
}

TEST_CASE("Clash rules: keys, approvals and stale approvals") {
    Bar a = straightBar("A", "M1", 20, {0, 0, 0}, {1000, 0, 0});
    Bar b = straightBar("B", "M2", 16, {500, -500, 10}, {500, 500, 10});
    a.mark = "M1/01";
    b.mark = "M2/01";
    auto issues = checks::barClashes({a, b});
    CHECK(issues.size() == 1 && issues[0].key == "bar:M1/01|M2/01");

    checks::applyApprovals(issues, {{"bar:M1/01|M2/01", "crossing by design, TP"}, {"cover:X/01", ""}});
    CHECK(issues.size() == 2);
    CHECK(issues[0].severity == Severity::Info && issues[0].message.rfind("Approved: Bar clash", 0) == 0);
    CHECK(issues[0].message.find("(crossing by design, TP)") != std::string::npos);
    CHECK(issues[1].message.find("cover:X/01 matches no finding") != std::string::npos);

    // Cast-in findings: one per item and mark.
    CastInItem sleeve;
    sleeve.id = "SL1";
    sleeve.envelope = {{400, -50, -50}, {600, 50, 50}};
    Bar a2 = a;
    a2.id = "A2";
    const auto cast = checks::keepOutClashes({a, a2}, {checks::keepOutOf(sleeve)});
    CHECK(cast.size() == 1 && cast[0].key == "castin:SL1|M1/01" && cast[0].barIds.size() == 2);
    CHECK(cast[0].message.find("2 bar(s) of mark M1/01") != std::string::npos);
}

TEST_CASE("Clash rules: round-trip through the model JSON; tolerance applies") {
    Model m = examples::beamFrame();
    m.clashRules.barTolerance = 2;
    m.clashRules.castInClearance = 10;
    m.clashRules.approved = {{"bar:X|Y", "ok"}};
    const Model back = exchange::modelFromJson(exchange::modelToJson(m));
    CHECK(back.clashRules.barTolerance == 2 && back.clashRules.castInClearance == 10);
    CHECK(back.clashRules.approved.size() == 1 && back.clashRules.approved[0].note == "ok");
    // The unmatched approval is reported by the engine.
    const auto run = runDetailing(back);
    CHECK(std::any_of(run.issues.begin(), run.issues.end(),
                      [](const Issue& i) { return i.message.find("bar:X|Y matches no finding") != std::string::npos; }));
}

TEST_CASE("Clash status: new, active and resolved against the last run") {
    Bar a = straightBar("A", "M1", 20, {0, 0, 0}, {1000, 0, 0});
    Bar b = straightBar("B", "M2", 16, {500, -500, 10}, {500, 500, 10});
    a.mark = "M1/01";
    b.mark = "M2/01";
    auto first = checks::barClashes({a, b});
    checks::trackFindings(first, {});
    CHECK(first.size() == 1 && first[0].status == FindingStatus::New);
    CHECK(checks::openFindingKeys(first) == std::vector<std::string>({"bar:M1/01|M2/01"}));

    // Same clash again, plus last run's cover finding that has gone.
    auto second = checks::barClashes({a, b});
    checks::trackFindings(second, {"bar:M1/01|M2/01", "cover:M1/02"});
    CHECK(second.size() == 2 && second[0].status == FindingStatus::Active);
    CHECK(second[1].status == FindingStatus::Resolved && second[1].severity == Severity::Info);
    CHECK(second[1].message == "Resolved since the last run: cover:M1/02");

    // Approved findings are not open: an approved clash is neither new nor kept for next time.
    auto third = checks::barClashes({a, b});
    checks::applyApprovals(third, {{"bar:M1/01|M2/01", ""}});
    checks::trackFindings(third, {});
    CHECK(third[0].status == FindingStatus::None && checks::openFindingKeys(third).empty());

    // Result JSON carries status and the open keys; the CLI reads them back.
    Model m = examples::beamFrame();
    m.clashRules.previousKeys = {"cover:GONE"};
    const auto result = exchange::resultToJson(runDetailing(m), m);
    CHECK(result.find("\"status\": \"resolved\"") != std::string::npos);
    CHECK(exchange::openFindingKeysFromResult(result).empty());  // the examples are clean
    CHECK(exchange::modelFromJson(exchange::modelToJson(m)).clashRules.previousKeys == m.clashRules.previousKeys);
}

TEST_CASE("Openings: U-bars round wall openings") {
    const auto run = runDetailing(withOpenings());
    const auto ub = barsWith(run, "W1-UB-D1-");
    // Door to the wall base: horizontal U-bars at both jambs, vertical ones over the head only.
    CHECK(!ub.empty());
    // Jamb at x 2000: H10 U across the wall at 2000 - 30 - 5 = 1965, legs a lap (525) back.
    CHECK(std::any_of(ub.begin(), ub.end(), [](const Bar* b) {
        return b->dia == 10 && b->path[1].x == 1965 && b->shape.code == "21" && b->shape.dims[0] == 525;
    }));
    // Head at z 2100: H12 U at 2100 + 30 + 6 = 2136, legs 625 up.
    CHECK(std::any_of(ub.begin(), ub.end(), [](const Bar* b) {
        return b->dia == 12 && b->path[1].z == 2136 && b->path[0].z == 2136 + 625;
    }));
    CHECK(std::none_of(ub.begin(), ub.end(), [](const Bar* b) { return b->path[1].z < 1; }));  // none at the base
    CHECK(clashCount(run) == 0 && coverProblems(run).empty());

    Model off = withOpenings();
    off.standard.wallOpeningUBars = false;
    CHECK(barsWith(runDetailing(off), "-UB-").empty());
}

TEST_CASE("Walls: corner U-bar option at an L corner") {
    Model m = wallJunction(true);
    m.standard.wallCornerUBars = true;
    const auto run = runDetailing(m);
    const auto hu = barsWith(run, "SW-HU-");
    CHECK(!hu.empty());
    // One U per level closing SW's end: shape 21, legs a lap, across SW's faces (+-65 for H10).
    for (const auto* b : hu) {
        CHECK(b->shape.code == "21" && b->path.size() == 4);
        CHECK_NEAR(std::abs(b->path[2].x - b->path[1].x), 130, 1e-9);
        CHECK_NEAR(b->path[1].y, b->path[2].y, 1e-9);
    }
    // No L-bars left on SW's horizontals; same number of levels as U-bars per end.
    const auto sh = barsWith(run, "SW-H-");
    CHECK(std::none_of(sh.begin(), sh.end(), [](const Bar* b) { return b->shape.code == "11"; }));
    CHECK(hasIssue(run, "SW", "closed by U-bars"));
    CHECK(clashCount(run) == 0 && coverProblems(run).empty());

    // At a T the option does not apply: faces turn opposite ways.
    Model t = wallJunction(false);
    t.standard.wallCornerUBars = true;
    CHECK(barsWith(runDetailing(t), "-HU-").empty());
}

TEST_CASE("Walls: corner U-bars and opening U-bars need no clash fixes") {
    Model m = wallJunction(true);
    m.standard.wallCornerUBars = true;
    CHECK(!hasIssue(runDetailing(m), "SW", "Clash resolved"));
    CHECK(!hasIssue(runDetailing(withOpenings()), "W1", "Clash resolved"));
}

TEST_CASE("Clash resolver: cranks a straight bar locally over the other") {
    // Beam H20 along x at (y 500, z 60); slab H12 along y at (x 500, z 70), 40..960: 10 c/c, needs 16.
    const checks::Concrete c{{Box3{{0, 0, 0}, {1000, 1000, 500}}}, {}};
    std::vector<Bar> bars{straightBar("B", "B1", 20, {40, 500, 60}, {960, 500, 60}),
                          straightBar("S", "S1", 12, {500, 40, 70}, {500, 960, 70})};
    const auto notes = detailing::resolveClashes(bars, {}, c, {{"B1", 30}, {"S1", 25}}, {{"B1", 2}, {"S1", 1}});
    CHECK(notes.size() == 1 && notes[0].message.find("cranked 10 mm over/under") != std::string::npos);
    // Flat 2 x (12 + 20) = 64 over the crossing, slopes 6 x 10 = 60 each side.
    const auto& p = bars[1].path;
    CHECK(p.size() == 6);
    CHECK(p[1].y == 408 && p[1].z == 70 && p[2].y == 468 && p[2].z == 80 && p[3].y == 532 && p[4].y == 592);
    CHECK(p.front().z == 70 && p.back().z == 70);  // the rest of the bar stays in its mat
    // Developed: 368 + 60.83 + 64 + 60.83 + 368 = 921.7 -> 920, shape 99.
    CHECK(bars[1].shape.code == "99" && bars[1].shape.dims[0] == 920);
    CHECK(checks::barClashes(bars).empty());

    // Crank off: the whole bar steps instead.
    std::vector<Bar> whole{bars[0], straightBar("S", "S1", 12, {500, 40, 70}, {500, 960, 70})};
    detailing::ClashResolveOptions opt;
    opt.crank = false;
    detailing::resolveClashes(whole, {}, c, {{"B1", 30}, {"S1", 25}}, {{"B1", 2}, {"S1", 1}}, opt);
    CHECK(whole[1].path.size() == 2 && whole[1].path[0].z == 80);
}
