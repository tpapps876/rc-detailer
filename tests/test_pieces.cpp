// Convex pieces: sloped faces, raking joints, polygonal and round sections.
#include <cmath>

#include "rcd/checks/cover.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/geometry.hpp"
#include "rcd/hosting/export_host.hpp"
#include "rcd/hosting/pour_builder.hpp"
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
