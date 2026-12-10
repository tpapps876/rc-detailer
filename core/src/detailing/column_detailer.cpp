#include "rcd/detailing/column_detailer.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <map>
#include <sstream>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"
#include "rcd/detailing/beam_detailer.hpp"
#include "rcd/detailing/slab_detailer.hpp"
#include "rcd/detailing/vertical_runs.hpp"

namespace rcd::detailing {
namespace {

constexpr double kEps = 1.0;  // mm

struct Interval {
    double lo, hi;
    bool intersects(double a, double b) const { return a < hi && b > lo; }
};

struct PlanPoint {
    double x, y;
};

// Outward plan normal of the face a bar sits on (x wins at corners); radial on a round column.
PlanPoint faceNormal(const Column& col, PlanPoint p) {
    if (col.round()) {
        const double dx = p.x - col.x, dy = p.y - col.y, r = std::hypot(dx, dy);
        return r > 0 ? PlanPoint{dx / r, dy / r} : PlanPoint{1, 0};
    }
    const double dx = (p.x - col.x) / (col.b / 2), dy = (p.y - col.y) / (col.h / 2);
    if (std::abs(dx) >= std::abs(dy)) return {dx >= 0 ? 1.0 : -1.0, 0};
    return {0, dy >= 0 ? 1.0 : -1.0};
}

constexpr double kPi = 3.14159265358979323846;

std::vector<PlanPoint> barPositions(const Column& col, const ColumnDesign& d) {
    const double inset = d.cover + d.linkDia + d.barDia / 2.0;
    if (col.round()) {
        // Equally spaced inside the hoop, the first on +x.
        const double r = col.diameter / 2 - inset;
        const int n = std::max(d.barCount, ec2::kCircularColumnMinBars);
        std::vector<PlanPoint> pts;
        for (int i = 0; i < n; ++i)
            pts.push_back({col.x + r * std::cos(2 * kPi * i / n), col.y + r * std::sin(2 * kPi * i / n)});
        return pts;
    }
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

// EC2 9.5.2(4): enough bars in a circular column (its hoop restrains them all).
void checkRestraint(const Column& col, const ColumnDesign& d, std::vector<Issue>& issues) {
    if (col.round() && d.barCount < ec2::kCircularColumnMinBars)
        issues.push_back({Severity::Warning, col.id,
                          std::to_string(d.barCount) + " bars in a circular column; EC2 9.5.2(4) needs at least " +
                              std::to_string(ec2::kCircularColumnMinBars) + " (4 placed)"});
}

// A straight cross-tie in plan, `lift` above its link.
struct CrossTie {
    PlanPoint a, b;
    double lift;
};

// EC2 9.5.3(6): cross-ties (same diameter as the links) for middle bars out of reach of a
// restrained bar (ec2::barsToTie on each pair of opposite faces; the bar layout is symmetric, so
// one tie restrains the bar on each face). A tie runs link line to link line beside the bars it
// restrains (offset by the two radii, so it clears them; its hooks go round them). Ties across
// y sit on the link, ties across x one tie diameter higher, so ties never cross each other.
std::vector<CrossTie> crossTies(const Column& col, const ColumnDesign& d) {
    if (col.round()) return {};
    const double inset = d.cover + d.linkDia + d.barDia / 2.0;
    const double li = d.cover + d.linkDia / 2.0;
    const double off = (d.barDia + d.linkDia) / 2.0;
    auto along = [&](double lo, double hi, int n) {
        std::vector<double> p;
        for (int i = 0; i < n; ++i) p.push_back(lo + (hi - lo) * i / (n - 1));
        return p;
    };
    std::vector<CrossTie> ties;
    const auto xs = along(col.x - col.b / 2 + inset, col.x + col.b / 2 - inset, std::max(d.barsAlongB, 2));
    for (auto i : ec2::barsToTie(xs))
        ties.push_back({{xs[i] + off, col.y - col.h / 2 + li}, {xs[i] + off, col.y + col.h / 2 - li},
                        static_cast<double>(d.linkDia)});
    const auto ys = along(col.y - col.h / 2 + inset, col.y + col.h / 2 - inset, std::max(d.barsAlongH, 2));
    for (auto j : ec2::barsToTie(ys))
        ties.push_back({{col.x - col.b / 2 + li, ys[j] + off}, {col.x + col.b / 2 - li, ys[j] + off},
                        2.0 * d.linkDia});
    return ties;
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
    return spliceLevelsAt(col.x, col.y, col.zBase, col.zTop, pours);
}

ColumnContext columnContext(const ColumnInput& column, const Model& model) {
    const auto& [elements, beams, slabs] = std::tie(model.elements, model.beams, model.slabs);
    const Column& col = column.column;
    ColumnContext ctx;
    ctx.head = slabTopMatAt(col.x, col.y, col.zTop, slabs, elements, model.zones);
    auto band = [&](double z, int dia) { ctx.keepOut.push_back({z - dia / 2.0, z + dia / 2.0}); };
    auto box = [&](const std::string& id) -> const Box3* {
        for (const auto& e : elements)
            if (e.id == id) return &e.box;
        return nullptr;
    };
    auto throughColumn = [&](const Box3& b) {
        return col.x + col.b / 2 > b.min.x && col.x - col.b / 2 < b.max.x && col.y + col.h / 2 > b.min.y &&
               col.y - col.h / 2 < b.max.y && b.min.z < col.zTop && b.max.z > col.zBase;
    };
    for (const auto& beam : beams) {
        const Box3* b = box(beam.elementId);
        if (!b || !throughColumn(*b)) continue;
        const BeamLevels lv = resolvedLevels(beam, *b, beamContext(beam, model));
        band(lv.zBot, beam.design.bottom.dia);
        band(lv.zTop, beam.design.top.dia);
    }
    for (const auto& slab : slabs) {
        const Box3* b = box(slab.elementId);
        if (!b || !throughColumn(*b)) continue;
        // Layer thicknesses as laid out (zone bars included).
        const SlabDesign sd = zonedDesign(slab, *b, model.zones);
        const SlabLevels lv = slabLevels(sd, *b);
        if (sd.b1.spacing > 0) band(lv.zB1, sd.b1.dia);
        if (sd.b2.spacing > 0) band(lv.zB2, sd.b2.dia);
        if (sd.t1.spacing > 0) band(lv.zT1, sd.t1.dia);
        if (sd.t2.spacing > 0) band(lv.zT2, sd.t2.dia);
    }
    return ctx;
}

ColumnDetail detailColumn(const Column& col, const ColumnDesign& d, const std::vector<Pour>& pours,
                          const DetailingStandard& st, const ColumnContext& ctx) {
    ColumnDetail out;
    const auto& head = ctx.head;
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
    auto addBar = [&](Bar bar) { out.bars.push_back(std::move(bar)); };

    // 1. Starter bars cast into the pour below (e.g. the base).
    const Pour* base = supportPourBelow(col.x, col.y, col.zBase, pours);
    if (base) {
        const double footZ = *base->solid.bottomAt(col.x, col.y) + st.foundationBottomCover + st.foundationMatAllowance +
                             d.barDia / 2.0;
        const double topZ = out.spliceLevels.front() + lap;  // above a kicker cast with the base
        const double foot = std::max(st.starterFootMin, st.starterFootFactor * d.barDia);
        int k = 0;
        for (const auto& p : positions) {
            const PlanPoint n = faceNormal(col, p);  // foot points out of its face
            Bar bar;
            bar.id = col.id + "-S-" + std::to_string(++k);
            bar.memberId = col.id;
            bar.role = BarRole::Starter;
            bar.dia = d.barDia;
            const double reach = foot - d.barDia / 2.0;
            bar.path = {{p.x + n.x * reach, p.y + n.y * reach, footZ}, {p.x, p.y, footZ}, {p.x, p.y, topZ}};
            bar.shape = bs8666::lBar(topZ - (footZ - d.barDia / 2.0), foot);
            addBar(std::move(bar));
        }
    } else {
        out.issues.push_back({Severity::Info, col.id,
                              "No foundation/slab pour found below the column base; no starters generated, bars stop at cover"});
    }

    // 2. One lift of main bars per splice level; each laps onto the bars below.
    //    Under a flush slab the top lift stops below the slab's top mat and bobs inwards.
    const bool bobbed = head && std::abs(head->topZ - col.zTop) < 1.0;
    const double zHead = bobbed ? head->topZ - head->depth - d.barDia / 2.0 : col.zTop - d.cover;
    double bobLeg = 0;
    if (bobbed) {
        const double embed = zHead - head->soffitZ;
        const bool good = ec2::goodBond(zHead - head->soffitZ, head->topZ - head->soffitZ);
        bobLeg = bs8666::roundUp(headBobLeg(d.barDia, d.fck, d.fyk, embed, good), st.lapRounding);
        out.issues.push_back({Severity::Info, col.id,
                              "Top bars bobbed " + std::to_string(static_cast<int>(bobLeg)) + " into " +
                                  head->slabId + " under its top mat (EC2 8.4.4)"});
    }
    const auto& lv = out.spliceLevels;
    for (size_t i = 0; i < lv.size(); ++i) {
        const bool last = i + 1 == lv.size();
        // With nothing below to lap onto, the first lift stops at cover above the base.
        const double z0 = i == 0 && !base ? lv[i] + d.cover : lv[i];
        const double z1 = last ? zHead : lv[i + 1] + lap;
        int k = 0;
        for (const auto& p : positions) {
            Bar bar;
            bar.id = col.id + "-L" + std::to_string(i + 1) + "-" + std::to_string(++k);
            bar.memberId = col.id;
            bar.role = BarRole::Main;
            bar.dia = d.barDia;
            bar.path = {{p.x, p.y, z0}, {p.x, p.y, z1}};
            bar.shape = bs8666::straight(z1 - z0);
            if (last && bobbed) {
                // Outwards into the slab where it extends past the bob (+ cover), else inwards.
                const PlanPoint n = faceNormal(col, p);
                const double reach = bobLeg - d.barDia / 2.0;
                const double tipX = p.x + n.x * (reach + d.barDia / 2.0 + d.cover);
                const double tipY = p.y + n.y * (reach + d.barDia / 2.0 + d.cover);
                const bool out_ = tipX >= head->box.min.x && tipX <= head->box.max.x && tipY >= head->box.min.y &&
                                  tipY <= head->box.max.y;
                const double s = out_ ? 1.0 : -1.0;
                bar.path.push_back({p.x + s * n.x * reach, p.y + s * n.y * reach, z1});
                bar.shape = bs8666::lBar(z1 + d.barDia / 2.0 - z0, bobLeg);
            }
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
    // Links clear the other members' bars through the column: move down below a band.
    auto clear = [&](double z) {
        for (int pass = 0; pass < 8; ++pass) {
            bool moved = false;
            for (const auto& band : ctx.keepOut)
                if (z + d.linkDia / 2.0 > band.t0 + 1e-6 && z - d.linkDia / 2.0 < band.t1 - 1e-6) {
                    z = band.t0 - d.linkDia / 2.0;
                    moved = true;
                }
            if (!moved) break;
        }
        return z;
    };
    // A hoop laps onto itself by a full tension lap of the link bar (EC2 8.7.3, 100% lapped).
    const double hoopLap =
        bs8666::roundUp(ec2::lapLength({d.linkDia, d.fck, d.fyk, /*goodBond=*/true, 100.0}), st.lapRounding);
    std::vector<double> linkZ;
    int movedLinks = 0;
    for (double z : linkLevels(col, d, pours, lv, base != nullptr, lap, st, sMax, sRed)) {
        const double zc = clear(z);
        if (zc != z) ++movedLinks;
        if (std::none_of(linkZ.begin(), linkZ.end(), [&](double o) { return std::abs(o - zc) < d.linkDia; }))
            linkZ.push_back(zc);
    }
    if (movedLinks > 0)
        out.issues.push_back({Severity::Info, col.id,
                              std::to_string(movedLinks) + " links moved to clear beam/slab bars through the column"});
    const auto ties = crossTies(col, d);
    int k = 0, tieCount = 0;
    for (double z : linkZ) {
        Bar bar;
        bar.id = col.id + "-K-" + std::to_string(++k);
        bar.memberId = col.id;
        bar.role = BarRole::Link;
        bar.dia = d.linkDia;
        if (col.round()) {
            // Circular hoop (shape 75): centreline on D/2 - cover - dia/2, once round plus the lap.
            const double rl = col.diameter / 2 - d.cover - d.linkDia / 2.0;
            const double sweep = 2 * kPi + hoopLap / rl;
            constexpr int kSegments = 36;
            const int n = static_cast<int>(std::ceil(kSegments * sweep / (2 * kPi)));
            // Circumscribed polygon: every chord touches the true circle at its middle, so the
            // hoop never comes closer to the main bars than the circle does.
            const double rv = rl / std::cos(sweep / n / 2);
            for (int i = 0; i <= n; ++i) {
                const double a = sweep * i / n;
                const double r = i == 0 || i == n ? rl : rv;  // ends on the circle
                bar.path.push_back({col.x + r * std::cos(a), col.y + r * std::sin(a), z});
            }
            bar.shape = bs8666::circularLink(col.diameter - 2 * d.cover, hoopLap);
        } else {
            bar.path = {{lx0, ly0, z}, {lx1, ly0, z}, {lx1, ly1, z}, {lx0, ly1, z}, {lx0, ly0, z}};
            bar.shape = bs8666::closedLink(col.b - 2 * d.cover, col.h - 2 * d.cover, d.linkDia);
        }
        out.bars.push_back(std::move(bar));
        for (const auto& t : ties) {
            Bar tie;
            tie.id = col.id + "-T-" + std::to_string(++tieCount);
            tie.memberId = col.id;
            tie.role = BarRole::Link;
            tie.dia = d.linkDia;
            tie.path = {{t.a.x, t.a.y, z + t.lift}, {t.b.x, t.b.y, z + t.lift}};
            tie.shape = bs8666::crossTie(std::hypot(t.b.x - t.a.x, t.b.y - t.a.y), d.linkDia);
            out.bars.push_back(std::move(tie));
        }
    }
    if (!ties.empty())
        out.issues.push_back({Severity::Info, col.id,
                              std::to_string(ties.size()) + " cross-tie(s) per link restrain middle bars more than 150 mm "
                                                            "from a corner bar (EC2 9.5.3(6))"});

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
        const std::size_t i = longestVerticalSegment(b.path);  // skips feet and bobs
        const auto& bot = b.path[i];
        const auto& top = b.path[i + 1];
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
