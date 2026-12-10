#pragma once
// Piled foundations (construction system PiledFoundation): pile caps and pile projection bars.
// Ground beams are beams (beam_detailer) that anchor into the caps (beamContext).
//
// Cap, cover c to every face, body x0..x1, y0..y1, z0..z1 (axis-aligned):
//   B1 (bottom.dia d1) along X at z0 + c + d1/2: U-bars, legs up the X faces;
//   B2 (d2 = d1) along Y on top of B1: U-bars, legs up the Y faces, inside B1's legs;
//   T1 / T2 (top) straight, cover to cover, T1 along X over T2; legs stop under T2;
//   sides: horizontal U-bars between the mats, one round each end of the cap per level, the
//   second one bar higher so the overlapping legs touch (a closed ring of two U-bars).
// Pile projection bars: barCount bars on a circle at cover, from a lap below the pile head up
// into the cap by `projection` (default lb,rqd at fyd, good bond, EC2 8.4.3), stopping under
// the cap's top mat; a shorter fit is reported.
#include <optional>
#include <vector>

#include "rcd/model.hpp"

namespace rcd::detailing {

struct FoundationDetail {
    std::vector<Bar> bars;
    std::vector<Issue> issues;
    double projection = 0;  // piles: length above the pile head (mm)
};

FoundationDetail detailPileCap(const PileCapInput& cap, const Box3& body, const DetailingStandard& st);

// Level the cap's bars leave free above the bottom mat: projection bars stop under it.
double capFreeTop(const PileCapDesign& d, const Box3& body);

struct CapOver {
    PileCapDesign design;
    Box3 body;
};
FoundationDetail detailPile(const PileInput& pile, const Box3& body, const std::optional<CapOver>& cap,
                            const DetailingStandard& st);

}  // namespace rcd::detailing
