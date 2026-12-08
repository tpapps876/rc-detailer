#pragma once
// Clash checks between bars and cast-in items.
#include <cstddef>
#include <vector>

#include "rcd/model.hpp"

namespace rcd::checks {

// Clearance required between a bar surface and a cast-in item (mm).
constexpr double kCastInClearance = 0.0;

// Whether a bar's surface (plus clearance) enters the item.
bool barHitsCastIn(const Bar& bar, const CastInItem& item, double clearance = kCastInClearance);

// A bar clashes if its centreline, grown by its radius plus clearance, enters the item.
// One issue per item and mark, with the number of bars.
std::vector<Issue> castInClashes(const std::vector<Bar>& bars, const std::vector<CastInItem>& items,
                                 double clearance = kCastInClearance);

// Overlap (mm) below which two bar surfaces count as touching, not clashing.
constexpr double kBarContactTolerance = 0.5;

// One clashing pair: bar indices, centreline distance, what it needs (sum of radii), where.
struct BarClash {
    std::size_t a = 0, b = 0;
    double distance = 0, need = 0;
    Vec3 at;  // midway between the closest points
};

// Every pair of bars whose surfaces overlap by more than `tolerance` (see barClashes).
std::vector<BarClash> findBarClashes(const std::vector<Bar>& bars, double tolerance = kBarContactTolerance);

// Whether bar `index` clashes with any other bar.
bool clashesWithAny(const std::vector<Bar>& bars, std::size_t index, double tolerance = kBarContactTolerance);

// Bars whose surfaces overlap: centreline segments closer than the sum of their radii.
// Coaxial parallel segments of the same member are laps (modelled coaxially) and skipped.
// One issue per pair of marks, with the number of clashing bar pairs and the worst case.
std::vector<Issue> barClashes(const std::vector<Bar>& bars, double tolerance = kBarContactTolerance);

// Approved findings (matched by Issue::key) become INFO "Approved: ..." with the note; an
// approval that matches nothing is reported (INFO) so stale ones can be removed.
void applyApprovals(std::vector<Issue>& issues, const std::vector<ApprovedClash>& approved);

// Open findings (key set, not INFO, i.e. not approved) are marked New, or Active if their key
// was open last run. Keys open last run and not open now are added as INFO "Resolved since the
// last run" (status Resolved). Call after applyApprovals.
void trackFindings(std::vector<Issue>& issues, const std::vector<std::string>& previousKeys);

// Keys of the open findings: what the host stores as ClashRules::previousKeys for the next run.
std::vector<std::string> openFindingKeys(const std::vector<Issue>& issues);

}  // namespace rcd::checks
