#include "rcd/hosting/pour_proposal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>

namespace rcd::hosting {

PourRules PourRules::from(const DetailingStandard& standard) {
    PourRules r;
    r.kickerHeight = standard.kickerHeight;
    r.maxWallLift = standard.maxWallLift;
    return r;
}

namespace {

constexpr std::size_t kMaxShortId = 12;  // longer ids (Revit UniqueIds, IFC GlobalIds) are replaced

bool isVertical(ElementKind k) { return k == ElementKind::Column || k == ElementKind::Wall; }
bool isFoundation(ElementKind k) { return k == ElementKind::Foundation || k == ElementKind::Pad; }
bool isFloor(ElementKind k) { return k == ElementKind::Slab || k == ElementKind::Beam; }

const char* letter(ElementKind k) {
    switch (k) {
        case ElementKind::Column: return "C";
        case ElementKind::Wall: return "W";
        case ElementKind::Beam: return "B";
        case ElementKind::Slab: return "S";
        case ElementKind::Foundation:
        case ElementKind::Pad: return "F";
    }
    return "E";
}

// Plan boxes overlap or touch (within tol).
bool touchInPlan(const Box3& a, const Box3& b, double tol) {
    return a.min.x <= b.max.x + tol && b.min.x <= a.max.x + tol && a.min.y <= b.max.y + tol &&
           b.min.y <= a.max.y + tol;
}

std::string level(double z) {
    const long v = std::lround(z);
    return (v >= 0 ? "+" : "") + std::to_string(v);
}

// Unique pour ids: never an element id (those are the starting pours) or an id made earlier.
class Ids {
public:
    explicit Ids(const std::vector<ConcreteElement>& elements) {
        for (const auto& e : elements) used_.insert(e.id);
    }
    std::string make(const std::string& base) {
        std::string id = base;
        for (int n = 2; used_.count(id); ++n) id = base + "-" + std::to_string(n);
        used_.insert(id);
        return id;
    }
    // Next free "<prefix><n>".
    std::string numbered(const std::string& prefix, int& n) {
        std::string id;
        do id = prefix + std::to_string(++n);
        while (used_.count(id));
        used_.insert(id);
        return id;
    }

private:
    std::set<std::string> used_;
};

// A floor or a foundation: the pour that vertical elements' nodes and kickers are cast with.
struct Support {
    std::vector<const ConcreteElement*> elements;
    double bottom = 0, top = 0;
    bool foundation = false;
    std::string id;                    // the proposed pour's id
    std::vector<std::string> castWith; // vertical pieces cast in this pour
};

enum class Owner { Lift, Node, Kicker };

struct Interval {
    double z0 = 0, z1 = 0;
    Owner owner = Owner::Lift;
    int support = -1;  // index into supports for Node / Kicker
};

struct Final {
    std::string id;
    double level = 0;
    int rank = 0;  // 0 foundation, 1 lift, 2 floor
};

std::vector<Support> findSupports(const std::vector<ConcreteElement>& elements, double tol) {
    std::vector<Support> supports;
    // Floors: slabs and beams whose level bands overlap (more than tol), swept bottom up.
    std::vector<const ConcreteElement*> floorElements;
    for (const auto& e : elements)
        if (isFloor(e.kind)) floorElements.push_back(&e);
    std::stable_sort(floorElements.begin(), floorElements.end(), [](const auto* a, const auto* b) {
        return a->box.min.z < b->box.min.z;
    });
    for (const auto* e : floorElements) {
        if (!supports.empty() && e->box.min.z < supports.back().top - tol) {
            auto& s = supports.back();
            s.elements.push_back(e);
            s.top = std::max(s.top, e->box.max.z);
            continue;
        }
        supports.push_back({{e}, e->box.min.z, e->box.max.z, false, {}, {}});
    }
    for (const auto& e : elements)
        if (isFoundation(e.kind)) supports.push_back({{&e}, e.box.min.z, e.box.max.z, true, {}, {}});
    return supports;
}

// Cuts a vertical element into lifts and the pieces cast with floors / bases.
std::vector<Interval> cutVertical(const ConcreteElement& v, const std::vector<Support>& supports,
                                  const PourRules& rules) {
    const double tol = rules.tolerance;
    const double zb = v.box.min.z, zt = v.box.max.z;
    struct Range {
        double z0, z1;
        Owner owner;
        int support;
    };
    std::vector<Range> ranges;
    for (std::size_t i = 0; i < supports.size(); ++i) {
        std::optional<double> soffit, top, kickerBase;
        for (const auto* e : supports[i].elements) {
            if (!touchInPlan(v.box, e->box, tol)) continue;
            if (e->box.min.z < zt - tol && e->box.max.z > zb + tol) {  // passes through: a node
                soffit = std::min(soffit.value_or(e->box.min.z), e->box.min.z);
                top = std::max(top.value_or(e->box.max.z), e->box.max.z);
            }
            if (e->box.max.z >= zb - tol && e->box.max.z < zt - tol)  // v rises above its top
                kickerBase = std::max(kickerBase.value_or(e->box.max.z), e->box.max.z);
        }
        const int s = static_cast<int>(i);
        if (soffit) ranges.push_back({std::max(zb, *soffit), std::min(zt, *top), Owner::Node, s});
        if (kickerBase && rules.kickerHeight > tol)
            ranges.push_back({*kickerBase, std::min(zt, *kickerBase + rules.kickerHeight), Owner::Kicker, s});
    }

    std::vector<double> levels{zb, zt};
    for (const auto& r : ranges)
        for (double z : {r.z0, r.z1})
            if (z > zb + tol && z < zt - tol) levels.push_back(z);
    std::sort(levels.begin(), levels.end());
    levels.erase(std::unique(levels.begin(), levels.end(), [&](double a, double b) { return b - a <= tol; }),
                 levels.end());
    levels.back() = zt;

    // Owner of each band: a node wins over a kicker, which wins over the lift.
    std::vector<Interval> out;
    for (std::size_t i = 0; i + 1 < levels.size(); ++i) {
        const double mid = 0.5 * (levels[i] + levels[i + 1]);
        Interval band{levels[i], levels[i + 1], Owner::Lift, -1};
        for (Owner want : {Owner::Node, Owner::Kicker}) {
            const auto hit = std::find_if(ranges.begin(), ranges.end(), [&](const Range& r) {
                return r.owner == want && mid > r.z0 && mid < r.z1;
            });
            if (hit != ranges.end()) {
                band.owner = want;
                band.support = hit->support;
                break;
            }
        }
        // Merge with the band below when it goes to the same pour.
        if (!out.empty() && out.back().support == band.support &&
            (out.back().owner == Owner::Lift) == (band.owner == Owner::Lift)) {
            out.back().z1 = band.z1;
            if (band.owner == Owner::Node) out.back().owner = Owner::Node;
            continue;
        }
        out.push_back(band);
    }

    // Long wall lifts: equal lifts no longer than maxWallLift.
    if (v.kind != ElementKind::Wall || rules.maxWallLift <= tol) return out;
    std::vector<Interval> lifts;
    for (const auto& band : out) {
        const double h = band.z1 - band.z0;
        if (band.owner != Owner::Lift || h <= rules.maxWallLift + tol) {
            lifts.push_back(band);
            continue;
        }
        const int n = static_cast<int>(std::ceil(h / rules.maxWallLift - tol / rules.maxWallLift));
        for (int k = 0; k < n; ++k)
            lifts.push_back({band.z0 + h * k / n, k + 1 == n ? band.z1 : band.z0 + h * (k + 1) / n, Owner::Lift, -1});
    }
    return lifts;
}

}  // namespace

std::vector<PourOp> proposePours(const std::vector<ConcreteElement>& elements, const PourRules& rules) {
    std::vector<PourOp> recipe;
    std::vector<RenameOp> renames;
    std::vector<Final> finals;
    Ids ids(elements);
    auto supports = findSupports(elements, rules.tolerance);

    // Short names for elements with long ids, numbered by kind in position order.
    std::vector<const ConcreteElement*> ordered;
    for (const auto& e : elements) ordered.push_back(&e);
    std::stable_sort(ordered.begin(), ordered.end(), [](const auto* a, const auto* b) {
        return std::tie(a->box.min.z, a->box.min.x, a->box.min.y) <
               std::tie(b->box.min.z, b->box.min.x, b->box.min.y);
    });
    std::set<std::string> elementIds;
    for (const auto& e : elements) elementIds.insert(e.id);
    auto baseNames = [&] {
        std::vector<std::pair<const ConcreteElement*, std::string>> names;
        std::array<int, 6> counters{};
        for (const auto* e : ordered) {
            if (e->id.size() <= kMaxShortId) {
                names.emplace_back(e, e->id);
                continue;
            }
            int& n = counters[static_cast<std::size_t>(e->kind)];
            std::string name;
            do name = std::string(letter(e->kind)) + std::to_string(++n);
            while (elementIds.count(name));
            names.emplace_back(e, name);
        }
        return names;
    }();
    auto baseOf = [&](const ConcreteElement& e) {
        for (const auto& [el, name] : baseNames)
            if (el == &e) return name;
        return e.id;
    };

    // Floor pours L1, L2 ... bottom up; foundations keep their (short) name.
    int floorNo = 0;
    for (auto& s : supports) {
        if (s.foundation) {
            const auto& e = *s.elements.front();
            s.id = e.id.size() <= kMaxShortId ? e.id : ids.make(baseOf(e));
        } else {
            s.id = ids.numbered("L", floorNo);
        }
    }

    // Lift pieces per element: (element id) -> (z0, z1, piece id), for groups cast together.
    struct LiftPiece {
        double z0, z1;
        std::string id;
    };
    std::map<std::string, std::vector<LiftPiece>> liftsOf;

    // Vertical elements: split into lifts, nodes and kickers.
    for (const auto* vp : ordered) {
        const auto& v = *vp;
        if (!isVertical(v.kind)) continue;
        const auto bands = cutVertical(v, supports, rules);
        const std::string base = baseOf(v);
        std::vector<std::string> pieceIds;
        int liftNo = 0, nodeNo = 0;
        for (const auto& b : bands) {
            if (b.owner == Owner::Lift) {
                const std::string id = ids.make(base + "-lift" + std::to_string(++liftNo));
                pieceIds.push_back(id);
                renames.push_back({id, base + " lift " + std::to_string(liftNo) + " (" + level(b.z0) + " to " +
                                           level(b.z1) + ")"});
                finals.push_back({id, b.z1, 1});
                liftsOf[v.id].push_back({b.z0, b.z1, id});
            } else {
                const char* what = b.owner == Owner::Node ? "-node" : "-kicker";
                pieceIds.push_back(ids.make(base + what + std::to_string(++nodeNo)));
                supports[static_cast<std::size_t>(b.support)].castWith.push_back(pieceIds.back());
            }
        }
        if (bands.size() == 1) {  // one piece: the element's own pour, renamed by a combine
            recipe.push_back(CombineOp{{v.id}, pieceIds.front(), std::nullopt});
            continue;
        }
        std::string rest = v.id;
        for (std::size_t i = 0; i + 1 < bands.size(); ++i) {
            const std::string high = i + 2 == bands.size() ? pieceIds.back() : ids.make(base + "-rest" + std::to_string(i + 1));
            recipe.push_back(SplitOp{rest, {Axis::Z, bands[i].z1}, pieceIds[i], high});
            rest = high;
        }
    }

    // Groups cast together: lifts at the same levels in every element of the group become one pour.
    for (const auto& g : rules.castTogether) {
        if (g.elementIds.size() < 2 || !liftsOf.count(g.elementIds.front())) continue;
        int liftNo = 0;
        for (const auto& first : liftsOf[g.elementIds.front()]) {
            std::vector<std::string> parts;
            for (const auto& id : g.elementIds) {
                const auto it = liftsOf.find(id);
                if (it == liftsOf.end()) break;
                const auto same = std::find_if(it->second.begin(), it->second.end(), [&](const LiftPiece& p) {
                    return std::abs(p.z0 - first.z0) <= rules.tolerance && std::abs(p.z1 - first.z1) <= rules.tolerance;
                });
                if (same == it->second.end()) break;
                parts.push_back(same->id);
            }
            if (parts.size() != g.elementIds.size()) continue;
            const std::string id = ids.make(g.name + "-lift" + std::to_string(++liftNo));
            recipe.push_back(CombineOp{parts, id, std::nullopt});
            const std::set<std::string> gone(parts.begin(), parts.end());
            std::erase_if(renames, [&](const RenameOp& r) { return gone.count(r.pour) > 0; });
            std::erase_if(finals, [&](const Final& f) { return gone.count(f.id) > 0; });
            renames.push_back({id, g.name + " lift " + std::to_string(liftNo) + " (" + level(first.z0) + " to " +
                                       level(first.z1) + ")"});
            finals.push_back({id, first.z1, 1});
        }
    }

    // Floors and foundations, with the vertical pieces cast in them.
    int floorIndex = 0;
    for (const auto& s : supports) {
        std::vector<std::string> parts;
        for (const auto* e : s.elements) parts.push_back(e->id);
        parts.insert(parts.end(), s.castWith.begin(), s.castWith.end());
        if (parts.size() > 1 || parts.front() != s.id) recipe.push_back(CombineOp{parts, s.id, std::nullopt});
        if (s.foundation) {
            renames.push_back({s.id, "Base " + baseOf(*s.elements.front())});
            finals.push_back({s.id, s.top, 0});
        } else {
            renames.push_back({s.id, "Floor " + std::to_string(++floorIndex) + " (" + level(s.top) + ")"});
            finals.push_back({s.id, s.top, 2});
        }
    }

    for (auto& r : renames) recipe.push_back(std::move(r));
    std::stable_sort(finals.begin(), finals.end(), [](const Final& a, const Final& b) {
        const long la = std::lround(a.level), lb = std::lround(b.level);  // whole mm: ties are ties
        return std::tie(la, a.rank, a.id) < std::tie(lb, b.rank, b.id);
    });
    int seq = 0;
    for (const auto& f : finals) recipe.push_back(SequenceOp{f.id, ++seq});
    return recipe;
}

}  // namespace rcd::hosting
