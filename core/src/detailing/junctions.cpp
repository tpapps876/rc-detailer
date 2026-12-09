#include "rcd/detailing/junctions.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"
#include "rcd/detailing/slab_detailer.hpp"

namespace rcd::detailing {
namespace {

constexpr double kTol = 1.0;  // mm: faces closer than this are treated as touching

double overlap(double a0, double a1, double b0, double b1) { return std::max(0.0, std::min(a1, b1) - std::max(a0, b0)); }

}  // namespace

double topMatDepth(const SlabDesign& d) {
    double depth = d.coverTop;
    if (d.t1.spacing > 0) depth += d.t1.dia;
    if (d.t2.spacing > 0) depth += d.t2.dia;
    return depth;
}

std::optional<SlabTopMat> slabTopMatAt(double x, double y, double topZ, const std::vector<SlabInput>& slabs,
                                       const std::vector<ConcreteElement>& elements,
                                       const std::vector<DetailingZone>& zones) {
    for (const auto& s : slabs) {
        const auto el = std::find_if(elements.begin(), elements.end(),
                                     [&](const ConcreteElement& e) { return e.id == s.elementId; });
        if (el == elements.end()) continue;
        const Box3& b = el->box;
        if (std::abs(b.max.z - topZ) > kTol) continue;
        if (x < b.min.x - kTol || x > b.max.x + kTol || y < b.min.y - kTol || y > b.max.y + kTol) continue;
        return SlabTopMat{s.id, b.max.z, b.min.z, topMatDepth(zonedDesign(s, b, zones)), b};
    }
    return std::nullopt;
}

std::optional<bool> primaryOverride(const std::vector<JunctionOverride>& overrides, const std::string& me,
                                    const std::string& other) {
    for (const auto& o : overrides)
        if ((o.a == me && o.b == other) || (o.a == other && o.b == me)) {
            if (o.primary == me) return true;
            if (o.primary == other) return false;
        }
    return std::nullopt;
}

std::vector<Issue> checkJunctionOverrides(const Model& model) {
    std::set<std::string> members;
    for (const auto& b : model.beams) members.insert(b.id);
    for (const auto& w : model.walls) members.insert(w.id);
    std::vector<Issue> issues;
    for (const auto& o : model.junctions) {
        const std::string pair = o.a + "/" + o.b;
        if (!members.count(o.a) || !members.count(o.b))
            issues.push_back({Severity::Warning, o.a, "Junction override " + pair + " names an unknown beam or wall"});
        else if (o.primary != o.a && o.primary != o.b)
            issues.push_back({Severity::Warning, o.a, "Junction override " + pair + ": primary must be one of the pair"});
    }
    return issues;
}

std::optional<SlabTopMat> slabTopMatOver(const Box3& m, const std::vector<SlabInput>& slabs,
                                         const std::vector<ConcreteElement>& elements,
                                         const std::vector<DetailingZone>& zones) {
    return slabTopMatAt((m.min.x + m.max.x) / 2, (m.min.y + m.max.y) / 2, m.max.z, slabs, elements, zones);
}

double headBobLeg(int dia, int fck, int fyk, double embed, bool goodBond) {
    constexpr double kAlpha1Bend = 0.7;  // EC2 Table 8.2, bent bar with cd > 3 dia
    const double lbEq = kAlpha1Bend * ec2::lbRqd(dia, fck, fyk / ec2::kGammaS, goodBond);
    const double minLeg = bs8666::minRadius(dia) + dia + 5.0 * dia;
    return std::max(lbEq - embed, minLeg);
}

std::vector<FreeEdge> freeEdges(const ConcreteElement& slab, const std::vector<ConcreteElement>& elements) {
    const Box3& s = slab.box;
    std::vector<FreeEdge> out;
    for (const Axis axis : {Axis::X, Axis::Y}) {
        const bool x = axis == Axis::X;
        for (const bool atMax : {false, true}) {
            const double at = x ? (atMax ? s.max.x : s.min.x) : (atMax ? s.max.y : s.min.y);
            const double e0 = x ? s.min.y : s.min.x, e1 = x ? s.max.y : s.max.x;  // along the edge
            const bool supported = std::any_of(elements.begin(), elements.end(), [&](const ConcreteElement& o) {
                if (o.id == slab.id) return false;
                const Box3& b = o.box;
                const double n0 = x ? b.min.x : b.min.y, n1 = x ? b.max.x : b.max.y;
                const double t0 = x ? b.min.y : b.min.x, t1 = x ? b.max.y : b.max.x;
                const bool onLine = n0 <= at + kTol && n1 >= at - kTol;
                const bool level = b.max.z >= s.min.z - kTol && b.min.z <= s.max.z + kTol;
                return onLine && level && overlap(t0, t1, e0, e1) >= 0.5 * (e1 - e0);
            });
            if (!supported) out.push_back({axis, at, atMax});
        }
    }
    return out;
}

}  // namespace rcd::detailing
