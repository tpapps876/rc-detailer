#pragma once
// Wall detailing: vertical bars per face with starters and lifts spliced at slab pours
// (like columns), horizontal bars outside them lapped at vertical joints by pour sequence.
#include <optional>
#include <string>
#include <vector>

#include "rcd/detailing/junctions.hpp"
#include "rcd/model.hpp"

namespace rcd::detailing {

struct WallDetail {
    std::vector<Bar> bars;
    std::vector<Issue> issues;
    double lapVertical = 0;
    std::vector<double> spliceLevels;
};

// An end of this wall that frames into another wall (a T-junction stem, or the stem of an
// L corner). Coordinates are along this wall (u) and across it (v).
struct WallEnd {
    bool atStart = true;    // the end at the wall's lower u
    std::string throughId;  // the wall it frames into
    double nearU = 0;       // through wall's near face: verticals stop here
    double barU = 0;        // horizontals turn here, just inside the through wall's far verticals
    double lo = 0, hi = 0;  // room for the turned legs along the through wall (v), inside its cover
};

// A bar line crossing this wall, at a position along it (u), that its verticals step off.
struct CrossingLine {
    double u = 0;
    int dia = 0;
};

// What other members do to this wall at its junctions.
struct WallContext {
    // A slab flush with the wall top: verticals stop under its top mat and bob into it.
    std::optional<SlabTopMat> head;
    // Ends framing into other walls: horizontals run through and turn along the far face,
    // the turned leg a lap long so it laps with the through wall's far-face bars.
    std::vector<WallEnd> ends;
    // Horizontal bar bands of the walls this one frames into: its horizontals move up off them.
    std::vector<Span> keepOutZ;
    // Horizontals of walls framing into this one: its verticals step off them.
    std::vector<CrossingLine> crossings;
    // Openings in this wall: bars stop, trimmers added.
    std::vector<Opening> openings;
};

// Of two perpendicular walls that meet: a wall whose end meets the other's side is the stem
// (T-junction). At an L corner (both ends meet), the shorter wall is the stem (then higher id).
WallContext wallContext(const WallInput& wall, const std::vector<WallInput>& walls,
                        const std::vector<SlabInput>& slabs, const std::vector<Opening>& openings,
                        const std::vector<ConcreteElement>& elements, const DetailingStandard& st);

// Horizontal bar levels: from firstLinkOffset at the bar spacing, below any head bobs, moved
// up off the keep-out bands.
std::vector<double> wallHorizontalLevels(const WallInput& wall, const Box3& box, const DetailingStandard& st,
                                         const std::optional<SlabTopMat>& head, const std::vector<Span>& keepOutZ);

WallDetail detailWall(const WallInput& wall, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st, const WallContext& ctx = {});

}  // namespace rcd::detailing
