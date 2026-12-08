#pragma once
// Automatic fixing of the common bar clashes, run after detailing and before marking.
//  * Link vs any bar: nudge the link along its member (normal to the link's plane), smallest
//    move first, both ways, up to `maxLinkShift`.
//  * Bar vs bar (no link): step the bar of the lower-priority member over or under the other
//    (along the common normal of the clashing segments). Priority: column > wall > beam > slab
//    (the member that carries the other keeps its bars). A straight bar is cranked locally
//    (slopes 1 in `crankSlope`, flat 2 x the two diameters over the crossing; shape 99) when
//    `crank` is on and the crank fits inside it; otherwise the whole bar moves.
//  * Bar vs cast-in item: move the bar sideways clear of the item: a link along its member; any
//    other bar first across its own mat (the horizontal normal to it), then the other normal,
//    smallest move first, up to `maxCastInShift`.
// A move is kept only if the moved bar then clashes with no bar or cast-in and keeps its cover in the
// concrete (checks::concreteCover). Whole bars are moved (no local cranks). Every move is
// reported (INFO, with the bar and location); clashes it cannot fix stay for checks::barClashes.
#include <map>
#include <string>
#include <vector>

#include "rcd/checks/clash.hpp"
#include "rcd/checks/cover.hpp"
#include "rcd/model.hpp"

namespace rcd::detailing {

struct ClashResolveOptions {
    double step = 5;            // move increment (mm)
    double maxLinkShift = 50;   // largest link nudge (mm)
    double maxCastInShift = 100;  // largest move clear of a cast-in (mm)
    bool crank = true;            // local cranks for straight bars (standard.crankClashes)
    double crankSlope = 6;
    double barTolerance = checks::kBarContactTolerance;   // as the checks (ClashRules)
    double castInClearance = checks::kCastInClearance;
    int maxPasses = 5;
};

// Higher keeps its bars. Members not listed rank 0.
std::map<std::string, int> memberPriority(const Model& model);

std::vector<Issue> resolveClashes(std::vector<Bar>& bars, const std::vector<CastInItem>& castIns,
                                  const checks::Concrete& concrete,
                                  const std::map<std::string, double>& nominalCover,
                                  const std::map<std::string, int>& priority, const ClashResolveOptions& options = {});

}  // namespace rcd::detailing
