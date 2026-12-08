#include "rcd/geometry.hpp"
#include "test_framework.hpp"

using namespace rcd;

TEST_CASE("clip: segment through box") {
    const Box3 box{{0, 0, 0}, {10, 10, 10}};
    const auto s = clip({5, 5, -10}, {5, 5, 20}, box);
    CHECK(s.has_value());
    CHECK_NEAR(s->t0, 1.0 / 3.0, 1e-9);
    CHECK_NEAR(s->t1, 2.0 / 3.0, 1e-9);
    CHECK(!clip({20, 5, -10}, {20, 5, 20}, box).has_value());
}

TEST_CASE("lengthInside: touching a face counts as zero") {
    const Solid s({{{0, 0, 0}, {10, 10, 10}}});
    CHECK_NEAR(lengthInside({{5, 5, 10}, {5, 5, 30}}, s), 0.0, 1e-9);
    CHECK_NEAR(lengthInside({{5, 5, 5}, {5, 5, 30}}, s), 5.0, 1e-9);
}

TEST_CASE("Solid: overlapping boxes are not double counted") {
    const Solid s({{{0, 0, 0}, {10, 10, 10}}, {{0, 0, 5}, {10, 10, 15}}});
    CHECK_NEAR(lengthInside({{5, 5, -5}, {5, 5, 20}}, s), 15.0, 1e-9);
}

TEST_CASE("lengthInside: exclusion removes earlier pours") {
    const Solid a({{{0, 0, 0}, {10, 10, 10}}});
    const Solid b({{{0, 0, 5}, {10, 10, 20}}});
    CHECK_NEAR(lengthInside({{5, 5, 0}, {5, 5, 20}}, b, {&a}), 10.0, 1e-9);
}

TEST_CASE("Solid::split with level and plan break planes") {
    const Solid s({{{0, 0, 0}, {10, 10, 10}}});
    auto [lo, hi] = s.split({Axis::Z, 4});
    CHECK_NEAR(lo.bounds().max.z, 4, 1e-9);
    CHECK_NEAR(hi.bounds().min.z, 4, 1e-9);
    auto [left, right] = s.split({Axis::X, 7});
    CHECK_NEAR(left.bounds().max.x, 7, 1e-9);
    CHECK_NEAR(right.bounds().min.x, 7, 1e-9);
    auto [none, all] = s.split({Axis::Z, -1});
    CHECK(none.empty());
    CHECK(!all.empty());
}

TEST_CASE("Solid::topAt / bottomAt") {
    const Solid s({{{0, 0, 0}, {10, 10, 3}}, {{2, 2, 3}, {4, 4, 8}}});
    CHECK_NEAR(*s.topAt(3, 3), 8, 1e-9);
    CHECK_NEAR(*s.topAt(8, 8), 3, 1e-9);
    CHECK_NEAR(*s.bottomAt(3, 3), 0, 1e-9);
    CHECK(!s.topAt(20, 20).has_value());
}
