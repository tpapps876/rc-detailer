#pragma once
// Bar vs concrete: bars must lie inside the concrete with at least the cover the code allows.
// Part of the integral clash checks (bar vs bar and bar vs cast-in are in clash.hpp).
#include <map>
#include <string>
#include <vector>

#include "rcd/geometry.hpp"
#include "rcd/model.hpp"

namespace rcd::checks {

// The concrete as the union of `solid` pieces less `voids` (openings).
struct Concrete {
    std::vector<Piece> solid;
    std::vector<Box3> voids;

    bool contains(Vec3 p) const;
    // Distance from p to the concrete surface along the six axis directions and the normals of
    // any sloped faces of the pieces holding p (the least). Exact at faces and outside corners;
    // at re-entrant corners it overestimates (the true distance is diagonal). 0 if p is not inside.
    double depth(Vec3 p) const;
};

// Tolerance (mm) for points on the surface and for cover shortfalls.
constexpr double kCoverTolerance = 0.5;

// Points along each bar centreline (vertices and every `step` mm) are checked:
//  * outside the concrete -> ERROR, one per member/mark with the worst distance outside;
//  * surface cover (depth - dia/2) below ec2::minPlacedCover(nominal cover of the bar's member)
//    -> WARNING, one per member/mark with the worst cover.
// Bars whose member has no entry in `nominalCover` are checked for leaving the concrete only.
std::vector<Issue> concreteCover(const std::vector<Bar>& bars, const Concrete& concrete,
                                 const std::map<std::string, double>& nominalCover, double step = 100);

}  // namespace rcd::checks
