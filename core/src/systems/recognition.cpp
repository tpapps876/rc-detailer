#include "rcd/systems/recognition.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>

namespace rcd::systems {
namespace {

constexpr double kTol = 1.0;  // mm

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool isFoundation(ElementKind k) { return k == ElementKind::Foundation || k == ElementKind::Pad; }

// Taller than three times its largest plan dimension: a pile, not a base.
bool slender(const Box3& b) {
    return b.max.z - b.min.z >= 3.0 * std::max(b.max.x - b.min.x, b.max.y - b.min.y);
}

bool planOverlap(const Box3& a, const Box3& b, double tol) {
    return a.min.x < b.max.x + tol && b.min.x < a.max.x + tol && a.min.y < b.max.y + tol && b.min.y < a.max.y + tol;
}

// A role for an element from a mapping target: a role name, or a system resolved by kind / shape.
std::optional<SystemRole> roleFor(const std::string& target, const ConcreteElement& e) {
    if (auto r = systemRoleFrom(target)) return r;
    const std::string t = lower(target);
    if (t == "piledfoundation") {
        if (e.kind == ElementKind::Beam) return SystemRole::GroundBeam;
        if (isFoundation(e.kind) || e.kind == ElementKind::Column)
            return slender(e.box) ? SystemRole::Pile : SystemRole::PileCap;
    }
    if (t == "liftpit") {
        if (e.kind == ElementKind::Wall) return SystemRole::LiftPitWall;
        if (isFoundation(e.kind) || e.kind == ElementKind::Slab) return SystemRole::LiftPitBase;
    }
    return std::nullopt;
}

std::optional<SystemRole> roleFromPredefined(const std::string& predefined) {
    const std::string p = lower(predefined);
    if (p == "pile_cap") return SystemRole::PileCap;
    if (p == "footing_beam") return SystemRole::GroundBeam;
    if (p == "pile") return SystemRole::Pile;
    return std::nullopt;
}

// Walls standing on `base` that close a box: along all four sides of their own plan extent, each
// over half the side (the base may project past them as a toe). A lift pit.
std::vector<const ConcreteElement*> pitWalls(const ConcreteElement& base, const std::vector<ConcreteElement>& elements,
                                             double maxPlan, double maxDepth) {
    const Box3& b = base.box;
    std::vector<const ConcreteElement*> standing;
    for (const auto& e : elements) {
        if (e.kind != ElementKind::Wall) continue;
        const Box3& w = e.box;
        // Its foot within the base's depth, its top above the base, its plan on the base.
        if (w.min.z < b.min.z - kTol || w.min.z > b.max.z + kTol || w.max.z <= b.max.z + kTol) continue;
        if (w.max.z - b.max.z > maxDepth + kTol) continue;  // a core rising through the building, not a pit
        if (w.min.x < b.min.x - kTol || w.max.x > b.max.x + kTol || w.min.y < b.min.y - kTol || w.max.y > b.max.y + kTol)
            continue;
        standing.push_back(&e);
    }
    if (standing.size() < 2) return {};
    Box3 ring = standing.front()->box;
    for (const auto* w : standing) {
        ring.min = {std::min(ring.min.x, w->box.min.x), std::min(ring.min.y, w->box.min.y), 0};
        ring.max = {std::max(ring.max.x, w->box.max.x), std::max(ring.max.y, w->box.max.y), 0};
    }
    const double lenX = ring.max.x - ring.min.x, lenY = ring.max.y - ring.min.y;
    if (lenX > maxPlan + kTol || lenY > maxPlan + kTol) return {};  // a building on a slab, not a pit
    bool edge[4] = {false, false, false, false};  // x0, x1, y0, y1
    std::vector<const ConcreteElement*> walls;
    for (const auto* e : standing) {
        const Box3& w = e->box;
        const double alongX = w.max.x - w.min.x, alongY = w.max.y - w.min.y;
        bool onEdge = false;
        if (std::abs(w.min.x - ring.min.x) <= kTol && alongY >= 0.5 * lenY) onEdge = edge[0] = true;
        if (std::abs(w.max.x - ring.max.x) <= kTol && alongY >= 0.5 * lenY) onEdge = edge[1] = true;
        if (std::abs(w.min.y - ring.min.y) <= kTol && alongX >= 0.5 * lenX) onEdge = edge[2] = true;
        if (std::abs(w.max.y - ring.max.y) <= kTol && alongX >= 0.5 * lenX) onEdge = edge[3] = true;
        if (onEdge) walls.push_back(e);
    }
    if (!(edge[0] && edge[1] && edge[2] && edge[3])) return {};
    return walls;
}

}  // namespace

const char* toString(RecognisedBy b) {
    switch (b) {
        case RecognisedBy::Tag: return "Tag";
        case RecognisedBy::Mapping: return "Mapping";
        case RecognisedBy::HostData: return "HostData";
        case RecognisedBy::Geometry: return "Geometry";
    }
    return "?";
}

const char* systemOf(SystemRole role) {
    switch (role) {
        case SystemRole::PileCap:
        case SystemRole::Pile:
        case SystemRole::GroundBeam: return "PiledFoundation";
        case SystemRole::LiftPitWall:
        case SystemRole::LiftPitBase: return "LiftPit";
        case SystemRole::None: return "";
    }
    return "";
}

const SystemMatch* Recognition::find(const std::string& elementId) const {
    const auto it = std::find_if(matches.begin(), matches.end(),
                                 [&](const SystemMatch& m) { return m.elementId == elementId; });
    return it == matches.end() ? nullptr : &*it;
}

const std::vector<TypeMapping>& shippedMappings() {
    static const std::vector<TypeMapping> rows{
        {"*pile cap*", "PileCap"},          {"*pilecap*", "PileCap"},        {"*pile_cap*", "PileCap"},
        {"*lift pit*", "LiftPit"},          {"*liftpit*", "LiftPit"},        {"*lift_pit*", "LiftPit"},
        {"*ground beam*", "GroundBeam"},    {"*groundbeam*", "GroundBeam"},  {"*ground_beam*", "GroundBeam"},
        {"*foundation beam*", "GroundBeam"}, {"*tie beam*", "GroundBeam"},
        {"*pile*", "Pile"},
    };
    return rows;
}

bool matchesPattern(const std::string& pattern, const std::string& text) {
    const std::string p = lower(pattern), t = lower(text);
    // Iterative glob with backtracking to the last '*'.
    std::size_t pi = 0, ti = 0, star = std::string::npos, mark = 0;
    while (ti < t.size()) {
        if (pi < p.size() && p[pi] == '*') {
            star = pi++;
            mark = ti;
        } else if (pi < p.size() && p[pi] == t[ti]) {
            ++pi;
            ++ti;
        } else if (star != std::string::npos) {
            pi = star + 1;
            ti = ++mark;
        } else {
            return false;
        }
    }
    while (pi < p.size() && p[pi] == '*') ++pi;
    return pi == p.size();
}

bool suits(SystemRole role, ElementKind kind) {
    switch (role) {
        case SystemRole::PileCap: return isFoundation(kind);
        case SystemRole::Pile: return isFoundation(kind) || kind == ElementKind::Column;
        case SystemRole::GroundBeam: return kind == ElementKind::Beam;
        case SystemRole::LiftPitWall: return kind == ElementKind::Wall;
        case SystemRole::LiftPitBase: return isFoundation(kind) || kind == ElementKind::Slab;
        case SystemRole::None: return true;
    }
    return false;
}

Recognition recognise(const Model& model) {
    Recognition out;
    std::map<std::string, SystemMatch> found;   // element id -> match
    std::map<std::string, bool> optedOut;       // tagged "None"
    auto use = [&](const ConcreteElement& e, SystemRole role, RecognisedBy by, std::string why) {
        if (!suits(role, e.kind)) {
            out.issues.push_back({Severity::Warning, "",
                                  std::string("Element ") + e.id + " (" + toString(e.kind) + ") cannot be a " +
                                      toString(role) + " (" + toString(by) + " " + why + "); ignored"});
            return false;
        }
        found[e.id] = {e.id, role, by, std::move(why), ""};
        return true;
    };

    // 1-3: tag, mappings, host data.
    for (const auto& e : model.elements) {
        if (!e.systemTag.empty()) {
            const auto role = systemRoleFrom(e.systemTag);
            if (!role) {
                out.issues.push_back({Severity::Warning, "", "Element " + e.id + ": unknown system tag '" +
                                                                 e.systemTag + "'; ignored"});
            } else if (*role == SystemRole::None) {
                optedOut[e.id] = true;
                continue;
            } else if (use(e, *role, RecognisedBy::Tag, "'" + e.systemTag + "'")) {
                continue;
            }
        }
        if (!e.typeName.empty()) {
            bool matched = false;
            for (const auto* table : {&model.systemMappings, &shippedMappings()}) {
                for (const auto& row : *table) {
                    if (!matchesPattern(row.pattern, e.typeName)) continue;
                    if (const auto role = roleFor(row.target, e); role && suits(*role, e.kind)) {
                        found[e.id] = {e.id, *role, RecognisedBy::Mapping, "'" + row.pattern + "'", ""};
                        matched = true;
                        break;
                    }
                }
                if (matched) break;
            }
            if (matched) continue;
        }
        if (const auto role = roleFromPredefined(e.predefinedType))
            use(e, *role, RecognisedBy::HostData, e.predefinedType);
    }

    // 4. Geometry, for elements nothing else named.
    auto free = [&](const ConcreteElement& e) { return !found.count(e.id) && !optedOut.count(e.id); };
    // Piles: slender foundations (or columns tagged nowhere) hanging under a foundation, which is their cap.
    for (const auto& pile : model.elements) {
        if (!isFoundation(pile.kind) || !slender(pile.box)) continue;
        for (const auto& cap : model.elements) {
            if (&cap == &pile || !isFoundation(cap.kind) || slender(cap.box)) continue;
            const bool under = pile.box.max.z >= cap.box.min.z - kTol && pile.box.max.z <= cap.box.max.z - kTol &&
                               pile.box.min.z < cap.box.min.z && planOverlap(pile.box, cap.box, 0);
            if (!under) continue;
            if (free(pile)) found[pile.id] = {pile.id, SystemRole::Pile, RecognisedBy::Geometry, "slender, under " + cap.id, ""};
            if (free(cap)) found[cap.id] = {cap.id, SystemRole::PileCap, RecognisedBy::Geometry, "on piles", ""};
        }
    }
    // A foundation element with slender pieces hanging under its top body (a cap family with nested piles).
    for (const auto& e : model.elements) {
        if (!free(e) || !isFoundation(e.kind) || e.shape.pieces().size() < 2) continue;
        const bool hasPile = std::any_of(e.shape.pieces().begin(), e.shape.pieces().end(), [&](const Piece& p) {
            return slender(p.bounds()) && p.bounds().max.z < e.box.max.z - kTol;
        });
        if (hasPile) found[e.id] = {e.id, SystemRole::PileCap, RecognisedBy::Geometry, "nested piles", ""};
    }
    // Ground beams: beams meeting a pile cap (touching in plan, overlapping in level).
    for (const auto& beam : model.elements) {
        if (beam.kind != ElementKind::Beam || !free(beam)) continue;
        for (const auto& [id, m] : found) {
            if (m.role != SystemRole::PileCap) continue;
            const auto cap = std::find_if(model.elements.begin(), model.elements.end(),
                                          [&](const ConcreteElement& c) { return c.id == id; });
            const Box3 body = cap->box;
            if (planOverlap(beam.box, body, kTol) && beam.box.min.z < body.max.z && beam.box.max.z > body.min.z) {
                found[beam.id] = {beam.id, SystemRole::GroundBeam, RecognisedBy::Geometry, "meets pile cap " + id, ""};
                break;
            }
        }
    }
    // Lift pits: walls closing a box on a base.
    int pitNo = 0;
    std::map<std::string, std::string> instanceOf;
    for (const auto& base : model.elements) {
        const bool baseKind = isFoundation(base.kind) || base.kind == ElementKind::Slab;
        if (!baseKind || optedOut.count(base.id)) continue;
        const auto it = found.find(base.id);
        if (it != found.end() && it->second.role != SystemRole::LiftPitBase) continue;
        const auto walls = pitWalls(base, model.elements, model.standard.liftPitMaxPlan, model.standard.liftPitMaxDepth);
        if (walls.empty()) continue;
        const std::string instance = "LP" + std::to_string(++pitNo);
        if (it == found.end()) found[base.id] = {base.id, SystemRole::LiftPitBase, RecognisedBy::Geometry, "walls close a box on it", ""};
        instanceOf[base.id] = instance;
        for (const auto* w : walls) {
            if (free(*w)) found[w->id] = {w->id, SystemRole::LiftPitWall, RecognisedBy::Geometry, "closes a box on " + base.id, ""};
            if (found.count(w->id) && found[w->id].role == SystemRole::LiftPitWall) instanceOf[w->id] = instance;
        }
    }

    for (const auto& e : model.elements) {
        const auto it = found.find(e.id);
        if (it == found.end()) continue;
        SystemMatch m = it->second;
        if (const auto inst = instanceOf.find(e.id); inst != instanceOf.end()) m.instance = inst->second;
        out.matches.push_back(std::move(m));
    }
    return out;
}

}  // namespace rcd::systems
