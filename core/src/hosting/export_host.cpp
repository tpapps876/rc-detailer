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
        const double len = lengthInside(bar.path, e.solid());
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
    const Solid shape = element.solid();
    // The pour that casts a point (earliest in casting order), or nullptr.
    auto ownerAt = [&](Vec3 p) -> const Pour* {
        const Pour* best = nullptr;
        for (const auto& pour : pours)
            for (const auto& piece : pour.solid.pieces())
                if (piece.contains(p, 1e-6) && (!best || pour.sequence < best->sequence)) best = &pour;
        return best;
    };
    auto samePlane = [&](const BreakPlane& a, const BreakPlane& b) {
        if (a.tilted.has_value() != b.tilted.has_value()) return false;
        if (!a.tilted) return a.axis == b.axis && std::abs(a.value - b.value) <= kTol;
        return length(a.tilted->normal - b.tilted->normal) < 1e-6 && std::abs(a.tilted->offset - b.tilted->offset) <= kTol;
    };
    std::vector<ElementCut> cuts;
    // Grows the cut on this plane to cover `face`, or starts one.
    auto addFace = [&](const BreakPlane& plane, const Box3& face) {
        for (auto& c : cuts)
            if (samePlane(c.plane, plane)) {
                c.extent.min = {std::min(c.extent.min.x, face.min.x), std::min(c.extent.min.y, face.min.y),
                                std::min(c.extent.min.z, face.min.z)};
                c.extent.max = {std::max(c.extent.max.x, face.max.x), std::max(c.extent.max.y, face.max.y),
                                std::max(c.extent.max.z, face.max.z)};
                return;
            }
        cuts.push_back({plane, face});
    };
    for (const auto& pour : pours)
        for (const auto& pp : pour.solid.pieces())
            for (const auto& ep : shape.pieces()) {
                const auto in = intersect(pp, ep);
                if (!in) continue;
                const auto verts = in->vertices();
                for (const auto& plane : in->faces()) {
                    // The face: the piece's vertices on this plane.
                    std::vector<Vec3> face;
                    for (const auto& v : verts)
                        if (std::abs(plane.side(v)) <= 1e-6) face.push_back(v);
                    if (face.size() < 3) continue;
                    Vec3 mid{};
                    for (const auto& v : face) mid = mid + v;
                    mid = mid * (1.0 / static_cast<double>(face.size()));
                    // A cut only inside the element, where different pours meet (at the face centre).
                    const Vec3 below = mid - plane.normal * (2 * kTol), above = mid + plane.normal * (2 * kTol);
                    if (!shape.contains(below) || !shape.contains(above)) continue;
                    const Pour* p0 = ownerAt(below);
                    const Pour* p1 = ownerAt(above);
                    if (!p0 || !p1 || p0 == p1) continue;
                    Box3 extent{face.front(), face.front()};
                    for (const auto& v : face) {
                        extent.min = {std::min(extent.min.x, v.x), std::min(extent.min.y, v.y), std::min(extent.min.z, v.z)};
                        extent.max = {std::max(extent.max.x, v.x), std::max(extent.max.y, v.y), std::max(extent.max.z, v.z)};
                    }
                    // One orientation per plane: normals point to +ve axis / up.
                    Plane up = plane;
                    if (up.normal.z < -1e-12 || (std::abs(up.normal.z) <= 1e-12 &&
                                                 (up.normal.y < -1e-12 || (std::abs(up.normal.y) <= 1e-12 && up.normal.x < 0))))
                        up = up.flipped();
                    addFace(BreakPlane::of(up), extent);
                }
            }
    std::sort(cuts.begin(), cuts.end(), [](const ElementCut& x, const ElementCut& y) {
        if (x.plane.tilted.has_value() != y.plane.tilted.has_value()) return !x.plane.tilted.has_value();
        if (x.plane.tilted) return x.plane.tilted->offset < y.plane.tilted->offset;
        return x.plane.axis != y.plane.axis ? x.plane.axis < y.plane.axis : x.plane.value < y.plane.value;
    });
    return cuts;
}

}  // namespace rcd::hosting
