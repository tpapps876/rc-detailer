#include "rcd/hosting/pour_hosting.hpp"

#include <algorithm>

namespace rcd::hosting {
namespace {

// Pours sorted by sequence, each paired with the solids of all earlier pours,
// so overlapping (junction) concrete is owned by the earliest pour only.
struct OrderedPour {
    const Pour* pour;
    std::vector<const Solid*> earlier;
};

std::vector<OrderedPour> orderPours(const std::vector<Pour>& pours) {
    std::vector<const Pour*> sorted;
    for (const auto& p : pours) sorted.push_back(&p);
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const Pour* a, const Pour* b) { return a->sequence < b->sequence; });
    std::vector<OrderedPour> out;
    std::vector<const Solid*> earlier;
    for (const auto* p : sorted) {
        out.push_back({p, earlier});
        earlier.push_back(&p->solid);
    }
    return out;
}

const Pour* findPour(const std::vector<Pour>& pours, const std::string& id) {
    const auto it = std::find_if(pours.begin(), pours.end(), [&](const Pour& p) { return p.id == id; });
    return it == pours.end() ? nullptr : &*it;
}

}  // namespace

std::vector<const Pour*> poursTraversed(const Bar& bar, const std::vector<Pour>& pours) {
    std::vector<const Pour*> result;
    for (const auto& op : orderPours(pours))
        if (lengthInside(bar.path, op.pour->solid, op.earlier) > kContainmentTolerance)
            result.push_back(op.pour);
    return result;
}

void assignHosts(std::vector<Bar>& bars, const std::vector<Pour>& pours) {
    const auto ordered = orderPours(pours);
    for (auto& bar : bars) {
        bar.pours.clear();
        bar.projection = 0;
        bar.projectsInto.clear();
        bar.projections.clear();

        std::vector<std::pair<const Pour*, double>> traversed;  // in sequence order
        for (const auto& op : ordered) {
            const double len = lengthInside(bar.path, op.pour->solid, op.earlier);
            if (len > kContainmentTolerance) traversed.emplace_back(op.pour, len);
        }
        for (const auto& [p, len] : traversed) bar.pours.push_back(p->id);

        if (traversed.empty()) {
            if (!bar.hostOverridden) bar.hostPourId.clear();
            continue;
        }
        if (!bar.hostOverridden) bar.hostPourId = traversed.front().first->id;

        const Pour* host = findPour(pours, bar.hostPourId);
        if (!host) continue;
        for (const auto& [p, len] : traversed) {
            if (p->sequence <= host->sequence) continue;
            bar.projection += len;
            bar.projections.emplace_back(p->id, len);
            if (bar.projectsInto.empty()) bar.projectsInto = p->id;
        }
    }
}

std::vector<Issue> checkSequencing(const std::vector<Bar>& bars, const std::vector<Pour>& pours) {
    std::vector<Issue> issues;
    for (const auto& bar : bars) {
        if (bar.hostPourId.empty()) {
            issues.push_back({Severity::Error, bar.memberId, "Bar " + bar.id + " is not inside any pour"});
            continue;
        }
        const Pour* host = findPour(pours, bar.hostPourId);
        if (!host) {
            issues.push_back({Severity::Error, bar.memberId,
                              "Bar " + bar.id + " hosted by unknown pour " + bar.hostPourId});
            continue;
        }
        for (const auto& id : bar.pours) {
            const Pour* p = findPour(pours, id);
            if (p && p->sequence < host->sequence)
                issues.push_back({Severity::Error, bar.memberId,
                                  "Bar " + bar.id + " is hosted by " + host->id + " (seq " +
                                      std::to_string(host->sequence) + ") but passes through " + p->id +
                                      ", which is cast earlier (seq " + std::to_string(p->sequence) + ")"});
        }
    }
    return issues;
}

}  // namespace rcd::hosting
