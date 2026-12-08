#include "rcd/detailing/marking.hpp"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <tuple>

namespace rcd::detailing {
namespace {

using Key = std::tuple<std::string, int, std::string, std::array<double, 5>>;

Key keyOf(const Bar& b) { return {toString(b.role), b.dia, b.shape.code, b.shape.dims}; }

// What a member's cage looks like, independent of where it is: bar types and counts.
std::map<Key, int> signatureOf(const std::vector<Bar>& bars, const std::string& memberId) {
    std::map<Key, int> sig;
    for (const auto& b : bars)
        if (b.memberId == memberId) sig[keyOf(b)] += b.count;
    return sig;
}

std::string markName(const std::string& prefix, size_t n) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "%02zu", n);
    return prefix + "/" + buf;
}

}  // namespace

std::vector<Issue> validateGroups(const std::vector<DetailGroup>& groups) {
    std::vector<Issue> issues;
    std::map<std::string, std::string> seen;
    for (const auto& g : groups)
        for (const auto& m : g.memberIds) {
            auto [it, inserted] = seen.emplace(m, g.id);
            if (!inserted)
                issues.push_back({Severity::Error, m,
                                  "Member is in detail groups " + it->second + " and " + g.id});
        }
    return issues;
}

std::vector<Issue> assignMarks(std::vector<Bar>& bars, const std::vector<DetailGroup>& groups) {
    std::vector<Issue> issues = validateGroups(groups);

    // prefix (mark owner) per member: its group if it matches the group's reference cage.
    std::map<std::string, std::string> ownerOf;
    std::set<std::string> present;
    for (const auto& b : bars) present.insert(b.memberId);
    for (const auto& g : groups) {
        std::string reference;
        std::map<Key, int> refSig;
        for (const auto& m : g.memberIds) {
            if (!present.count(m) || ownerOf.count(m)) continue;
            const auto sig = signatureOf(bars, m);
            if (reference.empty()) {
                reference = m;
                refSig = sig;
                ownerOf[m] = g.id;
            } else if (sig == refSig) {
                ownerOf[m] = g.id;
            } else {
                issues.push_back({Severity::Warning, m,
                                  "Bars differ from " + reference + " in detail group " + g.id +
                                      "; member keeps its own marks"});
            }
        }
    }

    std::map<std::string, std::map<Key, std::string>> marksByOwner;
    for (auto& bar : bars) {
        const auto it = ownerOf.find(bar.memberId);
        const std::string owner = it == ownerOf.end() ? bar.memberId : it->second;
        auto& marks = marksByOwner[owner];
        auto m = marks.find(keyOf(bar));
        if (m == marks.end()) m = marks.emplace(keyOf(bar), markName(owner, marks.size() + 1)).first;
        bar.mark = m->second;
    }
    return issues;
}

}  // namespace rcd::detailing
