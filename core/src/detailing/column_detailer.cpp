#include "rcd/detailing/column_detailer.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"

namespace rcd::detailing {
namespace {

constexpr double kEps = 1.0;  // mm

struct Interval {
    double lo, hi;
    bool intersects(double a, double b) const { return a < hi && b > lo; }
};

bool isSupportPour(const Pour& p) { return p.kind != PourKind::Vertical; }

const Pour* pourBelowBase(const Column& col, const std::vector<Pour>& pours) {
    for (const auto& p : pours)
        if (isSupportPour(p))
            if (auto top = p.solid.topAt(col.x, col.y); top && std::abs(*top - col.zBase) < kEps) return &p;
    return nullptr;
}

struct PlanPoint {
    double x, y;
};

std::vector<PlanPoint> barPositions(const Column& col, const ColumnDesign& d) {
    const double inset = d.cover + d.linkDia + d.barDia / 2.0;
    const double x0 = col.x - col.b / 2 + inset, x1 = col.x + col.b / 2 - inset;
    const double y0 = col.y - col.h / 2 + inset, y1 = col.y + col.h / 2 - inset;
    const int nb = std::max(d.barsAlongB, 2), nh = std::max(d.barsAlongH, 2);
    std::vector<PlanPoint> pts;
    for (int i = 0; i < nb; ++i) {
        const double x = x0 + (x1 - x0) * i / (nb - 1);
        pts.push_back({x, y0});
        pts.push_back({x, y1});
    }
    for (int j = 1; j < nh - 1; ++j) {
        const double y = y0 + (y1 - y0) * j / (nh - 1);
        pts.push_back({x0, y});
        pts.push_back({x1, y});
    }
    return pts;
}

// EC2 9.5.3(6): bars further than 150 mm from a restrained (corner) bar need ties.
void checkRestraint(const Column& col, const ColumnDesign& d, std::vector<Issue>& issues) {
    const double inset = d.cover + d.linkDia + d.barDia / 2.0;
    auto worst = [&](double faceLen, int n) {
        if (n <= 2) return 0.0;
        const double s = (faceLen - 2 * inset) / (n - 1);
        return std::floor((n - 1) / 2.0) * s;
    };
    const double w = std::max(worst(col.b, d.barsAlongB), worst(col.h, d.barsAlongH));
    if (w > ec2::kMaxUnrestrainedDistance)
        issues.push_back({Severity::Warning, col.id,
                          "Middle bar is " + std::to_string(static_cast<int>(w)) +
                              " mm from a restrained bar (> 150 mm, EC2 9.5.3(6)); "
                              "additional ties needed - not generated yet"});
}

std::vector<double> linkLevels(const Column& col, const ColumnDesign& d,
                               const std::vector<Pour>& pours, const std::vector<double>& splices,
                               bool hasStarters, double lap, const DetailingStandard& st,
                               double sMax, double sRed) {
    const double big = std::max(col.b, col.h);
    std::vector<Interval> reduced;
    std::vector<double> joints;
    for (const auto& p : pours) {
        const auto top = p.solid.topAt(col.x, col.y);
        const auto bottom = p.solid.bottomAt(col.x, col.y);
        if (!top || !bottom) continue;
        if (*top > col.zBase && *top < col.zTop) joints.push_back(*top);
        if (!isSupportPour(p)) continue;
        // EC2 9.5.3(4)(i): within max(b,h) above/below a beam or slab (and through it).
        reduced.push_back({*bottom - big, *top + big});
    }
    // EC2 9.5.3(4)(ii): lap zones for bars > 14 mm.
    if (d.barDia > 14)
        for (size_t i = 0; i < splices.size(); ++i)
            if (i > 0 || hasStarters) reduced.push_back({splices[i], splices[i] + lap});

    const double zEnd = col.zTop - d.cover;
    std::vector<double> zs;
    double z = col.zBase + st.firstLinkOffset;
    while (z <= zEnd) {
        zs.push_back(z);
        const bool inReduced = std::any_of(reduced.begin(), reduced.end(),
                                           [&](const Interval& r) { return r.intersects(z, z + sMax); });
        z += inReduced ? sRed : sMax;
    }
    // Keep links off construction joint faces so each sits clearly in one pour.
    for (auto& lz : zs)
        for (double j : joints)
            if (std::abs(lz - j) < 25) lz = j + 25;
    return zs;
}

}  // namespace

std::vector<double> spliceLevels(const Column& col, const std::vector<Pour>& pours) {
    std::vector<double> levels{col.zBase};
    for (const auto& p : pours) {
        if (!isSupportPour(p)) continue;
        const auto top = p.solid.topAt(col.x, col.y);
        if (!top || *top <= col.zBase + kEps || *top >= col.zTop - kEps) continue;
        // Only where this pour really casts the concrete at the column: a slab cast
        // AFTER the column lift (e.g. a ground slab poured round it) is not a splice level.
        const Vec3 justBelow{col.x, col.y, *top - 2 * kEps};
        const bool ownedEarlier = std::any_of(pours.begin(), pours.end(), [&](const Pour& q) {
            return q.sequence < p.sequence && q.solid.contains(justBelow);
        });
        if (!ownedEarlier) levels.push_back(*top);
    }
    std::sort(levels.begin(), levels.end());
    levels.erase(std::unique(levels.begin(), levels.end(),
                             [](double a, double b) { return std::abs(a - b) < kEps; }),
                 levels.end());
    return levels;
}

ColumnDetail detailColumn(const Column& col, const ColumnDesign& d, const std::vector<Pour>& pours,
                          const DetailingStandard& st) {
    ColumnDetail out;
    const double lap =
        bs8666::roundUp(ec2::lapLength({d.barDia, d.fck, d.fyk, /*goodBond=*/true, 100.0}), st.lapRounding);
    out.lapLength = lap;
    out.spliceLevels = spliceLevels(col, pours);

    if (d.linkDia < ec2::columnMinLinkDia(d.barDia))
        out.issues.push_back({Severity::Error, col.id,
                              "Link H" + std::to_string(d.linkDia) + " below EC2 9.5.3(1) minimum H" +
                                  std::to_string(ec2::columnMinLinkDia(d.barDia))});
    checkRestraint(col, d, out.issues);

    const auto positions = barPositions(col, d);
    auto addBar = [&](Bar bar) {
        const double len = bs8666::totalLength(bar.shape, bar.dia);
        if (len > st.stockLength)
            out.issues.push_back({Severity::Warning, col.id,
                                  "Bar " + bar.id + " is " + std::to_string(static_cast<int>(len)) +
                                      " mm, longer than stock length"});
        out.bars.push_back(std::move(bar));
    };

    // 1. Starter bars cast into the pour below (e.g. the base).
    const Pour* base = pourBelowBase(col, pours);
    if (base) {
        const double footZ = *base->solid.bottomAt(col.x, col.y) + st.foundationBottomCover + st.foundationMatAllowance +
                             d.barDia / 2.0;
        const double topZ = col.zBase + lap;
        const double foot = std::max(st.starterFootMin, st.starterFootFactor * d.barDia);
        int k = 0;
        for (const auto& p : positions) {
            const double dir = p.x >= col.x ? 1.0 : -1.0;  // foot points outwards
            Bar bar;
            bar.id = col.id + "-S-" + std::to_string(++k);
            bar.memberId = col.id;
            bar.role = BarRole::Starter;
            bar.dia = d.barDia;
            bar.path = {{p.x + dir * (foot - d.barDia / 2.0), p.y, footZ}, {p.x, p.y, footZ}, {p.x, p.y, topZ}};
            bar.shape = bs8666::lBar(topZ - (footZ - d.barDia / 2.0), foot);
            addBar(std::move(bar));
        }
    } else {
        out.issues.push_back({Severity::Info, col.id,
                              "No foundation/slab pour found below the column base; no starters generated"});
    }

    // 2. One lift of main bars per splice level; each laps onto the bars below.
    const auto& lv = out.spliceLevels;
    for (size_t i = 0; i < lv.size(); ++i) {
        const bool last = i + 1 == lv.size();
        const double z0 = lv[i];
        const double z1 = last ? col.zTop - d.cover : lv[i + 1] + lap;
        int k = 0;
        for (const auto& p : positions) {
            Bar bar;
            bar.id = col.id + "-L" + std::to_string(i + 1) + "-" + std::to_string(++k);
            bar.memberId = col.id;
            bar.role = BarRole::Main;
            bar.dia = d.barDia;
            bar.path = {{p.x, p.y, z0}, {p.x, p.y, z1}};
            bar.shape = bs8666::straight(z1 - z0);
            addBar(std::move(bar));
        }
    }

    // 3. Links. Each is its own bar so hosting can put it in the pour it sits in.
    const double sMax =
        std::floor(ec2::columnLinkMaxSpacing(d.barDia, std::min(col.b, col.h)) / 25.0) * 25.0;
    const double sRed = std::floor(ec2::kColumnLinkReductionFactor * sMax / 25.0) * 25.0;
    const double li = d.cover + d.linkDia / 2.0;
    const double lx0 = col.x - col.b / 2 + li, lx1 = col.x + col.b / 2 - li;
    const double ly0 = col.y - col.h / 2 + li, ly1 = col.y + col.h / 2 - li;
    int k = 0;
    for (double z : linkLevels(col, d, pours, lv, base != nullptr, lap, st, sMax, sRed)) {
        Bar bar;
        bar.id = col.id + "-K-" + std::to_string(++k);
        bar.memberId = col.id;
        bar.role = BarRole::Link;
        bar.dia = d.linkDia;
        bar.path = {{lx0, ly0, z}, {lx1, ly0, z}, {lx1, ly1, z}, {lx0, ly1, z}, {lx0, ly0, z}};
        bar.shape = bs8666::closedLink(col.b - 2 * d.cover, col.h - 2 * d.cover, d.linkDia);
        out.bars.push_back(std::move(bar));
    }

    std::ostringstream info;
    info << "Lap l0 = " << lap << " mm (" << d.barDia << " mm bars, C" << d.fck
         << ", 100% lapped, good bond); links " << sMax << " c/c max, " << sRed
         << " c/c in lap and slab zones";
    out.issues.push_back({Severity::Info, col.id, info.str()});

    auto lapIssues = checkLaps(out.bars, lap);
    out.issues.insert(out.issues.end(), lapIssues.begin(), lapIssues.end());
    return out;
}

std::vector<Issue> checkLaps(const std::vector<Bar>& bars, double lapLength) {
    // Group vertical bars by plan position, then check overlap of consecutive bars.
    struct Run {
        double lo, hi;
        const Bar* bar;
    };
    std::map<std::pair<long, long>, std::vector<Run>> stacks;
    for (const auto& b : bars) {
        if (b.role == BarRole::Link || b.path.size() < 2) continue;
        const auto& top = b.path.back();
        const auto& bot = b.path[b.path.size() - 2];
        stacks[{std::lround(top.x), std::lround(top.y)}].push_back(
            {std::min(bot.z, top.z), std::max(bot.z, top.z), &b});
    }
    std::vector<Issue> issues;
    for (auto& [key, runs] : stacks) {
        std::sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return a.lo < b.lo; });
        for (size_t i = 1; i < runs.size(); ++i) {
            const double overlap = runs[i - 1].hi - runs[i].lo;
            if (overlap < lapLength - kEps)
                issues.push_back({Severity::Error, runs[i].bar->memberId,
                                  "Lap between " + runs[i - 1].bar->id + " and " + runs[i].bar->id +
                                      " is " + std::to_string(static_cast<int>(overlap)) + " mm, needs " +
                                      std::to_string(static_cast<int>(lapLength)) + " mm"});
        }
    }
    return issues;
}

}  // namespace rcd::detailing
