// Other disciplines' obstructions (MEP, steel, precast) as keep-out zones for the bars.
#include <cmath>
#include <string>

#include "rcd/checks/clash.hpp"
#include "rcd/detailing/clash_resolver.hpp"
#include "rcd/engine.hpp"
#include "rcd/examples/wall_slab.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/geometry.hpp"
#include "test_framework.hpp"

using namespace rcd;

namespace {

Bar bar(const std::string& id, int dia, Vec3 a, Vec3 b) {
    Bar out;
    out.id = out.mark = id;
    out.memberId = "S1";
    out.dia = dia;
    out.path = {a, b};
    return out;
}

// A steel beam right through the wall-slab example's slab (z 2750..3000): y 1900..2100.
Obstruction steelBeam() {
    Obstruction o;
    o.id = "SB1";
    o.discipline = Discipline::Steel;
    o.box = {{-500, 1900, 2750}, {6500, 2100, 3000}};
    o.source = "steel.ifc";
    return o;
}

}  // namespace

TEST_CASE("Geometry: grown pushes the box and every cut out") {
    // 100 cube less the corner above x + z = 100, grown 10: box -10..110, cut x + z <= 100 + 10 sqrt2.
    const Solid wedge({*Piece::clipped({{0, 0, 0}, {100, 100, 100}}, {Plane::through({100, 0, 0}, {1, 0, 1})})});
    const Solid g = grown(wedge, 10);
    CHECK(g.pieces().size() == 1);
    CHECK(std::abs(g.bounds().min.x + 10) < 1e-9 && std::abs(g.bounds().max.z - 110) < 1e-9);
    CHECK(g.contains({-5, 50, -5}));
    CHECK(g.contains({55, 50, 55}));    // 110 / sqrt2 = 77.8 < 100 / sqrt2 + 10 = 80.7
    CHECK(!g.contains({60, 50, 60}));   // 120 / sqrt2 = 84.9: outside
    CHECK(grown(wedge, 0).pieces()[0].cuts().size() == 1);
}

TEST_CASE("Obstructions: clash finding per obstruction and mark, with clearance") {
    // MEP duct y 480..560, z 0..300; H12 along x at y 500 hits it.
    Obstruction duct;
    duct.id = "D1";
    duct.discipline = Discipline::Mep;
    duct.box = {{400, 480, 0}, {600, 560, 300}};
    const Bar hit = bar("A", 12, {40, 500, 40}, {960, 500, 40});
    // y 440: 40 - 6 = 34 mm clear of the duct face.
    const Bar near = bar("B", 12, {40, 440, 40}, {960, 440, 40});
    const auto issues = checks::keepOutClashes({hit, near}, {checks::keepOutOf(duct)});
    CHECK(issues.size() == 1 && issues[0].key == "obstruction:D1|A");
    CHECK(issues[0].message == "1 bar(s) of mark A clash with MEP obstruction D1 (first A)");
    CHECK(issues[0].at && issues[0].at->y == 520);
    // A 35 mm clearance catches B (34 mm clear); 34 does not.
    CHECK(checks::keepOutClashes({near}, {checks::keepOutOf(duct, 35)}).size() == 1);
    CHECK(checks::keepOutClashes({near}, {checks::keepOutOf(duct, 33.9)}).empty());
}

TEST_CASE("Obstructions: a sloped obstruction is checked on its real shape") {
    // Precast unit: x 0..1000 box with the corner above x + z = 1000 cut off. A bar at
    // z 900, x 400..600 is under the box top but above the slope (x + z = 1300..1500).
    Obstruction unit;
    unit.id = "P1";
    unit.discipline = Discipline::Precast;
    unit.box = {{0, 0, 0}, {1000, 1000, 1000}};
    unit.shape = Solid({*Piece::clipped(unit.box, {Plane::through({1000, 0, 0}, {1, 0, 1})})});
    const Bar above = bar("A", 16, {400, 500, 900}, {600, 500, 900});
    CHECK(checks::keepOutClashes({above}, {checks::keepOutOf(unit)}).empty());
    unit.shape = {};  // as a box it would clash
    CHECK(checks::keepOutClashes({above}, {checks::keepOutOf(unit)}).size() == 1);
}

TEST_CASE("Obstructions: the resolver moves a bar clear, clearance included") {
    // Duct y 480..560; H12 at y 500; clearance 25: keep out y 449..591 (+-6 radius +-25).
    // Smallest clear move in the mat: -55 to y 445 (+95 the other way).
    const checks::Concrete c{{Box3{{0, 0, 0}, {1000, 1000, 300}}}, {}};
    Obstruction duct;
    duct.id = "D1";
    duct.discipline = Discipline::Mep;
    duct.box = {{400, 480, 0}, {600, 560, 300}};
    std::vector<Bar> bars{bar("A", 12, {40, 500, 40}, {960, 500, 40})};
    const auto keep = std::vector<checks::KeepOut>{checks::keepOutOf(duct, 25)};
    const auto notes = detailing::resolveClashes(bars, keep, c, {{"S1", 25}}, {});
    CHECK(notes.size() == 1 && notes[0].message.find("moved 55 mm clear of MEP obstruction D1") != std::string::npos);
    CHECK(bars[0].path[0].y == 445);
    CHECK(checks::keepOutClashes(bars, keep).empty());
}

TEST_CASE("Obstructions: round-trip through the model JSON and reported by the engine") {
    Model m = examples::wallSlab();
    Obstruction sloped = steelBeam();
    sloped.id = "SB2";
    sloped.shape = Solid({*Piece::clipped(sloped.box, {Plane::through({0, 2000, 2900}, {0, 0.1, 1})})});
    m.obstructions = {steelBeam(), sloped};
    m.clashRules.obstructionClearance = 20;
    const Model back = exchange::modelFromJson(exchange::modelToJson(m));
    CHECK(back.obstructions.size() == 2 && back.clashRules.obstructionClearance == 20);
    CHECK(back.obstructions[0].discipline == Discipline::Steel && back.obstructions[0].source == "steel.ifc");
    CHECK(back.obstructions[0].shape.empty() && back.obstructions[1].shape.pieces().size() == 1);
    CHECK(back.obstructions[1].shape.pieces()[0].cuts().size() == 1);

    m.obstructions = {steelBeam()};
    const auto run = runDetailing(m);
    int found = 0;
    for (const auto& i : run.issues)
        if (i.key.rfind("obstruction:SB1|", 0) == 0) {
            ++found;
            CHECK(i.message.find("clash with Steel obstruction SB1") != std::string::npos);
        }
    CHECK(found > 0);  // slab bars across the beam cannot move 100 mm clear of a 7 m long beam
    // Without it the slab has no obstruction findings.
    m.obstructions.clear();
    for (const auto& i : runDetailing(m).issues) CHECK(i.key.rfind("obstruction:", 0) != 0);
}
