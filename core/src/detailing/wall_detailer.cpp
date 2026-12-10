#include "rcd/detailing/wall_detailer.hpp"

#include <algorithm>
#include <set>
#include <cmath>
#include <tuple>
#include <numbers>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"
#include "rcd/detailing/bar_runs.hpp"
#include "rcd/detailing/openings.hpp"
#include "rcd/detailing/slab_detailer.hpp"
#include "rcd/detailing/vertical_runs.hpp"

namespace rcd::detailing {
namespace {

// Wall frame: u along the length, v through the thickness, z up.
struct Frame {
    bool alongX;
    double u0, u1, v0, v1, z0, z1;
    static Frame of(const Box3& b) {
        const bool x = (b.max.x - b.min.x) >= (b.max.y - b.min.y);
        return x ? Frame{true, b.min.x, b.max.x, b.min.y, b.max.y, b.min.z, b.max.z}
                 : Frame{false, b.min.y, b.max.y, b.min.x, b.max.x, b.min.z, b.max.z};
    }
    Vec3 at(double u, double v, double z) const { return alongX ? Vec3{u, v, z} : Vec3{v, u, z}; }
    Vec3 dir() const { return alongX ? Vec3{1, 0, 0} : Vec3{0, 1, 0}; }
    double thickness() const { return v1 - v0; }
};

double area(int dia) { return std::numbers::pi * dia * dia / 4.0; }

const ConcreteElement* elementOf(const std::string& id, const std::vector<ConcreteElement>& elements) {
    const auto it =
        std::find_if(elements.begin(), elements.end(), [&](const ConcreteElement& e) { return e.id == id; });
    return it == elements.end() ? nullptr : &*it;
}

bool headBobbed(const std::optional<SlabTopMat>& head, const Box3& box) {
    return head && std::abs(head->topZ - box.max.z) < 1.0;
}

// Positions moved off crossing lines (towards the side with room), like slab bars off beams.
double stepOff(double u, int dia, const std::vector<CrossingLine>& lines, double lo, double hi) {
    for (const auto& line : lines) {
        const double need = (dia + line.dia) / 2.0;
        if (std::abs(u - line.u) >= need) continue;
        const double up = line.u + need, down = line.u - need;
        u = (u >= line.u && up <= hi) || down < lo ? up : down;
    }
    return u;
}

// A wall's box: its leg (an L / T wall element split into straight walls) or its element's box.
std::optional<Box3> wallBox(const WallInput& wall, const std::vector<ConcreteElement>& elements) {
    if (wall.leg) return *wall.leg;
    const ConcreteElement* el = elementOf(wall.elementId, elements);
    return el ? std::optional<Box3>{el->box} : std::nullopt;
}

// How wall a meets wall b, seen from a: none, a is the stem (its start or end frames into b's
// side), or a is the through wall. At an L corner the shorter wall (then the higher id) is the
// stem unless a junction override says otherwise.
struct Meeting {
    bool stem = false;
    bool atStart = false;  // stem: which end of a
};

std::optional<Meeting> meeting(const WallInput& a, const Box3& abox, const WallInput& b, const Box3& bbox,
                               const Model& model) {
    constexpr double kTol = 1.0;
    const Frame f = Frame::of(abox), g = Frame::of(bbox);
    if (a.id == b.id || g.alongX == f.alongX) return std::nullopt;
    // Does wall p's end (start or end) meet wall q's side? (q's thickness range along p.)
    auto endMeets = [&](const Frame& p, const Frame& q, bool atStart) {
        const double end = atStart ? p.u0 : p.u1;
        const double across = (p.v0 + p.v1) / 2;  // p's centreline, in q's u
        return end >= q.v0 - kTol && end <= q.v1 + kTol && across >= q.u0 - kTol && across <= q.u1 + kTol &&
               p.z0 < q.z1 && q.z0 < p.z1;
    };
    auto meetsAt = [&](const Frame& p, const Frame& q) -> std::optional<bool> {
        if (endMeets(p, q, true)) return true;
        if (endMeets(p, q, false)) return false;
        return std::nullopt;
    };
    const auto mine = meetsAt(f, g), theirs = meetsAt(g, f);
    if (!mine && !theirs) return std::nullopt;
    const bool corner = mine && theirs;
    const auto chosen = primaryOverride(model.junctions, a.id, b.id);  // true: a is the through wall
    const bool stem = corner && chosen ? !*chosen
                      : corner ? ((f.u1 - f.u0) != (g.u1 - g.u0) ? (f.u1 - f.u0) < (g.u1 - g.u0) : a.id > b.id)
                               : mine.has_value();
    return Meeting{stem, stem && *mine};
}

std::vector<double> resolvedLevels(const WallInput& wall, const Box3& box, const Model& model,
                                   std::set<std::string>& visiting);

// Horizontal bar bands of the walls `wall` frames into, at their resolved levels (each through
// wall's own levels are moved off the walls it frames into, and so on along the chain). A wall
// met again further along (a closed ring of walls) is taken at its unmoved levels.
std::vector<Span> stemKeepOuts(const WallInput& wall, const Box3& box, const Model& model,
                               std::set<std::string>& visiting) {
    std::vector<Span> out;
    for (const auto& other : model.walls) {
        const auto obox = wallBox(other, model.elements);
        if (!obox) continue;
        const auto m = meeting(wall, box, other, *obox, model);
        if (!m || !m->stem) continue;
        const int dia = other.design.horizontal.dia;
        for (double z : resolvedLevels(other, *obox, model, visiting)) out.push_back({z - dia / 2.0, z + dia / 2.0});
    }
    return out;
}

std::vector<double> resolvedLevels(const WallInput& wall, const Box3& box, const Model& model,
                                   std::set<std::string>& visiting) {
    const auto head = slabTopMatOver(box, model.slabs, model.elements, model.zones);
    if (!visiting.insert(wall.id).second) return wallHorizontalLevels(wall, box, model.standard, head, {});
    const auto keepOut = stemKeepOuts(wall, box, model, visiting);
    visiting.erase(wall.id);
    return wallHorizontalLevels(wall, box, model.standard, head, keepOut);
}

}  // namespace

std::vector<double> wallHorizontalLevels(const WallInput& wall, const Box3& box, const DetailingStandard& st,
                                         const std::optional<SlabTopMat>& head, const std::vector<Span>& keepOutZ) {
    const auto& d = wall.design;
    const auto& V = d.vertical;
    const auto& H = d.horizontal;
    // Below the lower of the head bobs (see detailWall), which cross both faces.
    const double zMax = headBobbed(head, box)
                            ? head->topZ - head->depth - V.dia / 2.0 - V.dia - (V.dia + H.dia) / 2.0
                            : box.max.z - d.cover;
    std::vector<double> out;
    for (double nominal = box.min.z + st.firstLinkOffset; nominal <= zMax; nominal += H.spacing) {
        double z = nominal;
        for (int pass = 0; pass < 8; ++pass) {
            bool moved = false;
            for (const auto& band : keepOutZ)
                if (z + H.dia / 2.0 > band.t0 + 1e-6 && z - H.dia / 2.0 < band.t1 - 1e-6) {
                    z = band.t1 + H.dia / 2.0;
                    moved = true;
                }
            if (!moved) break;
        }
        if (z <= zMax) out.push_back(z);
    }
    return out;
}

WallContext wallContext(const WallInput& wall, const Model& model) {
    const auto& [elements, walls, slabs, openings] = std::tie(model.elements, model.walls, model.slabs, model.openings);
    WallContext ctx;
    for (const auto& o : openings)
        if (o.elementId == wall.elementId) ctx.openings.push_back(o);
    const ConcreteElement* el = elementOf(wall.elementId, elements);
    if (!el) return ctx;
    const Box3 box = wall.leg.value_or(el->box);
    ctx.head = slabTopMatOver(box, slabs, elements, model.zones);
    for (const auto& other : walls) {
        const auto obox = wallBox(other, elements);
        if (!obox) continue;
        const auto m = meeting(wall, box, other, *obox, model);
        if (!m) continue;
        const Frame g = Frame::of(*obox);
        const auto& od = other.design;
        if (m->stem) {
            const bool atStart = m->atStart;
            const double s = atStart ? 1.0 : -1.0;  // into this wall
            const double nearU = atStart ? g.v1 : g.v0, farU = atStart ? g.v0 : g.v1;
            const double inside = od.cover + od.horizontal.dia + od.vertical.dia + wall.design.horizontal.dia / 2.0;
            const double room = od.cover + od.horizontal.dia + od.vertical.dia;
            ctx.ends.push_back({atStart, other.id, nearU, farU + s * inside, g.u0 + room, g.u1 - room});
        } else {
            // The other wall's horizontals cross this one at its two face lines.
            const double hInset = od.cover + od.horizontal.dia / 2.0;
            for (double u : {g.v0 + hInset, g.v1 - hInset}) ctx.crossings.push_back({u, od.horizontal.dia});
        }
    }
    std::set<std::string> visiting{wall.id};
    ctx.keepOutZ = stemKeepOuts(wall, box, model, visiting);
    return ctx;
}

WallDetail detailWall(const WallInput& wall, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st, const WallContext& ctx) {
    WallDetail out;
    const auto& head = ctx.head;
    const auto el = std::find_if(elements.begin(), elements.end(),
                                 [&](const ConcreteElement& e) { return e.id == wall.elementId; });
    if (el == elements.end()) {
        out.issues.push_back({Severity::Error, wall.id, "Wall element " + wall.elementId + " not found"});
        return out;
    }
    const Box3 box = wall.leg.value_or(el->box);
    const Frame f = Frame::of(box);
    const auto& d = wall.design;
    const auto& V = d.vertical;
    const auto& H = d.horizontal;
    const double t = f.thickness(), height = f.z1 - f.z0;

    // --- EC2 9.6 checks (per metre run, both faces).
    const double asV = 2 * area(V.dia) * 1000.0 / V.spacing, asH = 2 * area(H.dia) * 1000.0 / H.spacing;
    const double ac = t * 1000.0;
    if (asV < ec2::kWallVerticalMinRatio * ac)
        out.issues.push_back({Severity::Warning, wall.id, "Vertical bars below 0.002 Ac (EC2 9.6.2(1))"});
    if (asV > ec2::kWallVerticalMaxRatio * ac)
        out.issues.push_back({Severity::Error, wall.id, "Vertical bars above 0.04 Ac (EC2 9.6.2(1))"});
    if (asH < ec2::wallHorizontalMin(asV, ac))
        out.issues.push_back({Severity::Warning, wall.id, "Horizontal bars below EC2 9.6.3(1) minimum"});
    if (V.spacing > ec2::wallVerticalMaxSpacing(t))
        out.issues.push_back({Severity::Warning, wall.id, "Vertical bar spacing above min(3t, 400) (EC2 9.6.2(3))"});
    if (H.spacing > ec2::kWallHorizontalMaxSpacing)
        out.issues.push_back({Severity::Warning, wall.id, "Horizontal bar spacing above 400 (EC2 9.6.3(2))"});

    // --- Vertical bars: starters + lifts spliced at support pours (taken at the wall's middle).
    const double um = (f.u0 + f.u1) / 2, vm = (f.v0 + f.v1) / 2;
    const Vec3 mid = f.at(um, vm, f.z0);
    out.lapVertical = bs8666::roundUp(ec2::lapLength({V.dia, d.fck, d.fyk, true, 100.0}), st.lapRounding);
    out.spliceLevels = spliceLevelsAt(mid.x, mid.y, f.z0, f.z1, pours);
    const double vInset = d.cover + H.dia + V.dia / 2.0;  // horizontals are outside
    const double faces[] = {f.v0 + vInset, f.v1 - vInset};
    // Verticals stop at the face of a wall this one frames into, and step off crossing bars.
    double uLo = f.u0 + vInset, uHi = f.u1 - vInset;
    for (const auto& e : ctx.ends) {
        if (e.atStart) uLo = std::max(uLo, e.nearU + vInset);
        else uHi = std::min(uHi, e.nearU - vInset);
    }
    std::vector<double> uPositions;
    for (double u : positionsAtSpacing(uLo, uHi, V.spacing))
        uPositions.push_back(stepOff(u, V.dia, ctx.crossings, uLo, uHi));

    const Pour* base = supportPourBelow(mid.x, mid.y, f.z0, pours);
    int k = 0;
    if (base) {
        const double footZ = *base->solid.bottomAt(mid.x, mid.y) + st.foundationBottomCover +
                             st.foundationMatAllowance + V.dia / 2.0;
        const double topZ = out.spliceLevels.front() + out.lapVertical;  // above a kicker cast with the base
        const double foot = std::max(st.starterFootMin, st.starterFootFactor * V.dia);
        // The foot points away from the wall centre, unless the base stops at that face (a wall at
        // the base's edge: lift pit walls, perimeter walls): then it turns into the base.
        // Both feet then point the same way: the turned foot passes under the other face's bar,
        // whose foot sits one bar higher. At a corner of such walls (a lift pit) the feet of walls
        // along Y sit two bars above those of walls along X, so the turned feet cross clear.
        auto footDir = [&](double v) {
            const double away = v < vm ? -1.0 : 1.0;
            return base->solid.contains(f.at(um, v + away * foot, footZ)) ? away : -away;
        };
        const double dir0 = footDir(faces[0]), dir1 = footDir(faces[1]);
        const bool sameWay = dir0 == dir1;
        const double footZ0 = footZ + (sameWay && !f.alongX ? 2.0 * V.dia : 0.0);
        for (double v : faces)
            for (double u : uPositions) {
                const double out_ = v == faces[0] ? dir0 : dir1;
                const bool turned = out_ != (v < vm ? -1.0 : 1.0);
                const double z = sameWay && !turned ? footZ0 + V.dia : footZ0;
                Bar bar;
                bar.id = wall.id + "-S-" + std::to_string(++k);
                bar.memberId = wall.id;
                bar.role = BarRole::Starter;
                bar.dia = V.dia;
                bar.path = {f.at(u, v + out_ * (foot - V.dia / 2.0), z), f.at(u, v, z), f.at(u, v, topZ)};
                bar.shape = bs8666::lBar(topZ - (z - V.dia / 2.0), foot);
                out.bars.push_back(std::move(bar));
            }
    } else {
        out.issues.push_back({Severity::Info, wall.id, "No foundation/slab pour below the wall; no starters, verticals stop at cover"});
    }
    // Head: under a flush slab both faces bob towards the side the slab extends. The face
    // away from the slab bobs just under the top mat; the slab-side face one bar lower.
    const bool bobbed = headBobbed(head, box);
    double bobDir = 1.0;
    if (bobbed) {
        const double s0 = f.alongX ? head->box.min.y : head->box.min.x;
        const double s1 = f.alongX ? head->box.max.y : head->box.max.x;
        bobDir = (s1 - f.v1) >= (f.v0 - s0) ? 1.0 : -1.0;
    }
    auto headZ = [&](double v) {
        if (!bobbed) return f.z1 - d.cover;
        const double zTopBob = head->topZ - head->depth - V.dia / 2.0;
        const bool awayFromSlab = (v < vm) == (bobDir > 0);
        return awayFromSlab ? zTopBob : zTopBob - V.dia;
    };
    auto bobLeg = [&](double z) {
        const double embed = z - head->soffitZ;
        const bool good = ec2::goodBond(embed, head->topZ - head->soffitZ);
        return bs8666::roundUp(headBobLeg(V.dia, d.fck, d.fyk, embed, good), st.lapRounding);
    };
    if (bobbed)
        out.issues.push_back({Severity::Info, wall.id,
                              "Vertical bars bobbed into " + head->slabId + " under its top mat (EC2 8.4.4)"});

    const auto& lv = out.spliceLevels;
    for (size_t i = 0; i < lv.size(); ++i) {
        const bool last = i + 1 == lv.size();
        k = 0;
        for (double v : faces)
            for (double u : uPositions) {
                // With nothing below to lap onto, the first lift stops at cover above the base.
                const double z0 = i == 0 && !base ? lv[i] + d.cover : lv[i];
                const double z1 = last ? headZ(v) : lv[i + 1] + out.lapVertical;
                Bar bar;
                bar.id = wall.id + "-V" + std::to_string(i + 1) + "-" + std::to_string(++k);
                bar.memberId = wall.id;
                bar.role = BarRole::Main;
                bar.dia = V.dia;
                bar.path = {f.at(u, v, z0), f.at(u, v, z1)};
                bar.shape = bs8666::straight(z1 - z0);
                if (last && bobbed) {
                    const double leg = bobLeg(z1);
                    bar.path.push_back(f.at(u, v + bobDir * (leg - V.dia / 2.0), z1));
                    bar.shape = bs8666::lBar(z1 + V.dia / 2.0 - z0, leg);
                }
                out.bars.push_back(std::move(bar));
            }
    }

    // --- Horizontal bars: outer layer on each face, lapped at vertical joints. At an end
    // framing into another wall they run through it and turn along its far face (L-bars).
    const double hInset = d.cover + H.dia / 2.0;
    const double hFaces[] = {f.v0 + hInset, f.v1 - hInset};
    const WallEnd* startEnd = nullptr;
    const WallEnd* endEnd = nullptr;
    for (const auto& e : ctx.ends) (e.atStart ? startEnd : endEnd) = &e;
    k = 0;
    std::set<const WallEnd*> uCornerEnds;
    for (double z : wallHorizontalLevels(wall, box, st, head, ctx.keepOutZ)) {
        const double lap = bs8666::roundUp(
            ec2::lapLength({H.dia, d.fck, d.fyk, ec2::goodBond(z - f.z0, height), 100.0}), st.lapRounding);
        // Turned leg direction (sign along v): away from this wall's centreline, unless the
        // through wall ends that way (an L corner), then back across.
        auto legDir = [&](const WallEnd& e, double v) {
            const double away = v < vm ? -1.0 : 1.0;
            const double tip = v + away * (lap - H.dia / 2.0);
            return (tip >= e.lo && tip <= e.hi) ? away : -away;
        };
        // Where a face turns: at barU, or one bar earlier when the other face's leg turns
        // across this face (so that leg passes over this bar's corner).
        auto turnU = [&](const WallEnd& e, double v, double other) {
            const bool crossed = legDir(e, other) * (v - other) > 0;
            const double s = e.atStart ? 1.0 : -1.0;
            return e.barU + (crossed ? s * H.dia : 0.0) - s * H.dia / 2.0;  // outer face of the turn
        };
        // Corner U-bar option: at an L corner (both faces' legs turn the same way) the faces run
        // straight to 2 dia short of the turn and one U per level closes the end, its legs
        // lapping the faces (coaxial: modelled as laps).
        auto uCorner = [&](const WallEnd* e) {
            return st.wallCornerUBars && e && legDir(*e, hFaces[0]) == legDir(*e, hFaces[1]);
        };
        const bool uStart = uCorner(startEnd), uEnd = uCorner(endEnd);
        for (int face = 0; face < 2; ++face) {
            const double v = hFaces[face], other = hFaces[1 - face];
            const double ua = uStart ? startEnd->barU + 2.0 * H.dia
                              : startEnd ? turnU(*startEnd, v, other)
                                         : f.u0 + d.cover;
            const double ub = uEnd ? endEnd->barU - 2.0 * H.dia
                              : endEnd ? turnU(*endEnd, v, other)
                                       : f.u1 - d.cover;
            const auto segs = splitAtJoints(f.at(ua, v, z), f.dir(), ub - ua, pours, lap);
            for (size_t s = 0; s < segs.size(); ++s) {
                Bar bar;
                bar.id = wall.id + "-H-" + std::to_string(++k);
                bar.memberId = wall.id;
                bar.role = BarRole::Main;
                bar.dia = H.dia;
                const double a = ua + segs[s].from, b = ua + segs[s].to;
                const bool turnA = startEnd && !uStart && segs[s].atRunStart;
                const bool turnB = endEnd && !uEnd && segs[s].atRunEnd;
                const double ca = turnA ? a + H.dia / 2.0 : a, cb = turnB ? b - H.dia / 2.0 : b;
                const double legLen = lap - H.dia / 2.0;
                if (turnA) bar.path.push_back(f.at(ca, v + legDir(*startEnd, v) * legLen, z));
                bar.path.push_back(f.at(ca, v, z));
                bar.path.push_back(f.at(cb, v, z));
                if (turnB) bar.path.push_back(f.at(cb, v + legDir(*endEnd, v) * legLen, z));
                if (turnA && turnB) bar.shape = bs8666::uBar(lap, b - a, lap);
                else if (turnA || turnB) bar.shape = bs8666::lBar(b - a, lap);
                else bar.shape = bs8666::straight(b - a);
                out.bars.push_back(std::move(bar));
            }
        }
        for (const WallEnd* e : {uStart ? startEnd : nullptr, uEnd ? endEnd : nullptr}) {
            if (!e) continue;
            uCornerEnds.insert(e);
            const double into = e->atStart ? 1.0 : -1.0;  // from the end into the wall
            const double tip = e->barU + into * lap;
            Bar bar;
            bar.id = wall.id + "-HU-" + std::to_string(++k);
            bar.memberId = wall.id;
            bar.role = BarRole::Main;
            bar.dia = H.dia;
            bar.path = {f.at(tip, hFaces[0], z), f.at(e->barU, hFaces[0], z), f.at(e->barU, hFaces[1], z),
                        f.at(tip, hFaces[1], z)};
            bar.shape = bs8666::uBar(lap, std::abs(hFaces[1] - hFaces[0]), lap);
            out.bars.push_back(std::move(bar));
        }
    }
    applyOpenings(out.bars, ctx.openings,
                  {f.alongX ? Axis::Y : Axis::X, d.cover, d.fck, d.fyk, box, st.wallOpeningUBars}, st, out.issues);
    for (const auto& e : ctx.ends)
        out.issues.push_back({Severity::Info, wall.id,
                              uCornerEnds.count(&e)
                                  ? "Horizontals run into " + e.throughId + " and are closed by U-bars at the corner"
                                  : "Horizontals run into " + e.throughId + " and turn along its far face (lap length)"});
    return out;
}

}  // namespace rcd::detailing
