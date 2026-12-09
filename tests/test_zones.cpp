// User detailing zones: strips that replace a slab layer, extra bars over a region, priority.
#include <algorithm>

#include "rcd/detailing/junctions.hpp"
#include "rcd/detailing/slab_detailer.hpp"
#include "rcd/detailing/zones.hpp"
#include "rcd/engine.hpp"
#include "rcd/examples/wall_slab.hpp"
#include "rcd/exchange/json_io.hpp"
#include "test_framework.hpp"

using namespace rcd;
using namespace rcd::detailing;

namespace {

DetailingZone zone(const std::string& id, ZoneMode mode, BarMat mat, double ylo, double yhi, int priority = 0) {
    DetailingZone z;
    z.id = id;
    z.layer = "B1";
    z.mode = mode;
    z.mat = mat;
    z.region = {{0, ylo, 0}, {1000, yhi, 300}};
    z.priority = priority;
    return z;
}

std::vector<double> vs(const std::vector<BandPosition>& p) {
    std::vector<double> out;
    for (const auto& x : p) out.push_back(x.v);
    return out;
}

}  // namespace

TEST_CASE("Zones: a replace strip cuts the layer into bands") {
    const auto a = zone("A", ZoneMode::Replace, {16, 100}, 300, 600);
    const auto bands = layerBands(0, 1000, {12, 200}, {&a}, true);
    CHECK(bands.size() == 3);
    CHECK(bands[1].lo == 300 && bands[1].hi == 600 && bands[1].zone == &a && bands[1].mat.dia == 16);
    CHECK(!bands[0].zone && !bands[2].zone);
    // Base 0..200 (to 300 - 100); zone 350..550 at 100; base 700..1000 at <= 200 (2 gaps of 150).
    CHECK((vs(bandPositions(bands)) == std::vector<double>{0, 200, 350, 450, 550, 700, 850, 1000}));
    // No zones: the plain layout.
    CHECK((vs(bandPositions(layerBands(0, 1000, {12, 250}, {}, true))) == std::vector<double>{0, 250, 500, 750, 1000}));
}

TEST_CASE("Zones: overlapping strips go to the higher priority, else the first listed") {
    const auto a = zone("A", ZoneMode::Replace, {16, 100}, 300, 600);
    const auto hi = zone("B", ZoneMode::Replace, {20, 150}, 500, 800, 1);
    auto bands = layerBands(0, 1000, {12, 200}, {&a, &hi}, true);
    CHECK(bands.size() == 4 && bands[1].hi == 500 && bands[2].zone == &hi && bands[2].lo == 500 && bands[2].hi == 800);
    const auto same = zone("B", ZoneMode::Replace, {20, 150}, 500, 800);
    bands = layerBands(0, 1000, {12, 200}, {&a, &same}, true);
    CHECK(bands.size() == 4 && bands[1].zone == &a && bands[1].hi == 600 && bands[2].zone == &same);
    // Along Y the band is the region's x extent.
    CHECK(bandOf(a, false).first == 0 && bandOf(a, false).second == 1000);
}

TEST_CASE("Zones: added bars sit midway between the layer's bars") {
    // Layer at 200 c/c; midpoints 100, 300, 500, 700; in 150..650: 300, 500.
    const std::vector<double> layer{0, 200, 400, 600, 800};
    CHECK((addedPositions(layer, 150, 650, 200) == std::vector<double>{300, 500}));
    CHECK((addedPositions(layer, 150, 650, 400) == std::vector<double>{300}));  // every 2nd
    CHECK(addedPositions(layer, 810, 900, 200).empty());
    // Overlapping add zones: the higher priority stays, the other is reported.
    const auto low = zone("L", ZoneMode::Add, {16, 200}, 0, 500);
    const auto high = zone("H", ZoneMode::Add, {16, 200}, 400, 900, 2);
    std::vector<Issue> issues;
    const auto kept = resolveAdds({&low, &high}, "S1", issues);
    CHECK(kept.size() == 1 && kept[0] == &high);
    CHECK(issues.size() == 1 && issues[0].message == "Zone L (B1 add) overlaps zone H of higher priority: not applied");
}

TEST_CASE("Zones: slab strips and added top bars through the engine and JSON") {
    Model m = examples::wallSlab();
    // B1 strip y 1000..2000 at H16 @ 100; extra T1 H16 over the wall (x 0..1000).
    DetailingZone strip;
    strip.id = "Z1";
    strip.memberId = "S1";
    strip.layer = "B1";
    strip.mat = {16, 100};
    strip.region = {{-500, 1000, 2750}, {6500, 2000, 3000}};
    DetailingZone extra;
    extra.id = "Z2";  // no member: found by overlap with S1
    extra.layer = "T1";
    extra.mode = ZoneMode::Add;
    extra.mat = {16, 200};
    extra.region = {{0, -100, 2900}, {1000, 4000, 3100}};
    m.zones = {strip, extra};

    const Model back = exchange::modelFromJson(exchange::modelToJson(m));
    CHECK(back.zones.size() == 2 && back.zones[1].mode == ZoneMode::Add && back.zones[1].memberId.empty());
    CHECK(back.zones[0].mat.dia == 16 && back.zones[0].mat.spacing == 100 && back.zones[0].region.max.y == 2000);

    const auto run = runDetailing(back);
    std::vector<double> stripY, baseT1z;
    int added = 0;
    for (const auto& b : run.bars) {
        if (b.memberId != "S1") continue;
        if (b.id.find("S1-B1-") == 0 && b.dia == 16) stripY.push_back(b.path[0].y);
        if (b.id.find("S1-T1-") == 0 && b.dia == 12) baseT1z.push_back(b.path[0].z);
        if (b.id.find("S1-T1-") == 0 && b.dia == 16) {
            ++added;
            // Free edge x = -500 has U-bars with 500 legs (2h) midway between the T1 bars: the added
            // bars start 25 past their tips, at -500 + 25 cover + 500 + 25 = 50.
            CHECK(b.path.front().x == 50 && b.path.back().x == 1000);
        }
    }
    std::sort(stripY.begin(), stripY.end());
    stripY.erase(std::unique(stripY.begin(), stripY.end()), stripY.end());
    // 1050..1950 at 100: 10 bars.
    CHECK(stripY.size() == 10 && stripY.front() == 1050 && stripY.back() == 1950);
    CHECK(added > 10);
    for (const auto& i : run.issues) CHECK(i.key.rfind("bar:", 0) != 0);
}

TEST_CASE("Zones: other members see the thicker top mat") {
    // wallSlab S1: cover 25, T1 H10, T2 H10 -> top mat 45 deep; a T1 H16 zone makes it 51.
    Model m = examples::wallSlab();
    const auto plain = detailing::slabTopMatAt(1000, 1000, 3000, m.slabs, m.elements, m.zones);
    CHECK(plain && plain->depth == 45);
    DetailingZone z;
    z.id = "Z";
    z.layer = "T1";
    z.mode = ZoneMode::Add;
    z.mat = {16, 200};
    z.region = {{0, 0, 2750}, {1000, 1000, 3000}};
    m.zones = {z};
    CHECK(detailing::slabTopMatAt(1000, 1000, 3000, m.slabs, m.elements, m.zones)->depth == 51);
    CHECK(detailing::zonedDesign(m.slabs[0], m.elements[2].box, m.zones).t1.dia == 16);
}
