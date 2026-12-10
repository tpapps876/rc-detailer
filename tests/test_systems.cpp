#include <algorithm>
#include <cmath>
#include <string>

#include "rcd/codes/ec2.hpp"
#include "rcd/detailing/beam_detailer.hpp"
#include "rcd/detailing/pile_cap_detailer.hpp"
#include <nlohmann/json.hpp>

#include "rcd/engine.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/examples/beam_frame.hpp"
#include "rcd/examples/two_storey_column.hpp"
#include "rcd/examples/wall_slab.hpp"
#include "rcd/systems/library.hpp"
#include "rcd/systems/recognition.hpp"
#include "test_framework.hpp"

using namespace rcd;

namespace {

ConcreteElement element(std::string id, ElementKind kind, Box3 box) {
    ConcreteElement e;
    e.id = std::move(id);
    e.kind = kind;
    e.box = box;
    return e;
}

// Piled foundation: cap PC 2400 x 2400 x 1050 (top at 0) on a 600 square pile 15 m long, and a
// 300 x 600 ground beam from the cap's +X face to x = 8000.
Model piledFoundation() {
    Model m;
    m.elements.push_back(element("CAP", ElementKind::Foundation, {{0, 0, -1050}, {2400, 2400, 0}}));
    m.elements.push_back(element("PILE", ElementKind::Foundation, {{900, 900, -16050}, {1500, 1500, -1050}}));
    m.elements.push_back(element("GBEAM", ElementKind::Beam, {{2400, 1050, -600}, {8000, 1350, 0}}));
    return m;
}

// Lift pit: base 3000 square x 400 under four 250 walls 1000 high closing the box.
Model liftPit(double size = 3000) {
    Model m;
    const double s = size, t = 250;
    m.elements.push_back(element("BASE", ElementKind::Foundation, {{0, 0, -1400}, {s, s, -1000}}));
    m.elements.push_back(element("WS", ElementKind::Wall, {{0, 0, -1000}, {s, t, 0}}));
    m.elements.push_back(element("WN", ElementKind::Wall, {{0, s - t, -1000}, {s, s, 0}}));
    m.elements.push_back(element("WW", ElementKind::Wall, {{0, t, -1000}, {t, s - t, 0}}));
    m.elements.push_back(element("WE", ElementKind::Wall, {{s - t, t, -1000}, {s, s - t, 0}}));
    return m;
}

const systems::SystemMatch& matchOf(const systems::Recognition& r, const std::string& id) {
    const auto* m = r.find(id);
    static const systems::SystemMatch none{};
    return m ? *m : none;
}

int countBars(const std::vector<Bar>& bars, const std::string& tag, const std::string& member = "") {
    return static_cast<int>(std::count_if(bars.begin(), bars.end(), [&](const Bar& b) {
        return (member.empty() || b.memberId == member) && b.id.find("-" + tag + "-") != std::string::npos;
    }));
}

}  // namespace

TEST_CASE("systems: type-name patterns are case-insensitive globs") {
    CHECK(systems::matchesPattern("*pile cap*", "PC-Pile Cap 4 Pile: 2400x2400"));
    CHECK(systems::matchesPattern("*lift pit*", "LIFT PIT wall 250"));
    CHECK(systems::matchesPattern("GB-*-600", "GB-300-600"));
    CHECK(!systems::matchesPattern("GB-*-600", "GB-300-650"));
    CHECK(!systems::matchesPattern("*pile cap*", "Pad foundation"));
}

TEST_CASE("systems: role names parse case- and space-insensitively") {
    CHECK(systemRoleFrom("Pile Cap") == SystemRole::PileCap);
    CHECK(systemRoleFrom("groundbeam") == SystemRole::GroundBeam);
    CHECK(systemRoleFrom("None") == SystemRole::None);
    CHECK(!systemRoleFrom("Raft"));
}

TEST_CASE("systems: geometry finds pile, pile cap and ground beam") {
    const auto r = systems::recognise(piledFoundation());
    CHECK(matchOf(r, "CAP").role == SystemRole::PileCap);
    CHECK(matchOf(r, "PILE").role == SystemRole::Pile);
    CHECK(matchOf(r, "GBEAM").role == SystemRole::GroundBeam);
    CHECK(matchOf(r, "CAP").by == systems::RecognisedBy::Geometry);
    CHECK(std::string(systems::systemOf(SystemRole::GroundBeam)) == "PiledFoundation");
}

TEST_CASE("systems: tag beats mapping beats host data; None opts out") {
    Model m = piledFoundation();
    m.elements[0].systemTag = "None";            // CAP opted out: not a cap, so the beam is plain
    m.elements[0].typeName = "Pile Cap: 2400";   // ignored: the tag wins
    auto r = systems::recognise(m);
    CHECK(!r.find("CAP"));
    CHECK(!r.find("GBEAM"));

    m = piledFoundation();
    m.elements[0].typeName = "Base: PC-2400";
    m.elements[0].predefinedType = "PILE_CAP";
    m.systemMappings = {{"*PC-*", "PileCap"}};
    r = systems::recognise(m);
    CHECK(matchOf(r, "CAP").by == systems::RecognisedBy::Mapping);
    CHECK(matchOf(r, "CAP").why == "'*PC-*'");

    m.systemMappings.clear();
    r = systems::recognise(m);
    CHECK(matchOf(r, "CAP").by == systems::RecognisedBy::HostData);

    m.elements[0].systemTag = "PileCap";
    r = systems::recognise(m);
    CHECK(matchOf(r, "CAP").by == systems::RecognisedBy::Tag);
}

TEST_CASE("systems: a tag that does not suit the element is reported and ignored") {
    Model m = liftPit();
    m.elements[1].systemTag = "PileCap";  // a wall cannot be a pile cap
    const auto r = systems::recognise(m);
    CHECK(r.issues.size() == 1);
    CHECK(matchOf(r, "WS").role == SystemRole::LiftPitWall);  // geometry still finds the pit
}

TEST_CASE("systems: four walls closing a box on a base are a lift pit, up to the size limit") {
    auto r = systems::recognise(liftPit());
    CHECK(matchOf(r, "BASE").role == SystemRole::LiftPitBase);
    for (const char* w : {"WS", "WN", "WW", "WE"}) {
        CHECK(matchOf(r, w).role == SystemRole::LiftPitWall);
        CHECK(matchOf(r, w).instance == "LP1");
    }
    // 6000 square is larger than standard.liftPitMaxPlan (5000): a basement, not a lift pit.
    r = systems::recognise(liftPit(6000));
    CHECK(r.matches.empty());
    // Walls rising 3 m above the base: a core on a slab, not a pit.
    Model core = liftPit();
    for (auto& e : core.elements)
        if (e.kind == ElementKind::Wall) e.box.max.z = 2000;
    CHECK(systems::recognise(core).matches.empty());
    // Three walls do not close a box.
    Model open = liftPit();
    open.elements.pop_back();
    CHECK(systems::recognise(open).matches.empty());
}

TEST_CASE("systems: templates add members with the system design; host designs are kept") {
    Model m = liftPit();
    WallInput own{"OWN", "WS", {}, std::nullopt, false};
    own.design.vertical = {20, 150};
    m.walls.push_back(own);
    WallInput dflt{"DEF", "WN", {}, std::nullopt, true};
    m.walls.push_back(dflt);
    const Model t = systems::withTemplates(m, systems::recognise(m));
    CHECK(t.walls.size() == 4);
    CHECK(t.slabs.size() == 1);
    CHECK(t.slabs[0].id == "BASE");
    CHECK(t.slabs[0].design.coverBottom == 75);
    CHECK(t.walls[0].design.vertical.dia == 20);  // designed in the host: kept
    CHECK(t.walls[1].design.vertical.dia == 16);  // host defaults: lift pit wall design
    CHECK(t.walls[1].design.cover == 50);
    // Idempotent.
    const Model t2 = systems::withTemplates(t, systems::recognise(t));
    CHECK(t2.walls.size() == 4 && t2.slabs.size() == 1);
}

TEST_CASE("systems: lift pit walls get corner U-bars from the lift pit setting") {
    DetailingStandard st;
    st.wallCornerUBars = false;
    st.liftPitCornerUBars = true;
    CHECK(systems::standardFor(SystemRole::LiftPitWall, st).wallCornerUBars);
    CHECK(!systems::standardFor(SystemRole::GroundBeam, st).wallCornerUBars);
}

// Hand check, cap 2400 x 2400 x 1050, cover 75, B H20@150, T H16@200, sides H12@200:
//  B1 / B2: 105 .. 2295 (cover + 1.5 x 20) = 2190 / 150 -> 15 gaps -> 16 bars each way.
//  T1 / T2: 83 .. 2317 = 2234 / 200 -> 12 gaps -> 13 bars each way.
//  Levels: zB1 = -1050 + 75 + 10 = -965, zB2 = -945; zT1 = -75 - 8 = -83, zT2 = -99; leg top
//  -99 - 8 - 10 = -117. Sides from -945 + 10 + 6 + 200 = -729 to -117 - 12 - 6 = -135:
//  594 / 200 -> 3 gaps -> 4 levels x 2 U-bars = 8.
TEST_CASE("pile cap: bottom U-bar mat, top mat and side U-bars (hand check)") {
    const Box3 body{{0, 0, -1050}, {2400, 2400, 0}};
    const PileCapInput cap{"PC1", "CAP", {}, false};
    const auto d = detailing::detailPileCap(cap, body, {});
    CHECK(countBars(d.bars, "B1") == 16);
    CHECK(countBars(d.bars, "B2") == 16);
    CHECK(countBars(d.bars, "T1") == 13);
    CHECK(countBars(d.bars, "T2") == 13);
    CHECK(countBars(d.bars, "S") == 8);
    const auto b1 = std::find_if(d.bars.begin(), d.bars.end(), [](const Bar& b) { return b.id == "PC1-B1-1"; });
    CHECK(b1 != d.bars.end());
    CHECK_NEAR(b1->path[1].z, -965, 1e-6);
    CHECK_NEAR(b1->path[0].z, -117, 1e-6);
    CHECK_NEAR(b1->path[0].x, 85, 1e-6);  // leg at cover + d/2
    CHECK_NEAR(detailing::capFreeTop(cap.design, body), -107, 1e-6);
}

TEST_CASE("pile cap: too shallow for its mats is an error") {
    const PileCapInput cap{"PC1", "CAP", {}, false};
    const auto d = detailing::detailPileCap(cap, {{0, 0, -200}, {1000, 1000, 0}}, {});
    CHECK(d.bars.empty());
    CHECK(d.issues.size() == 1 && d.issues[0].severity == Severity::Error);
}

// Hand check, H16 C32/40, fyd = 500 / 1.15 = 434.8, good bond (EC2 8.4.2, UK NA alpha_ct = 1):
//  fctm = 0.3 x 32^(2/3) = 3.024, fctd = 0.7 x 3.024 / 1.5 = 1.411, fbd = 2.25 x 1.411 = 3.175;
//  lb,rqd = 16 / 4 x 434.8 / 3.175 = 548 -> 550 (rounded up to 25).
TEST_CASE("pile: projection bars anchor lb,rqd into the cap (hand check)") {
    CHECK_NEAR(ec2::lbRqd(16, 32, 500 / 1.15, true), 548, 1.0);
    const PileInput pile{"P1", "PILE", {}, std::nullopt, false};
    const Box3 body{{900, 900, -16050}, {1500, 1500, -1050}};
    const detailing::CapOver cap{{}, {{0, 0, -1050}, {2400, 2400, 0}}};
    const auto d = detailing::detailPile(pile, body, cap, {});
    CHECK(d.bars.size() == 6);
    CHECK_NEAR(d.projection, 550, 1e-6);
    CHECK_NEAR(d.bars[0].path[1].z, -500, 1e-6);
    // On a circle at cover: r = 300 - 75 - 8 = 217 from the pile centre.
    CHECK_NEAR(d.bars[0].path[0].x, 1200 + 217, 1e-6);
    // A 600 deep cap leaves -107 - 8 = -115 above the -600 head: 485, reported.
    const detailing::CapOver shallow{{}, {{0, 0, -600}, {2400, 2400, 0}}};
    const Box3 body2{{900, 900, -15600}, {1500, 1500, -600}};
    const auto s = detailing::detailPile(pile, body2, shallow, {});
    CHECK_NEAR(s.projection, 485, 1e-6);
    CHECK(std::any_of(s.issues.begin(), s.issues.end(), [](const Issue& i) { return i.severity == Severity::Warning; }));
}

// Hand check: the beam starts at the cap's +X face (x = 2400); its bars anchor to the cap's far
// face inside its bottom mat and side U-bars: bar face at 0 + 75 + 20 + 12 = 107, so the bottom
// bar bobs sit at 107 + 20 / 2 = 117. Links stop at the cap face.
TEST_CASE("ground beam: anchors into the pile cap, links stop at its face") {
    const Model m = normalised(piledFoundation());
    CHECK(m.pileCaps.size() == 1 && m.piles.size() == 1 && m.beams.size() == 1);
    const auto& beam = m.beams[0];
    CHECK(beam.design.cover == 50);
    const auto ctx = detailing::beamContext(beam, m);
    CHECK(ctx.startU.has_value());
    CHECK_NEAR(*ctx.startU, 107, 1e-6);
    CHECK(ctx.caps.size() == 1 && ctx.caps[0].anchored);

    const auto run = runDetailing(piledFoundation());
    CHECK(run.systems.size() == 3);
    double minX = 1e9, minLinkX = 1e9;
    for (const auto& b : run.bars) {
        if (b.memberId != beam.id) continue;
        for (const auto& p : b.path) {
            if (b.role == BarRole::Link) minLinkX = std::min(minLinkX, p.x);
            else minX = std::min(minX, p.x);
        }
    }
    CHECK_NEAR(minX, 117, 1e-6);
    CHECK(minLinkX > 2400);
    CHECK(countBars(run.bars, "PB") == 6);
    CHECK(countBars(run.bars, "B1", "CAP") == 16);
}

TEST_CASE("piles nested in a cap family become their own pile members") {
    Model m;
    ConcreteElement cap = element("CAPFAM", ElementKind::Foundation, {{0, 0, -16050}, {2400, 2400, 0}});
    cap.shape = Solid({Piece(Box3{{0, 0, -1050}, {2400, 2400, 0}}), Piece(Box3{{300, 300, -16050}, {900, 900, -1050}}),
                       Piece(Box3{{1500, 1500, -16050}, {2100, 2100, -1050}})});
    m.elements.push_back(cap);
    const auto r = systems::recognise(m);
    CHECK(matchOf(r, "CAPFAM").role == SystemRole::PileCap);
    const Model t = normalised(m);
    CHECK(t.pileCaps.size() == 1);
    CHECK(t.piles.size() == 2);
    CHECK(t.piles[0].body.has_value());
    CHECK_NEAR(systems::capBody(cap).min.z, -1050, 1e-6);
}

TEST_CASE("systems: the shipped examples are not mistaken for a system") {
    // A pad foundation under a column, walls on a slab larger than a lift pit: no matches.
    Model m;
    m.elements.push_back(element("F1", ElementKind::Foundation, {{0, 0, -600}, {1200, 1200, 0}}));
    m.elements.push_back(element("C1", ElementKind::Column, {{450, 450, 0}, {750, 750, 3000}}));
    CHECK(systems::recognise(m).matches.empty());
    for (const Model& ex : {examples::twoStoreyColumn(), examples::wallSlab(), examples::beamFrame()})
        CHECK(systems::recognise(ex).matches.empty());
}

TEST_CASE("Exchange: system fields round-trip and the result lists the systems") {
    Model m = piledFoundation();
    m.elements[0].typeName = "Pile Cap: PC-2400";
    m.elements[1].predefinedType = "PILE";
    m.elements[2].systemTag = "GroundBeam";
    m.systemMappings = {{"*PC-*", "PileCap"}};
    m.beams.push_back({"GB1", "GBEAM", {}, true});
    m.piles.push_back({"P9", "PILE", {}, Box3{{900, 900, -16050}, {1500, 1500, -1050}}, false});
    m.piles[0].design.projection = 600;
    m.standard.liftPitMaxPlan = 4000;
    const std::string text = exchange::modelToJson(m);
    const Model back = exchange::modelFromJson(text);
    CHECK(back.elements[0].typeName == "Pile Cap: PC-2400");
    CHECK(back.elements[1].predefinedType == "PILE");
    CHECK(back.elements[2].systemTag == "GroundBeam");
    CHECK(back.systemMappings.size() == 1 && back.systemMappings[0].target == "PileCap");
    CHECK(back.beams[0].designDefault);
    CHECK(back.piles.size() == 1 && back.piles[0].body.has_value() && back.piles[0].design.projection == 600);
    CHECK(back.standard.liftPitMaxPlan == 4000);
    CHECK(exchange::modelToJson(back) == text);

    const nlohmann::json r = nlohmann::json::parse(exchange::resultToJson(runDetailing(back), back));
    CHECK(r["systems"].size() == 3);
    CHECK(r["systems"][0]["system"] == "PiledFoundation");
    CHECK(r["systems"][0]["role"] == "PileCap");
    CHECK(r["systems"][0]["recognisedBy"] == "Mapping");
    CHECK(r["systems"][1]["recognisedBy"] == "HostData");
    CHECK(r["systems"][2]["recognisedBy"] == "Tag");
    CHECK(r["members"]["P9"]["lapLength"] == 600);
}

// Lift pit walls stand at the base's edges: the outer face starters' feet turn into the base
// (the base stops at that face) and pass under the inner face bars, whose feet sit one bar
// higher. Hand check, WS (along X, outer face y = 50 + 12 + 8 = 70): foot from y = 70 towards +y,
// 292 long (max(starterFootMin, 12 x 16) = 300 - 8), at the bottom level; WW (along Y) two bars up.
TEST_CASE("lift pit: starter feet turn into the base and cross clear at the corners") {
    const auto run = runDetailing(liftPit());
    const auto bar = [&](const std::string& id) {
        return *std::find_if(run.bars.begin(), run.bars.end(), [&](const Bar& b) { return b.id == id; });
    };
    const Bar ws = bar("WS-S-1");
    CHECK_NEAR(ws.path[1].y, 70, 1e-6);
    CHECK(ws.path[0].y > ws.path[1].y);  // into the base
    const Bar ww = bar("WW-S-1");
    CHECK(ww.path[0].x > ww.path[1].x);
    CHECK_NEAR(ww.path[1].z - ws.path[1].z, 2 * 16, 1e-6);
    CHECK(std::none_of(run.issues.begin(), run.issues.end(), [](const Issue& i) {
        return i.severity == Severity::Error || i.key.rfind("bar:", 0) == 0;
    }));
}

TEST_CASE("lift pit: proposed pours cast the four walls together, lift by lift") {
    Model m = liftPit();
    m.pourRecipe = proposePours(m);
    const auto run = runDetailing(m);
    std::vector<std::string> ids;
    for (const auto& p : run.pours) ids.push_back(p.id);
    CHECK((ids == std::vector<std::string>{"BASE", "LP1-lift1"}));
    CHECK(std::none_of(run.issues.begin(), run.issues.end(), [](const Issue& i) { return i.severity != Severity::Info; }));
}
