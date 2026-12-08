#include "rcd/hosting/pour_relations.hpp"

#include <algorithm>
#include <map>

namespace rcd::hosting {
namespace {

Box3 grow(Box3 b, double d) {
    b.min = b.min - Vec3{d, d, d};
    b.max = b.max + Vec3{d, d, d};
    return b;
}

bool boxesMeet(const Box3& a, const Box3& b) {
    return a.min.x <= b.max.x && a.max.x >= b.min.x && a.min.y <= b.max.y && a.max.y >= b.min.y &&
           a.min.z <= b.max.z && a.max.z >= b.min.z;
}

bool solidMeets(const Solid& s, const Box3& box) {
    // Bounds of each piece: exact for boxes, a little generous for sloped pieces.
    return std::any_of(s.pieces().begin(), s.pieces().end(), [&](const Piece& p) { return boxesMeet(p.bounds(), box); });
}

bool solidsMeet(const Solid& a, const Solid& b) {
    return std::any_of(a.pieces().begin(), a.pieces().end(), [&](const Piece& x) { return solidMeets(b, x.bounds()); });
}

bool contains(const std::vector<std::string>& v, const std::string& s) {
    return std::find(v.begin(), v.end(), s) != v.end();
}

}  // namespace

std::vector<Issue> assignCastInPours(std::vector<CastInItem>& items, const std::vector<Pour>& pours) {
    std::vector<const Pour*> sorted;
    for (const auto& p : pours) sorted.push_back(&p);
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const Pour* a, const Pour* b) { return a->sequence < b->sequence; });

    std::vector<Issue> issues;
    for (auto& item : items) {
        if (item.pourOverridden) continue;
        item.pourId.clear();
        const Box3 env = grow(item.envelope, kCastInTouchTolerance);
        for (const auto* p : sorted)
            if (solidMeets(p->solid, env)) {
                item.pourId = p->id;
                break;
            }
        if (item.pourId.empty())
            issues.push_back({Severity::Error, "", "Cast-in item " + item.id + " is not in or on any pour"});
    }
    return issues;
}

std::vector<PourInteraction> interactions(const std::string& focusPourId, const std::vector<Pour>& pours,
                                          const std::vector<Bar>& bars) {
    const auto focus = std::find_if(pours.begin(), pours.end(), [&](const Pour& p) { return p.id == focusPourId; });
    if (focus == pours.end()) return {};

    std::vector<PourInteraction> out;
    for (const auto& p : pours) {
        if (p.id == focusPourId) continue;
        PourInteraction pi{p.id, solidsMeet(focus->solid, p.solid), 0, 0};
        for (const auto& b : bars) {
            if (b.hostPourId == focusPourId && contains(b.pours, p.id)) pi.barsOut += b.count;
            if (b.hostPourId == p.id && contains(b.pours, focusPourId)) pi.barsIn += b.count;
        }
        if (pi.touches || pi.barsOut || pi.barsIn) out.push_back(pi);
    }
    std::map<std::string, int> seq;
    for (const auto& p : pours) seq[p.id] = p.sequence;
    std::stable_sort(out.begin(), out.end(),
                     [&](const PourInteraction& a, const PourInteraction& b) { return seq[a.pourId] < seq[b.pourId]; });
    return out;
}

}  // namespace rcd::hosting
