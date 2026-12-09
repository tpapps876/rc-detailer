#pragma once
// Openings in walls and slabs: bars stop at the opening (less cover) and trimmer bars replace
// the cut area, half each side, extended an anchorage length beyond it.
#include <optional>
#include <vector>

#include "rcd/model.hpp"

namespace rcd::detailing {

// Splits a bar whose main (longest) segment passes through `zone`: each piece ends at the
// zone face. Returns the pieces (none if the zone swallows the bar, the bar itself if untouched).
// Pieces shorter than 2 dia are dropped. Shapes are recomputed from the paths.
std::vector<Bar> cutBar(const Bar& bar, const Box3& zone);

// Trimmer centres beside an opening edge: `count` bars from `start` stepping `outward` (+1/-1)
// at dia + max(dia, 25) (EC2 8.2(2) clear spacing, dg 20), skipping `occupied` centres closer
// than that, and staying inside [lo, hi]. May return fewer than `count` if it runs out of room.
std::vector<double> trimmerPositions(int count, double start, double outward, int dia,
                                     const std::vector<double>& occupied, double lo, double hi);

struct OpeningsInput {
    Axis normal;       // the member's thin direction: Z for slabs, across the wall for walls
    double cover = 0;  // cover to the opening faces and member edges
    int fck = 32, fyk = 500;
    Box3 member;       // the member's element box
    bool uBars = false;  // U-bars round the opening (walls, standard.wallOpeningUBars)
};

// Cuts `bars` (one member's) at the openings in that member and appends trimmers.
// Trimmers: per layer (bar direction, level through the member, dia), ceil(n/2) each side
// for n cut bars; length = opening + 2 x lbd, lbd = lb,rqd at fyd, good bond (EC2 8.4.3),
// rounded up like laps; clamped to the layer's extent.
// Diagonal bars at the opening corners, when the standard asks for them (openingDiagonals):
// one per face per corner, at 45 deg across the corner, clear of the opening grown by cover, 2 x lbd long,
// in the plane just inside the innermost layer of each face (clear of the mats and trimmers).
// Corners on a member edge (a door at the wall base) get none; diagonals are clipped to the
// member less cover and dropped if under lbd long.
// U-bars (in.uBars): wherever a bar is cut on both faces, a U across the thickness closes the
// cut ends at the opening face (cover + U radius from it), legs a tension lap back along the
// faces, coaxial with the cut bars (modelled as laps). Bars then stop, and trimmers start,
// 2 x the largest bar dia further from the opening, so the U fits between, and corner
// diagonals clear the U-bars by the same amount.
void applyOpenings(std::vector<Bar>& bars, const std::vector<Opening>& openings, const OpeningsInput& in,
                   const DetailingStandard& st, std::vector<Issue>& issues);

}  // namespace rcd::detailing
