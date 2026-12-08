// Convex pieces: sloped faces, raking joints, polygonal and round sections.
#include <cmath>

#include "rcd/checks/cover.hpp"
#include "rcd/codes/bs8666.hpp"
#include "rcd/engine.hpp"
#include "rcd/examples/two_storey_column.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/geometry.hpp"
#include "rcd/hosting/export_host.hpp"
#include "rcd/hosting/pour_builder.hpp"
#include "rcd/io/drawing_set.hpp"
#include "rcd/io/section_svg.hpp"
#include "test_framework.hpp"

using namespace rcd;

namespace {

// 1 m cube with the corner above x + z = 1000 cut off (a 45 degree raking face).
Piece wedge() {
    return *Piece::clipped({{0, 0, 0}, {1000, 1000, 1000}}, {Plane::through({1000, 0, 0}, {1, 0, 1})});
}

}  // namespace

TEST_CASE("Pieces: a sloped face clips segments and bounds top / bottom") {
    const Piece p = wedge();
    CHECK(!p.isBox());
    CHECK(p.vertices().size() == 6);       // triangular prism
    CHECK_NEAR(p.volume(), 5e8, 1e-3);     // half the cube
    // Along x at z 400: inside for x 0..600 of -100..1100.
    const auto s = p.clip({-100, 500, 400}, {1100, 500, 400});
    CHECK(s.has_value());
    CHECK_NEAR(s->t0, 100.0 / 1200, 1e-9);
    CHECK_NEAR(s->t1, 700.0 / 1200, 1e-9);
    CHECK_NEAR(*p.topAt(200, 500), 800, 1e-9);
    CHECK_NEAR(*p.bottomAt(200, 500), 0, 1e-9);
    CHECK(p.contains({500, 500, 499}) && !p.contains({500, 500, 501}));
    // Cut at z 500: the square 0..500 x 0..1000.
    CHECK(p.section({{0, 0, 1}, 500}).size() == 4);
}

TEST_CASE("Pieces: raking split of a solid; axis splits keep boxes") {
    const Solid cube{Box3{{0, 0, 0}, {1000, 1000, 1000}}};
    const auto [lo, hi] = cube.split(Plane::through({1000, 0, 0}, {1, 0, 1}));
    CHECK(lo.pieces().size() == 1 && hi.pieces().size() == 1);
    CHECK_NEAR(lo.pieces()[0].volume(), 5e8, 1e-3);
    CHECK_NEAR(hi.pieces()[0].volume(), 5e8, 1e-3);
    CHECK_NEAR(*hi.bottomAt(800, 500), 200, 1e-9);  // above the joint: soffit at 1000 - x

    const auto [a, b] = cube.split(BreakPlane{Axis::Z, 300});
    CHECK(a.isBoxes() && b.isBoxes());
    CHECK_NEAR(a.bounds().max.z, 300, 1e-9);

    // Touching across the joint is not overlapping; the cube overlaps both halves.
    CHECK(!intersect(lo.pieces()[0], hi.pieces()[0]).has_value());
    CHECK_NEAR(intersect(cube.pieces()[0], hi.pieces()[0])->volume(), 5e8, 1e-3);
}

TEST_CASE("Pieces: polygonal and round sections") {
    // Right triangle 1000 x 1000, 100 deep: 1000 * 1000 / 2 * 100 = 5e7.
    const Piece tri = prismPiece({{0, 0, 0}, {1000, 0, 0}, {0, 1000, 0}}, 0, 100);
    CHECK_NEAR(tri.volume(), 5e7, 1e-3);
    CHECK(tri.contains({200, 200, 50}) && !tri.contains({600, 600, 50}));
    CHECK_THROWS(prismPiece({{0, 0, 0}, {1000, 0, 0}, {500, 200, 0}, {1000, 1000, 0}, {0, 1000, 0}}, 0, 100));

    // 32-gon on a 300 radius, 1000 high: 0.5 * 32 * 300^2 * sin(2 pi / 32) * 1000 = 2.80930e8.
    const Piece col = roundPiece(0, 0, 300, 0, 1000);
    CHECK_NEAR(col.volume(), 0.5 * 32 * 300 * 300 * std::sin(2 * 3.14159265358979323846 / 32) * 1000, 1);
    CHECK_NEAR(col.volume(), 2.8093e8, 1e4);
    CHECK(col.contains({290, 0, 10}));
    CHECK(!col.contains({213, 213, 10}));  // radius 301
}

TEST_CASE("Pieces: cover under a sloped face uses the distance normal to it") {
    const checks::Concrete c{{wedge()}, {}};
    // (500, 500, 300): faces at x 0 (500), z 0 (300), y (500), and the slope:
    // (1000 - 500 - 300) / sqrt 2 = 141.42 (along x or z it would read 200).
    CHECK_NEAR(c.depth({500, 500, 300}), 200 / std::sqrt(2.0), 1e-6);
    CHECK(c.contains({500, 500, 300}) && !c.contains({800, 500, 300}));
}

TEST_CASE("Pieces: raking pour joint gives a tilted element cut and round-trips JSON") {
    const ConcreteElement wall{"W1", ElementKind::Wall, {{0, 0, 0}, {3000, 200, 3000}}, ""};
    const std::vector<PourOp> recipe{
        SplitOp{"W1", BreakPlane::of(Plane::through({3000, 0, 0}, {1, 0, 1})), "W1-a", "W1-b"},
        SequenceOp{"W1-a", 1}, SequenceOp{"W1-b", 2}};
    const auto pours = hosting::buildPours({wall}, recipe);
    CHECK(pours.size() == 2);
    // Each side holds half the wall: 3000 * 3000 / 2 * 200 = 9e8.
    CHECK_NEAR(pours[0].solid.pieces()[0].volume(), 9e8, 1e-2);
    const auto cuts = hosting::elementCuts(wall, pours);
    CHECK(cuts.size() == 1);
    CHECK(cuts.size() == 1 && cuts[0].plane.tilted.has_value());
    if (cuts.size() == 1 && cuts[0].plane.tilted) {
        CHECK_NEAR(cuts[0].plane.tilted->normal.x, std::sqrt(0.5), 1e-9);
        CHECK_NEAR(cuts[0].plane.tilted->offset, 3000 * std::sqrt(0.5), 1e-6);  // 2121.32
        CHECK_NEAR(cuts[0].extent.max.x - cuts[0].extent.min.x, 3000, 1e-6);
    }

    // Model JSON: element pieces and the tilted split survive a round trip.
    Model m;
    ConcreteElement sloped{"S1", ElementKind::Slab, {{0, 0, 0}, {1000, 1000, 1000}}, ""};
    sloped.shape = Solid({wedge()});
    m.elements = {wall, sloped};
    m.pourRecipe = recipe;
    const Model back = exchange::modelFromJson(exchange::modelToJson(m));
    CHECK(back.elements[1].shape.pieces().size() == 1);
    CHECK_NEAR(back.elements[1].shape.pieces()[0].volume(), 5e8, 1e-3);
    const auto* split = std::get_if<SplitOp>(&back.pourRecipe[0]);
    CHECK(split && split->plane.tilted && std::abs(split->plane.tilted->offset - 3000 * std::sqrt(0.5)) < 1e-9);
}

TEST_CASE("Round column: bars on a circle, shape 75 hoops, cover and clashes clean") {
    Model m = examples::twoStoreyColumn();
    for (auto& e : m.elements)
        if (e.id == "C1") {
            e.box = {{-250, -250, 0}, {250, 250, 6250}};
            e.shape = Solid({roundPiece(0, 0, 250, 0, 6250)});
        }
    auto& c = m.columns[0];
    c.column.diameter = 500;
    c.column.b = c.column.h = 500;
    c.design.barCount = 8;
    const auto run = runDetailing(m);

    int mains = 0, hoops = 0;
    for (const auto& b : run.bars) {
        if (b.memberId != "C1") continue;
        if (b.role == BarRole::Link) {
            ++hoops;
            // A = 500 - 2 x 40 = 420; lap l0 for H8, C32, good bond, 100% lapped:
            // fbd = 2.25 x 0.21 x 32^(2/3) / 1.5 = 3.175; lb,rqd = 8/4 x 434.8 / 3.175 = 273.9;
            // l0 = 1.5 x 273.9 = 410.8 -> 425 (25 mm rounding). L = pi (420 - 8) + 425 = 1719.3.
            CHECK(b.shape.code == "75");
            CHECK_NEAR(b.shape.dims[0], 420, 1e-9);
            CHECK_NEAR(b.shape.dims[1], 425, 1e-9);
            CHECK_NEAR(bs8666::totalLength(b.shape, b.dia), 3.14159265358979 * 412 + 425, 0.01);
            // Centreline on 250 - 40 - 4 = 206.
            CHECK_NEAR(std::hypot(b.path[0].x, b.path[0].y), 206, 1e-9);
        } else if (b.role == BarRole::Main) {
            ++mains;
            // 250 - 40 - 8 - 10 = 192 from the centre.
            CHECK_NEAR(std::hypot(b.path[0].x, b.path[0].y), 192, 1e-9);
        }
    }
    CHECK(mains == 8 * 2);  // two lifts
    CHECK(hoops > 20);
    for (const auto& i : run.issues) {
        CHECK(i.severity != Severity::Error);
        CHECK(i.key.empty());  // no clash, cover or outside findings
    }
}

TEST_CASE("Sloped slab: mats follow the soffit and top with cover square to the faces") {
    // 6000 x 4000 ramp rising 1 in 10 along X from z 3000, 250 thick square to the soffit
    // (251.25 measured vertically: 250 x sqrt(1.01)).
    const double sec = std::sqrt(1.01);
    const Plane soffit = Plane::through({0, 0, 3000}, {0.1, 0, -1});
    const Plane top = Plane::through({0, 0, 3000 + 250 * sec}, {-0.1, 0, 1});
    ConcreteElement el{"S1", ElementKind::Slab, {{0, 0, 3000}, {6000, 4000, 3600 + 250 * sec}}, ""};
    el.shape = Solid({*Piece::clipped(el.box, {soffit, top})});
    Model m;
    m.elements = {el};
    SlabInput s;
    s.id = "S1";
    s.elementId = "S1";
    s.design.freeEdgeUBars = false;
    m.slabs = {s};
    const auto run = runDetailing(m);

    const Bar* b1 = nullptr;
    const Bar* t1 = nullptr;
    for (const auto& b : run.bars) {
        if (!b1 && b.id.find("-B1-") != std::string::npos) b1 = &b;
        if (!t1 && b.id.find("-T1-") != std::string::npos) t1 = &b;
    }
    CHECK(b1 && t1);
    if (b1 && t1) {
        // B1 starts at x = 25 (end cover): soffit 3002.5 + (25 + 6) x sec = 3033.655.
        CHECK_NEAR(b1->path[0].x, 25, 1e-9);
        CHECK_NEAR(b1->path[0].z, 3002.5 + 31 * sec, 1e-6);
        // Rises 1 in 10: over 5950 in plan it climbs 595; 3D length 5950 x sqrt(1.01) = 5979.67.
        CHECK_NEAR(b1->path[1].z - b1->path[0].z, 595, 1e-6);
        CHECK_NEAR(polylineLength(b1->path), 5950 * sec, 1e-6);
        // T1: top at x 25 = 3002.5 + 251.25, less 31 x sec.
        CHECK_NEAR(t1->path[0].z, 3002.5 + 250 * sec - 31 * sec, 1e-6);
    }
    for (const auto& i : run.issues) {
        CHECK(i.severity != Severity::Error);
        CHECK(i.key.rfind("cover:", 0) != 0);
    }

    // With free-edge U-bars (every edge is free here): still no errors, cover or clash findings.
    m.slabs[0].design.freeEdgeUBars = true;
    const auto withU = runDetailing(m);
    int uBars = 0;
    for (const auto& b : withU.bars) uBars += b.id.find("-U-") != std::string::npos;
    CHECK(uBars > 0);
    for (const auto& i : withU.issues) {
        CHECK(i.severity != Severity::Error);
        CHECK(i.key.empty());
    }
}

TEST_CASE("L-shaped wall element: one wall member per straight leg, detailed clean") {
    // One element, two legs: along X (x 0..4000, y 0..200) and along Y (x 0..200, y 200..3000), 3000 high.
    ConcreteElement el{"WL", ElementKind::Wall, {{0, 0, 0}, {4000, 3000, 3000}}, ""};
    el.shape = Solid({Box3{{0, 0, 0}, {4000, 200, 3000}}, Box3{{0, 200, 0}, {200, 3000, 3000}}});
    Model m;
    m.elements = {el};
    m.walls = {{"WL", "WL", {}}};
    const Model n = normalised(m);
    CHECK(n.walls.size() == 2);
    CHECK(n.walls.size() == 2 && n.walls[0].id == "WL/1" && n.walls[1].id == "WL/2");
    CHECK(n.walls.size() == 2 && n.walls[1].leg && n.walls[1].leg->max.y == 3000);
    CHECK(normalised(n).walls.size() == 2);  // idempotent

    const auto run = runDetailing(m);
    int leg1 = 0, leg2 = 0;
    for (const auto& b : run.bars) {
        leg1 += b.memberId == "WL/1";
        leg2 += b.memberId == "WL/2";
    }
    CHECK(leg1 > 0 && leg2 > 0);
    for (const auto& i : run.issues) {
        CHECK(i.severity != Severity::Error);
        CHECK(i.key.empty());
    }
}

TEST_CASE("Sloped slab plans slice parallel to the soffit: each plan shows its whole mat") {
    const double sec = std::sqrt(1.01);
    ConcreteElement el{"S1", ElementKind::Slab, {{0, 0, 3000}, {6000, 4000, 3600 + 250 * sec}}, ""};
    el.shape = Solid({*Piece::clipped(el.box, {Plane::through({0, 0, 3000}, {0.1, 0, -1}),
                                               Plane::through({0, 0, 3000 + 250 * sec}, {-0.1, 0, 1})})});
    Model m;
    m.elements = {el};
    SlabInput s;
    s.id = "S1";
    s.elementId = "S1";
    s.design.freeEdgeUBars = false;
    m.slabs = {s};
    const auto run = runDetailing(m);
    int bottomBars = 0, topBars = 0;
    for (const auto& b : run.bars) (b.id.find("-B") != std::string::npos ? bottomBars : topBars)++;

    for (const auto mat : {io::SlabMat::Bottom, io::SlabMat::Top}) {
        io::ViewDef v;
        v.kind = io::ViewKind::SlabPlan;
        v.target = "S1";
        v.mat = mat;
        const auto cut = io::sectionCut(v, run, m);
        CHECK(cut && cut->datum.has_value());
        if (!cut) continue;
        // A bar 600 higher at the far end is still at the same height above the soffit.
        CHECK_NEAR(cut->level({6000, 0, 3600}), 0, 1e-9);
        const auto content = io::sectionContent(run, *cut);
        int bottom = 0, top = 0;
        for (const auto* b : content.projected) (b->id.find("-B") != std::string::npos ? bottom : top)++;
        CHECK(content.crossing.empty());
        if (mat == io::SlabMat::Bottom) CHECK(bottom == bottomBars && top == 0);
        else CHECK(top == topBars && bottom == 0);
    }
}
