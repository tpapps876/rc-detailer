#pragma once
// User detailing zones (Model::zones): which bars a slab layer gets where zones apply.
// Pure layout: positions across the layer (v: y for bars along X, x for bars along Y).
#include <string>
#include <vector>

#include "rcd/model.hpp"

namespace rcd::detailing {

// A stretch [lo, hi] of v detailed with one mat: the base design (zone null) or a Replace zone.
struct Band {
    double lo = 0, hi = 0;
    BarMat mat;
    const DetailingZone* zone = nullptr;
};

// The zones of one layer of a slab: named for it, or (no member) overlapping its element.
std::vector<const DetailingZone*> zonesFor(const std::vector<DetailingZone>& zones, const std::string& memberId,
                                           const Box3& element, const std::string& layer);

// The region's band across the layer: its y extent for bars along X, its x extent otherwise.
std::pair<double, double> bandOf(const DetailingZone& zone, bool alongX);

// [v0, v1] cut into bands: at each v the highest-priority Replace zone covering it (equal
// priority: the first listed), else the base mat. Bands narrower than 1 mm are dropped.
std::vector<Band> layerBands(double v0, double v1, const BarMat& base, const std::vector<const DetailingZone*>& zones,
                             bool alongX);

struct BandPosition {
    double v = 0;
    std::size_t band = 0;
};
// Bar positions: each band's bars no further apart than its spacing, starting half a spacing in
// from a band edge shared with another band (so bars either side of the edge are at most the
// mean of the two spacings apart) and on v0 / v1 at the ends. One band gives
// positionsAtSpacing(v0, v1, spacing).
std::vector<BandPosition> bandPositions(const std::vector<Band>& bands);

// Add zone: extra bars between the layer's bars (sorted `layer`): midpoints of consecutive
// bars inside [lo, hi]; every n-th of them, n = spacing / the layer's gap rounded (at least 1).
std::vector<double> addedPositions(const std::vector<double>& layer, double lo, double hi, double spacing);

// Add zones of one layer whose regions overlap: the higher priority (equal: the first) is
// kept; the others are dropped and reported (WARNING).
std::vector<const DetailingZone*> resolveAdds(const std::vector<const DetailingZone*>& zones,
                                              const std::string& memberId, std::vector<Issue>& issues);

}  // namespace rcd::detailing
