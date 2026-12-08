#include "rcd/hosting/export_host.hpp"

#include <algorithm>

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

}  // namespace rcd::hosting
