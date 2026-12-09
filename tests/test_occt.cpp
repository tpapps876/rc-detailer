#include <cmath>

#include "rcd/occt/shape.hpp"
#include "test_framework.hpp"

using namespace rcd;
using occt::Shape;

namespace {

// L-shaped wall corner: 1000 x 200 along X and 200 x 1000 along Y, 3000 high, overlapping 200 x 200.
Solid lCorner() { return Solid({{{0, 0, 0}, {1000, 200, 3000}}, {{0, 0, 0}, {200, 1000, 3000}}}); }

}  // namespace

TEST_CASE("OCCT: box solids give the same answers as the engine's Solid") {
    const Solid s = lCorner();
    const Shape o = Shape::fromSolid(s);
    // (1000*200 + 200*1000 - 200*200) * 3000 = 1.08e9 mm3
    CHECK_NEAR(o.volume(), 1.08e9, 1);
    const Box3 b = o.bounds();
    CHECK_NEAR(b.max.x, 1000, 1e-6);
    CHECK_NEAR(b.max.y, 1000, 1e-6);
    CHECK_NEAR(b.max.z, 3000, 1e-6);

    // A bar along X at y 100: inside for x 0..1000 of -100..1100, t = 100/1200 .. 1100/1200.
    const Vec3 a{-100, 100, 1500}, e{1100, 100, 1500};
    const auto so = o.spans(a, e), ss = s.spans(a, e);
    CHECK(so.size() == 1 && ss.size() == 1);
    CHECK_NEAR(so[0].t0, 100.0 / 1200, 1e-9);
    CHECK_NEAR(so[0].t1, 1100.0 / 1200, 1e-9);
    CHECK_NEAR(so[0].t0, ss[0].t0, 1e-9);
    CHECK_NEAR(so[0].t1, ss[0].t1, 1e-9);

    CHECK_NEAR(*o.topAt(100, 100), 3000, 1e-6);
    CHECK_NEAR(*o.bottomAt(100, 100), 0, 1e-6);
    CHECK(!o.topAt(500, 500).has_value() && !s.topAt(500, 500).has_value());
    CHECK(o.contains({100, 900, 10}) && s.contains({100, 900, 10}));
    CHECK(!o.contains({500, 500, 10}) && !s.contains({500, 500, 10}));

    // Axis-aligned split at a level, as the engine does: 1000 below, 2000 above.
    const auto [lo, hi] = o.split(BreakPlane{Axis::Z, 1000}.plane());
    CHECK_NEAR(lo.volume(), 3.6e8, 1);
    CHECK_NEAR(hi.volume(), 7.2e8, 1);
}

TEST_CASE("OCCT: sloped joint splits a 1 m cube into a triangular prism") {
    const Shape cube = Shape::box({{0, 0, 0}, {1000, 1000, 1000}});
    // Plane x + z = 500: below it a right triangle 500 x 500 in XZ, 1000 deep: 500*500/2*1000.
    const auto [below, above] = cube.split(Plane::through({0, 0, 500}, {1, 0, 1}));
    CHECK_NEAR(below.volume(), 1.25e8, 1);
    CHECK_NEAR(above.volume(), 1e9 - 1.25e8, 1);
    CHECK_NEAR(*below.topAt(100, 500), 400, 1e-6);
    const auto bp = below.asPieces();  // convex with one sloped face: one piece, one cut
    CHECK(bp && bp->pieces().size() == 1 && bp->pieces()[0].cuts().size() == 1);
    CHECK(bp && std::abs(bp->pieces()[0].volume() - 1.25e8) < 1);
}

TEST_CASE("OCCT: round column and sloped slab") {
    const Shape col = Shape::cylinder({0, 0, 0}, 150, 3000);
    CHECK_NEAR(col.volume(), M_PI * 150 * 150 * 3000, 10);  // 212,057,504 mm3
    CHECK_NEAR(*col.topAt(0, 0), 3000, 1e-6);
    CHECK(col.contains({140, 0, 10}));
    CHECK(!col.contains({112.5, 112.5, 10}));  // radius 159 > 150
    CHECK(!col.asPieces().has_value());  // curved: importers recognise round columns instead

    // Soffit rising 500 over 4000 in Y, 250 thick: at y 2000 the soffit is 3250, the top 3500.
    const Shape slab = Shape::slab({{0, 0, 3000}, {5000, 0, 3000}, {5000, 4000, 3500}, {0, 4000, 3500}}, 250);
    CHECK_NEAR(*slab.bottomAt(2500, 2000), 3250, 1e-6);
    CHECK_NEAR(*slab.topAt(2500, 2000), 3500, 1e-6);
    CHECK_NEAR(slab.volume(), 5000.0 * 4000 * 250, 1);  // vertical extrusion: plan area x thickness
}

TEST_CASE("OCCT: solids come back as engine pieces (boxes where axis-aligned)") {
    const auto l = Shape::fromSolid(lCorner()).asPieces();
    CHECK(l.has_value());
    CHECK(l && l->pieces().size() == 2 && l->isBoxes());  // split at the re-entrant face: two boxes
    CHECK(l && l->contains({100, 900, 10}) && !l->contains({500, 500, 10}));

    // 3000 x 3000 wall, 200 thick, with a 1000 x 1000 opening in the middle:
    // 3000*200*3000 - 1000*200*1000 = 1.6e9; split at the opening's faces: 4 boxes.
    const Shape wall = Shape::box({{0, 0, 0}, {3000, 200, 3000}}).cut(Shape::box({{1000, -1, 1000}, {2000, 201, 2000}}));
    CHECK_NEAR(wall.volume(), 1.6e9, 1);
    const auto w = wall.asPieces();
    CHECK(w && w->pieces().size() == 4 && w->isBoxes());
    CHECK(w && !w->contains({1500, 100, 1500}));
}

TEST_CASE("OCCT: shapes round-trip through .brep text") {
    const Shape col = Shape::cylinder({100, 200, 0}, 200, 1000);
    const Shape back = Shape::readBrep(col.writeBrep());
    CHECK_NEAR(back.volume(), col.volume(), 1e-3);
    CHECK_THROWS(Shape::readBrep("not a shape"));
    CHECK(Shape().empty() && Shape().volume() == 0);
}

TEST_CASE("OCCT: non-convex sloped solid decomposes into convex pieces of the same volume") {
    // The L corner cut by a raking plane x + z = 2000 (kept below): the volume of the L below it.
    // Leg along X (x 0..1000, y 0..200): z <= 2000 - x, area under = 2000*1000 - 1000^2/2 = 1.5e6
    //   per mm of y -> 1.5e6 * 200 = 3.0e8. Leg along Y (x 0..200, y 200..1000): z <= 2000 - x,
    //   area = 2000*200 - 200^2/2 = 380,000 per mm of y -> 380,000 * 800 = 3.04e8. Total 6.04e8.
    const auto [below, above] = Shape::fromSolid(lCorner()).split(Plane::through({2000, 0, 0}, {1, 0, 1}));
    CHECK_NEAR(below.volume(), 6.04e8, 10);
    const auto p = below.asPieces();
    CHECK(p.has_value());
    double v = 0;
    if (p)
        for (const auto& piece : p->pieces()) v += piece.volume();
    CHECK_NEAR(v, 6.04e8, 10);
}
