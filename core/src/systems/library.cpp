#include "rcd/systems/library.hpp"

#include <algorithm>
#include <set>

namespace rcd::systems {
namespace {

constexpr double kTol = 1.0;              // mm
constexpr std::size_t kMaxShortId = 12;   // longer element ids (Revit UniqueIds) get short member names

bool slender(const Box3& b) {
    return b.max.z - b.min.z >= 3.0 * std::max(b.max.x - b.min.x, b.max.y - b.min.y);
}

}  // namespace

PileCapDesign pileCapDesign() { return {}; }
PileDesign pileDesign() { return {}; }

BeamDesign groundBeamDesign() {
    BeamDesign d;
    d.bottom = {3, 20};
    d.top = {3, 16};
    d.linkDia = 10;
    d.linkSpacing = 200;
    d.cover = 50;  // cast against blinding / heave protection
    return d;
}

WallDesign liftPitWallDesign() {
    WallDesign d;
    d.vertical = {16, 200};
    d.horizontal = {12, 200};  // crack control
    d.cover = 50;              // below ground, BS 8102 water-resisting construction
    return d;
}

SlabDesign liftPitBaseDesign() {
    SlabDesign d;
    d.b1 = d.b2 = d.t1 = d.t2 = {16, 200};
    d.coverBottom = 75;  // cast against the ground (EC2 4.4.1.3(4))
    d.coverTop = 50;
    return d;
}

DetailingStandard standardFor(SystemRole role, const DetailingStandard& standard) {
    DetailingStandard s = standard;
    if (role == SystemRole::LiftPitWall) s.wallCornerUBars = standard.liftPitCornerUBars;
    return s;
}

Box3 capBody(const ConcreteElement& cap) {
    if (cap.shape.empty()) return cap.box;
    std::optional<Box3> body;
    for (const auto& p : cap.shape.pieces()) {
        const Box3& b = p.bounds();
        if (b.max.z < cap.box.max.z - kTol) continue;
        if (!body) body = b;
        else body = Box3{{std::min(body->min.x, b.min.x), std::min(body->min.y, b.min.y), std::min(body->min.z, b.min.z)},
                         {std::max(body->max.x, b.max.x), std::max(body->max.y, b.max.y), std::max(body->max.z, b.max.z)}};
    }
    return body.value_or(cap.box);
}

std::vector<Box3> nestedPiles(const ConcreteElement& cap) {
    std::vector<Box3> piles;
    if (cap.shape.pieces().size() < 2) return piles;
    const Box3 body = capBody(cap);
    for (const auto& p : cap.shape.pieces()) {
        const Box3& b = p.bounds();
        if (slender(b) && b.max.z < cap.box.max.z - kTol && b.min.z < body.min.z - kTol) piles.push_back(b);
    }
    return piles;
}

Model withTemplates(const Model& in, const Recognition& recognition) {
    Model m = in;
    std::set<std::string> used;
    for (const auto& c : m.columns) used.insert(c.column.id);
    for (const auto& b : m.beams) used.insert(b.id);
    for (const auto& s : m.slabs) used.insert(s.id);
    for (const auto& w : m.walls) used.insert(w.id);
    for (const auto& c : m.pileCaps) used.insert(c.id);
    for (const auto& p : m.piles) used.insert(p.id);
    auto numbered = [&](const std::string& prefix) {
        std::string id;
        int n = 0;
        do id = prefix + std::to_string(++n);
        while (used.count(id));
        used.insert(id);
        return id;
    };
    auto name = [&](const ConcreteElement& e, const std::string& prefix) {
        if (e.id.size() > kMaxShortId || used.count(e.id)) return numbered(prefix);
        used.insert(e.id);
        return e.id;
    };
    auto byElement = [](auto& members, const std::string& elementId) {
        return std::find_if(members.begin(), members.end(), [&](const auto& x) { return x.elementId == elementId; });
    };

    for (const auto& e : m.elements) {
        const SystemMatch* match = recognition.find(e.id);
        if (!match) continue;
        switch (match->role) {
            case SystemRole::PileCap: {
                if (auto it = byElement(m.pileCaps, e.id); it == m.pileCaps.end())
                    m.pileCaps.push_back({name(e, "PC"), e.id, pileCapDesign(), false});
                else if (it->designDefault)
                    it->design = pileCapDesign();
                if (byElement(m.piles, e.id) == m.piles.end())
                    for (const auto& body : nestedPiles(e))
                        m.piles.push_back({numbered("P"), e.id, pileDesign(), body, false});
                break;
            }
            case SystemRole::Pile:
                if (auto it = byElement(m.piles, e.id); it == m.piles.end())
                    m.piles.push_back({name(e, "P"), e.id, pileDesign(), std::nullopt, false});
                else if (it->designDefault)
                    it->design = pileDesign();
                break;
            case SystemRole::GroundBeam:
                if (auto it = byElement(m.beams, e.id); it == m.beams.end())
                    m.beams.push_back({name(e, "GB"), e.id, groundBeamDesign(), false});
                else if (it->designDefault)
                    it->design = groundBeamDesign();
                break;
            case SystemRole::LiftPitWall:
                if (auto it = byElement(m.walls, e.id); it == m.walls.end())
                    m.walls.push_back({name(e, "LPW"), e.id, liftPitWallDesign(), std::nullopt, false});
                else
                    for (auto& w : m.walls)  // every leg of the element
                        if (w.elementId == e.id && w.designDefault) w.design = liftPitWallDesign();
                break;
            case SystemRole::LiftPitBase:
                if (auto it = byElement(m.slabs, e.id); it == m.slabs.end())
                    m.slabs.push_back({name(e, "LPB"), e.id, liftPitBaseDesign(), false});
                else if (it->designDefault)
                    it->design = liftPitBaseDesign();
                break;
            case SystemRole::None: break;
        }
    }
    return m;
}

}  // namespace rcd::systems
