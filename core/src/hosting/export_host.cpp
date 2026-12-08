#include "rcd/hosting/export_host.hpp"

#include <algorithm>
#include <cmath>

namespace rcd::hosting {

namespace {

std::string bestOf(const Bar& bar, const std::vector<const ConcreteElement*>& elements,
                   const std::string& preferredElementId) {
    std::string best;
    double bestLen = 0;
    double preferredLen = 0;
    for (const auto* ep : elements) {
        const auto& e = *ep;
        const double len = lengthInside(bar.path, Solid({e.box}));
        if (e.id == preferredElementId) preferredLen = len;
        if (len > bestLen) {
            bestLen = len;
            best = e.id;
        }
    }
    if (!preferredElementId.empty() && preferredLen > 0 && preferredLen >= bestLen - kExportTieTolerance)
        return preferredElementId;
    return best;
}

}  // namespace

std::string sourceElementHost(const Bar& bar, const std::vector<ConcreteElement>& elements,
                              const std::vector<std::string>& candidateIds,
                              const std::string& preferredElementId) {
    std::vector<const ConcreteElement*> candidates, all;
    for (const auto& e : elements) {
        all.push_back(&e);
        if (std::find(candidateIds.begin(), candidateIds.end(), e.id) != candidateIds.end())
            candidates.push_back(&e);
    }
    if (auto id = bestOf(bar, candidates, preferredElementId); !id.empty()) return id;
    return bestOf(bar, all, preferredElementId);
}

std::vector<ElementCut> elementCuts(const ConcreteElement& element, const std::vector<Pour>& pours) {
    constexpr double kTol = 0.5;
    const Box3& e = element.box;
    auto get = [](const Vec3& v, Axis a) { return a == Axis::X ? v.x : a == Axis::Y ? v.y : v.z; };
    auto inside = [&](const Box3& b, Vec3 p) {
        return p.x >= b.min.x && p.x <= b.max.x && p.y >= b.min.y && p.y <= b.max.y && p.z >= b.min.z && p.z <= b.max.z;
    };
    // The pour that casts a point (earliest in casting order), or nullptr.
    auto ownerAt = [&](Vec3 p) -> const Pour* {
        const Pour* best = nullptr;
        for (const auto& pour : pours)
            for (const auto& b : pour.solid.boxes())
                if (inside(b, p) && (!best || pour.sequence < best->sequence)) best = &pour;
        return best;
    };
    std::vector<ElementCut> cuts;
    // Grows the cut on this plane to cover `face`, or starts one.
    auto addFace = [&](Axis a, double value, const Box3& face) {
        for (auto& c : cuts)
            if (c.plane.axis == a && std::abs(c.plane.value - value) <= kTol) {
                c.extent.min = {std::min(c.extent.min.x, face.min.x), std::min(c.extent.min.y, face.min.y),
                                std::min(c.extent.min.z, face.min.z)};
                c.extent.max = {std::max(c.extent.max.x, face.max.x), std::max(c.extent.max.y, face.max.y),
                                std::max(c.extent.max.z, face.max.z)};
                return;
            }
        cuts.push_back({{a, value}, face});
    };
    for (const auto& pour : pours)
        for (const auto& b : pour.solid.boxes()) {
            const Box3 i{{std::max(e.min.x, b.min.x), std::max(e.min.y, b.min.y), std::max(e.min.z, b.min.z)},
                         {std::min(e.max.x, b.max.x), std::min(e.max.y, b.max.y), std::min(e.max.z, b.max.z)}};
            if (i.max.x - i.min.x <= kTol || i.max.y - i.min.y <= kTol || i.max.z - i.min.z <= kTol) continue;
            const Vec3 mid = (i.min + i.max) * 0.5;
            for (Axis a : {Axis::X, Axis::Y, Axis::Z})
                for (const double value : {get(i.min, a), get(i.max, a)}) {
                    if (value <= get(e.min, a) + kTol || value >= get(e.max, a) - kTol) continue;
                    // A cut only where different pours meet across the face (at its centre).
                    Vec3 below = mid, above = mid;
                    (a == Axis::X ? below.x : a == Axis::Y ? below.y : below.z) = value - 2 * kTol;
                    (a == Axis::X ? above.x : a == Axis::Y ? above.y : above.z) = value + 2 * kTol;
                    const Pour* p0 = ownerAt(below);
                    const Pour* p1 = ownerAt(above);
                    if (!p0 || !p1 || p0 == p1) continue;
                    Box3 face = i;
                    (a == Axis::X ? face.min.x : a == Axis::Y ? face.min.y : face.min.z) = value;
                    (a == Axis::X ? face.max.x : a == Axis::Y ? face.max.y : face.max.z) = value;
                    addFace(a, value, face);
                }
        }
    std::sort(cuts.begin(), cuts.end(), [](const ElementCut& x, const ElementCut& y) {
        return x.plane.axis != y.plane.axis ? x.plane.axis < y.plane.axis : x.plane.value < y.plane.value;
    });
    return cuts;
}

}  // namespace rcd::hosting
