#include "rcd/detailing/bar_runs.hpp"

#include <algorithm>

namespace rcd::detailing {

std::vector<OwnedStretch> ownership(Vec3 start, Vec3 dir, double length, const std::vector<Pour>& pours) {
    std::vector<const Pour*> sorted;
    for (const auto& p : pours) sorted.push_back(&p);
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const Pour* a, const Pour* b) { return a->sequence < b->sequence; });

    const Vec3 end = start + dir * length;
    std::vector<OwnedStretch> out;
    SpanSet taken;
    for (const auto* p : sorted) {
        const SpanSet mine = subtract(p->solid.spans(start, end), taken);
        for (const auto& s : mine) out.push_back({s.t0 * length, s.t1 * length, p});
        taken = unite([&] {
            SpanSet all = taken;
            all.insert(all.end(), mine.begin(), mine.end());
            return all;
        }());
    }
    std::sort(out.begin(), out.end(), [](const OwnedStretch& a, const OwnedStretch& b) { return a.from < b.from; });
    // Merge touching stretches of the same pour.
    std::vector<OwnedStretch> merged;
    for (const auto& s : out) {
        if (!merged.empty() && merged.back().pour == s.pour && s.from - merged.back().to < 1.0)
            merged.back().to = s.to;
        else
            merged.push_back(s);
    }
    return merged;
}

std::vector<RunSegment> splitAtJoints(Vec3 start, Vec3 dir, double length, const std::vector<Pour>& pours,
                                      double lap) {
    const auto own = ownership(start, dir, length, pours);
    if (own.size() <= 1) return {{0, length, true, true}};

    std::vector<RunSegment> segs;
    for (size_t i = 0; i < own.size(); ++i) {
        RunSegment s{i == 0 ? 0.0 : own[i].from, i + 1 == own.size() ? length : own[i].to, i == 0,
                     i + 1 == own.size()};
        // Project into a neighbour that is cast later.
        if (i > 0 && own[i].pour->sequence < own[i - 1].pour->sequence) s.from = std::max(0.0, s.from - lap);
        if (i + 1 < own.size() && own[i].pour->sequence < own[i + 1].pour->sequence)
            s.to = std::min(length, s.to + lap);
        segs.push_back(s);
    }
    return segs;
}

}  // namespace rcd::detailing
