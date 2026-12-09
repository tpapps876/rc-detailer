#include "rcd/detailing/openings.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"

namespace rcd::detailing {
namespace {

double& coord(Vec3& p, Axis a) { return a == Axis::X ? p.x : a == Axis::Y ? p.y : p.z; }
double coord(const Vec3& p, Axis a) { return a == Axis::X ? p.x : a == Axis::Y ? p.y : p.z; }
double lo(const Box3& b, Axis a) { return coord(b.min, a); }
double hi(const Box3& b, Axis a) { return coord(b.max, a); }

size_t mainSegment(const std::vector<Vec3>& path) {
    size_t best = 0;
    double len = -1;
    for (size_t i = 0; i + 1 < path.size(); ++i)
        if (const double l = length(path[i + 1] - path[i]); l > len) {
            len = l;
            best = i;
        }
    return best;
}

std::optional<Axis> axisOf(Vec3 d) {
    const double ax = std::abs(d.x), ay = std::abs(d.y), az = std::abs(d.z);
    const double l = ax + ay + az;
    if (l < 1e-9) return std::nullopt;
    if (ax > l - 1e-6) return Axis::X;
    if (ay > l - 1e-6) return Axis::Y;
    if (az > l - 1e-6) return Axis::Z;
    return std::nullopt;  // not orthogonal
}

Axis third(Axis a, Axis b) {
    for (Axis c : {Axis::X, Axis::Y, Axis::Z})
        if (c != a && c != b) return c;
    return Axis::X;
}

// A layer of parallel bars: bar direction, level through the member (rounded), dia.
using Layer = std::tuple<Axis, long, int>;
struct LayerInfo {
    std::set<long> cutAt;            // positions of cut bars (lapped lifts count once)
    std::map<long, double> cutExact;  // rounded -> exact position
    double level = 0;                // exact level through the member
    std::vector<double> positions;   // across, in-plane
    double from = 1e18, to = -1e18;  // extent along the bars
};

// U-bars closing the cut ends: for each bar direction, positions cut in both the lowest and
// the highest layer (the two faces), at each side of the opening off the member edge.
int addOpeningUBars(std::vector<Bar>& bars, const Opening& o, const std::map<Layer, LayerInfo>& layers,
                    const OpeningsInput& in, const DetailingStandard& st, const std::string& member) {
    int added = 0;
    for (Axis dir : {Axis::X, Axis::Y, Axis::Z}) {
        const std::pair<const Layer, LayerInfo>* lowFace = nullptr;
        const std::pair<const Layer, LayerInfo>* highFace = nullptr;
        for (const auto& entry : layers) {
            if (std::get<0>(entry.first) != dir || entry.second.cutAt.empty()) continue;
            if (!lowFace || entry.second.level < lowFace->second.level) lowFace = &entry;
            if (!highFace || entry.second.level > highFace->second.level) highFace = &entry;
        }
        if (!lowFace || lowFace == highFace) continue;
        const int dia = std::max(std::get<2>(lowFace->first), std::get<2>(highFace->first));
        const Axis across = third(dir, in.normal);
        // Tension lap of the cut bars (good bond, 100% lapped: EC2 8.7.3).
        const double leg = bs8666::roundUp(ec2::lapLength({dia, in.fck, in.fyk, true, 100.0}), st.lapRounding);
        for (const long c : lowFace->second.cutAt) {
            if (!highFace->second.cutAt.count(c)) continue;
            for (const double side : {-1.0, 1.0}) {
                const double edge = side < 0 ? lo(o.box, dir) : hi(o.box, dir);
                // None where the opening runs to the member edge (a door at the wall base).
                if (edge <= lo(in.member, dir) + in.cover || edge >= hi(in.member, dir) - in.cover) continue;
                const double uc = edge + side * (in.cover + dia / 2.0);
                const double limit = side < 0 ? lo(in.member, dir) + in.cover : hi(in.member, dir) - in.cover;
                const double tip = side < 0 ? std::max(uc - leg, limit) : std::min(uc + leg, limit);
                auto at = [&](double u, double level) {
                    Vec3 p;
                    coord(p, dir) = u;
                    coord(p, in.normal) = level;
                    coord(p, across) = lowFace->second.cutExact.at(c);
                    return p;
                };
                Bar u;
                u.id = member + "-UB-" + o.id + "-" + std::to_string(++added);
                u.memberId = member;
                u.role = BarRole::Main;
                u.dia = dia;
                const double v0 = lowFace->second.level, v1 = highFace->second.level;
                u.path = {at(tip, v0), at(uc, v0), at(uc, v1), at(tip, v1)};
                u.shape = bs8666::uBar(std::abs(tip - uc), v1 - v0, std::abs(tip - uc));
                bars.push_back(std::move(u));
            }
        }
    }
    return added;
}

}  // namespace

std::vector<Bar> cutBar(const Bar& bar, const Box3& zone) {
    if (bar.path.size() < 2) return {bar};
    const size_t i = mainSegment(bar.path);
    const Vec3 p = bar.path[i], q = bar.path[i + 1];
    const auto span = clip(p, q, zone);
    if (!span || span->t1 - span->t0 < 1e-9) return {bar};

    std::vector<Bar> out;
    auto piece = [&](std::vector<Vec3> path, const char* suffix) {
        if (polylineLength(path) < 2.0 * bar.dia) return;
        Bar b = bar;
        b.id = bar.id + suffix;
        b.path = std::move(path);
        b.shape = bs8666::shapeFromPath(b.path, b.dia);
        out.push_back(std::move(b));
    };
    if (span->t0 > 1e-9) {
        std::vector<Vec3> path(bar.path.begin(), bar.path.begin() + static_cast<std::ptrdiff_t>(i) + 1);
        path.push_back(p + (q - p) * span->t0);
        piece(std::move(path), "a");
    }
    if (span->t1 < 1 - 1e-9) {
        std::vector<Vec3> path{p + (q - p) * span->t1};
        path.insert(path.end(), bar.path.begin() + static_cast<std::ptrdiff_t>(i) + 1, bar.path.end());
        piece(std::move(path), "b");
    }
    return out;
}

std::vector<double> trimmerPositions(int count, double start, double outward, int dia,
                                     const std::vector<double>& occupied, double lo_, double hi_) {
    const double pitch = dia + std::max(static_cast<double>(dia), 25.0);
    std::vector<double> out;
    double c = start;
    for (int guard = 0; static_cast<int>(out.size()) < count && guard < 1000; ++guard) {
        if (c < lo_ - 1e-9 || c > hi_ + 1e-9) break;
        const auto near = std::find_if(occupied.begin(), occupied.end(),
                                       [&](double o) { return std::abs(o - c) < pitch - 1e-9; });
        if (near != occupied.end()) {
            c = *near + outward * pitch;
            continue;
        }
        out.push_back(c);
        c += outward * pitch;
    }
    return out;
}

void applyOpenings(std::vector<Bar>& bars, const std::vector<Opening>& openings, const OpeningsInput& in,
                   const DetailingStandard& st, std::vector<Issue>& issues) {
    if (openings.empty() || bars.empty()) return;
    const std::string member = bars.front().memberId;
    int maxDia = 0;
    for (const auto& b : bars)
        if (b.role != BarRole::Link) maxDia = std::max(maxDia, b.dia);
    // Room between the opening (less cover) and the bars for the U-bars.
    const double uRoom = in.uBars ? 2.0 * maxDia : 0.0;

    for (const auto& o : openings) {
        // Zone: the opening grown by cover in-plane, right through the member's thickness.
        Box3 zone = o.box;
        for (Axis a : {Axis::X, Axis::Y, Axis::Z}) {
            if (a == in.normal) {
                coord(zone.min, a) = lo(in.member, a) - 1;
                coord(zone.max, a) = hi(in.member, a) + 1;
            } else {
                coord(zone.min, a) -= in.cover + uRoom;
                coord(zone.max, a) += in.cover + uRoom;
            }
        }

        std::map<Layer, LayerInfo> layers;
        std::vector<Bar> kept;
        for (const auto& bar : bars) {
            if (bar.role == BarRole::Link || bar.path.size() < 2) {
                kept.push_back(bar);
                continue;
            }
            const size_t i = mainSegment(bar.path);
            const auto dir = axisOf(bar.path[i + 1] - bar.path[i]);
            if (!dir || *dir == in.normal) {
                kept.push_back(bar);
                continue;
            }
            const Axis across = third(*dir, in.normal);
            auto& L = layers[{*dir, std::lround(coord(bar.path[i], in.normal)), bar.dia}];
            L.level = coord(bar.path[i], in.normal);
            L.positions.push_back(coord(bar.path[i], across));
            L.from = std::min({L.from, coord(bar.path[i], *dir), coord(bar.path[i + 1], *dir)});
            L.to = std::max({L.to, coord(bar.path[i], *dir), coord(bar.path[i + 1], *dir)});
            auto pieces = cutBar(bar, zone);
            if (pieces.size() != 1 || pieces.front().id != bar.id) {
                L.cutAt.insert(std::lround(L.positions.back()));
                L.cutExact[std::lround(L.positions.back())] = L.positions.back();
            }
            kept.insert(kept.end(), pieces.begin(), pieces.end());
        }
        bars = std::move(kept);

        // Trimmers, half the cut bars each side of the opening, in the same layer.
        int added = 0, k = 0;
        for (const auto& [key, L] : layers) {
            const int cut = static_cast<int>(L.cutAt.size());
            if (cut == 0) continue;
            const Axis dir = std::get<0>(key);
            const int dia = std::get<2>(key);
            const double level = L.level;
            const Axis across = third(dir, in.normal);
            const double lbd = bs8666::roundUp(ec2::lbRqd(dia, in.fck, in.fyk / ec2::kGammaS, true), st.lapRounding);
            // Within the layer's extent and the member (less cover).
            const double a = std::max({L.from, lo(o.box, dir) - lbd, lo(in.member, dir) + in.cover});
            const double b = std::min({L.to, hi(o.box, dir) + lbd, hi(in.member, dir) - in.cover});
            const double edgeLo = lo(in.member, across) + in.cover + dia / 2.0;
            const double edgeHi = hi(in.member, across) - in.cover - dia / 2.0;
            const int perSide = (cut + 1) / 2;
            for (const double outward : {-1.0, 1.0}) {
                const double start = outward < 0 ? lo(o.box, across) - in.cover - uRoom - dia / 2.0
                                                 : hi(o.box, across) + in.cover + uRoom + dia / 2.0;
                if (start < edgeLo || start > edgeHi) continue;  // the opening runs to the member edge
                const auto pos = trimmerPositions(perSide, start, outward, dia, L.positions, edgeLo, edgeHi);
                if (static_cast<int>(pos.size()) < perSide)
                    issues.push_back({Severity::Warning, member,
                                      "No room for all trimmers beside opening " + o.id + " (" +
                                          std::to_string(pos.size()) + " of " + std::to_string(perSide) + ")"});
                for (double c : pos) {
                    Bar t;
                    t.id = member + "-TR-" + o.id + "-" + std::to_string(++k);
                    t.memberId = member;
                    t.role = BarRole::Main;
                    t.dia = dia;
                    Vec3 p0, p1;
                    coord(p0, in.normal) = coord(p1, in.normal) = level;
                    coord(p0, across) = coord(p1, across) = c;
                    coord(p0, dir) = a;
                    coord(p1, dir) = b;
                    t.path = {p0, p1};
                    t.shape = bs8666::straight(b - a);
                    bars.push_back(std::move(t));
                    ++added;
                }
            }
        }
        const int uBars = in.uBars ? addOpeningUBars(bars, o, layers, in, st, member) : 0;
        int diagonals = 0;
        if (st.openingDiagonals && !layers.empty()) {
            // Size: the largest bar in the member's layers; levels: just inside each face's
            // innermost layer.
            int dia = 0;
            for (const auto& [key, L] : layers) dia = std::max(dia, std::get<2>(key));
            const double mid = (lo(in.member, in.normal) + hi(in.member, in.normal)) / 2;
            std::optional<double> lowFace, highFace;
            for (const auto& [key, L] : layers) {
                const double half = std::get<2>(key) / 2.0;
                if (L.level < mid) lowFace = std::max(lowFace.value_or(-1e18), L.level + half + dia / 2.0);
                else highFace = std::min(highFace.value_or(1e18), L.level - half - dia / 2.0);
            }
            std::vector<double> levels;
            if (lowFace && *lowFace + dia / 2.0 <= mid) levels.push_back(*lowFace);
            if (highFace && *highFace - dia / 2.0 >= mid) levels.push_back(*highFace);

            std::vector<Axis> plane;
            for (Axis a : {Axis::X, Axis::Y, Axis::Z})
                if (a != in.normal) plane.push_back(a);
            const Axis p = plane[0], q = plane[1];
            const double lbd = bs8666::roundUp(ec2::lbRqd(dia, in.fck, in.fyk / ec2::kGammaS, true), st.lapRounding);
            Box3 inner = in.member;  // the member less cover, in-plane
            for (Axis a : plane) {
                coord(inner.min, a) += in.cover;
                coord(inner.max, a) -= in.cover;
            }
            // Centre offset per in-plane axis: the bar clears the corner of the opening grown by cover.
            // With U-bars round the opening the bar also clears them (uRoom).
            const double off = in.cover + uRoom + dia / (2.0 * std::sqrt(2.0)), half = lbd / std::sqrt(2.0);
            for (const double sp : {-1.0, 1.0})
                for (const double sq : {-1.0, 1.0}) {
                    const double cp = sp < 0 ? lo(o.box, p) : hi(o.box, p);
                    const double cq = sq < 0 ? lo(o.box, q) : hi(o.box, q);
                    const bool onEdge = cp <= lo(in.member, p) + in.cover || cp >= hi(in.member, p) - in.cover ||
                                        cq <= lo(in.member, q) + in.cover || cq >= hi(in.member, q) - in.cover;
                    if (onEdge) continue;
                    for (double level : levels) {
                        // Centre out from the corner on its bisector; the bar runs across the
                        // bisector, lbd each way.
                        Vec3 c0, c1;
                        coord(c0, in.normal) = coord(c1, in.normal) = level;
                        const double mp = cp + sp * off, mq = cq + sq * off;
                        coord(c0, p) = mp + half;
                        coord(c0, q) = mq - sp * sq * half;
                        coord(c1, p) = mp - half;
                        coord(c1, q) = mq + sp * sq * half;
                        const auto span = clip(c0, c1, inner);
                        if (!span) continue;
                        const Vec3 a0 = c0 + (c1 - c0) * span->t0, a1 = c0 + (c1 - c0) * span->t1;
                        if (length(a1 - a0) < lbd) continue;
                        Bar t;
                        t.id = member + "-DG-" + o.id + "-" + std::to_string(++diagonals);
                        t.memberId = member;
                        t.role = BarRole::Main;
                        t.dia = dia;
                        t.path = {a0, a1};
                        t.shape = bs8666::straight(length(a1 - a0));
                        bars.push_back(std::move(t));
                    }
                }
        }
        issues.push_back({Severity::Info, member,
                          "Opening " + o.id + ": bars stopped at cover, " + std::to_string(added) +
                              " trimmer bars, " + std::to_string(uBars) + " U-bars, " + std::to_string(diagonals) +
                              " corner diagonals"});
    }
}

}  // namespace rcd::detailing
