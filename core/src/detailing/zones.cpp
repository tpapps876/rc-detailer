#include "rcd/detailing/zones.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "rcd/detailing/slab_detailer.hpp"

namespace rcd::detailing {
namespace {

bool overlaps(const Box3& a, const Box3& b) {
    return a.min.x < b.max.x && b.min.x < a.max.x && a.min.y < b.max.y && b.min.y < a.max.y && a.min.z < b.max.z &&
           b.min.z < a.max.z;
}

// Wins over `other` where both apply: higher priority, else listed first (lower address in the
// model's vector, which zonesFor keeps in order).
bool beats(const DetailingZone* a, const DetailingZone* b) {
    return a->priority != b->priority ? a->priority > b->priority : a < b;
}

}  // namespace

std::vector<const DetailingZone*> zonesFor(const std::vector<DetailingZone>& zones, const std::string& memberId,
                                           const Box3& element, const std::string& layer) {
    std::vector<const DetailingZone*> out;
    for (const auto& z : zones)
        if (z.layer == layer && (z.memberId.empty() ? overlaps(z.region, element) : z.memberId == memberId))
            out.push_back(&z);
    return out;
}

std::pair<double, double> bandOf(const DetailingZone& zone, bool alongX) {
    return alongX ? std::pair{zone.region.min.y, zone.region.max.y} : std::pair{zone.region.min.x, zone.region.max.x};
}

std::vector<Band> layerBands(double v0, double v1, const BarMat& base, const std::vector<const DetailingZone*>& zones,
                             bool alongX) {
    // Cut at every zone edge inside the range, then give each piece its winner.
    std::set<double> cuts{v0, v1};
    std::vector<const DetailingZone*> replace;
    for (const auto* z : zones)
        if (z->mode == ZoneMode::Replace) {
            replace.push_back(z);
            const auto [lo, hi] = bandOf(*z, alongX);
            for (double c : {lo, hi})
                if (c > v0 && c < v1) cuts.insert(c);
        }
    std::vector<Band> bands;
    for (auto it = cuts.begin(); std::next(it) != cuts.end(); ++it) {
        const double lo = *it, hi = *std::next(it), mid = (lo + hi) / 2;
        const DetailingZone* win = nullptr;
        for (const auto* z : replace) {
            const auto [zlo, zhi] = bandOf(*z, alongX);
            if (mid > zlo && mid < zhi && (!win || beats(z, win))) win = z;
        }
        if (!bands.empty() && bands.back().zone == win) {
            bands.back().hi = hi;  // same owner: one band
            continue;
        }
        bands.push_back({lo, hi, win ? win->mat : base, win});
    }
    // Slivers (< 1 mm) join their neighbour.
    std::vector<Band> out;
    for (const auto& b : bands) {
        if (b.hi - b.lo < 1.0 && !out.empty()) {
            out.back().hi = b.hi;
            continue;
        }
        if (!out.empty() && out.back().hi - out.back().lo < 1.0) {
            const double lo = out.back().lo;
            out.back() = b;
            out.back().lo = lo;
            continue;
        }
        out.push_back(b);
    }
    return out;
}

std::vector<BandPosition> bandPositions(const std::vector<Band>& bands) {
    std::vector<BandPosition> out;
    for (std::size_t i = 0; i < bands.size(); ++i) {
        const Band& b = bands[i];
        if (b.mat.spacing <= 0) continue;
        const double from = i == 0 ? b.lo : b.lo + b.mat.spacing / 2;
        const double to = i + 1 == bands.size() ? b.hi : b.hi - b.mat.spacing / 2;
        if (to < from) {
            out.push_back({(b.lo + b.hi) / 2, i});  // narrower than a spacing: one bar in the middle
            continue;
        }
        for (double v : positionsAtSpacing(from, to, b.mat.spacing)) out.push_back({v, i});
    }
    return out;
}

std::vector<double> addedPositions(const std::vector<double>& layer, double lo, double hi, double spacing) {
    std::vector<double> mids;
    for (std::size_t i = 0; i + 1 < layer.size(); ++i) {
        const double m = (layer[i] + layer[i + 1]) / 2;
        if (m >= lo && m <= hi) mids.push_back(m);
    }
    if (spacing <= 0 || mids.size() < 2) return mids;
    // Every step-th midpoint: the spacing in whole gaps of the layer.
    const auto step = static_cast<std::size_t>(std::max(1L, std::lround(spacing / (mids[1] - mids[0]))));
    std::vector<double> out;
    for (std::size_t i = 0; i < mids.size(); i += step) out.push_back(mids[i]);
    return out;
}

std::vector<const DetailingZone*> resolveAdds(const std::vector<const DetailingZone*>& zones,
                                              const std::string& memberId, std::vector<Issue>& issues) {
    std::vector<const DetailingZone*> adds;
    for (const auto* z : zones)
        if (z->mode == ZoneMode::Add) adds.push_back(z);
    std::vector<const DetailingZone*> kept;
    for (const auto* z : adds) {
        const auto rival = std::find_if(adds.begin(), adds.end(), [&](const DetailingZone* o) {
            return o != z && beats(o, z) && o->region.min.x < z->region.max.x && z->region.min.x < o->region.max.x &&
                   o->region.min.y < z->region.max.y && z->region.min.y < o->region.max.y;
        });
        if (rival == adds.end()) {
            kept.push_back(z);
            continue;
        }
        issues.push_back({Severity::Warning, memberId,
                          "Zone " + z->id + " (" + z->layer + " add) overlaps zone " + (*rival)->id +
                              " of higher priority: not applied"});
    }
    return kept;
}

}  // namespace rcd::detailing
