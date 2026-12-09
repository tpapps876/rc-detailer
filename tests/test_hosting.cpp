#include <algorithm>

#include "rcd/hosting/export_host.hpp"
#include "rcd/hosting/pour_builder.hpp"
#include "rcd/hosting/pour_hosting.hpp"
#include "test_framework.hpp"

using namespace rcd;
using hosting::PourBuilder;

namespace {

std::vector<ConcreteElement> wallAndSlab() {
    return {
        {"W1", ElementKind::Wall, {{0, 0, 0}, {5000, 200, 3000}}, ""},
        {"S1", ElementKind::Slab, {{-1000, -1000, 2750}, {6000, 4000, 3000}}, ""},  // overlaps wall top
    };
}

Bar verticalBar(double x, double y, double z0, double z1) {
    Bar b;
    b.id = "B";
    b.dia = 16;
    b.path = {{x, y, z0}, {x, y, z1}};
    return b;
}

}  // namespace

TEST_CASE("PourBuilder: one pour per element by default") {
    PourBuilder pb(wallAndSlab());
    const auto pours = pb.build();
    CHECK(pours.size() == 2);
    CHECK(pb.get("W1").kind == PourKind::Vertical);
    CHECK(pb.get("S1").kind == PourKind::Horizontal);
}

TEST_CASE("PourBuilder: combine merges solids, kind and provenance") {
    PourBuilder pb(wallAndSlab());
    const auto& p = pb.combine({"W1", "S1"}, "P1");
    CHECK(p.solid.pieces().size() == 2);
    CHECK(p.kind == PourKind::Horizontal);
    CHECK(p.sourceElements.size() == 2);
    CHECK(!pb.contains("W1"));
    CHECK_THROWS(pb.combine({"nope"}, "P2"));
}

TEST_CASE("PourBuilder: split with break planes") {
    PourBuilder pb(wallAndSlab());
    pb.split("W1", {Axis::Z, 2750}, "W1-lift", "W1-top");
    pb.split("S1", {Axis::X, 2500}, "S1-A", "S1-B");
    CHECK(pb.contains("W1-lift") && pb.contains("W1-top"));
    CHECK_NEAR(pb.get("S1-A").solid.bounds().max.x, 2500, 1e-9);
    CHECK_THROWS(pb.split("W1-lift", {Axis::Z, 9000}, "x", "y"));  // misses the pour
    CHECK_THROWS(pb.split("S1-A", {Axis::X, 0}, "S1-B", "z"));    // id clash
}

TEST_CASE("PourBuilder: overlaps are reported, earliest pour owns them") {
    PourBuilder pb(wallAndSlab());
    pb.setSequence("W1", 1);
    pb.setSequence("S1", 2);
    const auto issues = pb.overlaps();
    CHECK(issues.size() == 1);
    CHECK(issues[0].message.find("cast with W1") != std::string::npos);
}

TEST_CASE("Hosting: bar is hosted by the earliest pour it is in") {
    PourBuilder pb(wallAndSlab());
    pb.setSequence("W1", 1);
    pb.setSequence("S1", 2);
    const auto pours = pb.build();

    std::vector<Bar> bars{verticalBar(100, 100, 100, 3500)};  // wall bar starter up into slab and above
    bars.push_back(verticalBar(5500, 100, 2800, 2950));       // only in the slab
    hosting::assignHosts(bars, pours);
    CHECK(bars[0].hostPourId == "W1");
    CHECK(bars[0].projection == 0);  // slab overlap with wall belongs to W1; above is no pour
    CHECK(bars[1].hostPourId == "S1");
    CHECK(hosting::checkSequencing(bars, pours).empty());
}

TEST_CASE("Hosting: changing the sequence moves the host") {
    PourBuilder pb(wallAndSlab());
    pb.split("W1", {Axis::Z, 2750}, "W1-lift", "W1-top");
    pb.combine({"S1", "W1-top"}, "S1+head");
    pb.setSequence("S1+head", 1);  // slab first (e.g. wall below is a later infill)
    pb.setSequence("W1-lift", 2);
    std::vector<Bar> bars{verticalBar(100, 100, 2000, 2950)};
    hosting::assignHosts(bars, pb.build());
    CHECK(bars[0].hostPourId == "S1+head");
    CHECK_NEAR(bars[0].projection, 750, 1e-6);
    CHECK(bars[0].projectsInto == "W1-lift");
}

TEST_CASE("Hosting: overriding a host into a later pour is a sequencing error") {
    PourBuilder pb(wallAndSlab());
    pb.setSequence("W1", 1);
    pb.setSequence("S1", 2);
    const auto pours = pb.build();
    std::vector<Bar> bars{verticalBar(100, 100, 100, 2900)};
    bars[0].hostPourId = "S1";
    bars[0].hostOverridden = true;
    hosting::assignHosts(bars, pours);
    CHECK(bars[0].hostPourId == "S1");
    CHECK(hosting::checkSequencing(bars, pours).size() == 1);
}

TEST_CASE("Hosting: bar outside all pours is an error") {
    PourBuilder pb(wallAndSlab());
    const auto pours = pb.build();
    std::vector<Bar> bars{verticalBar(9000, 9000, 0, 1000)};
    hosting::assignHosts(bars, pours);
    CHECK(bars[0].hostPourId.empty());
    CHECK(hosting::checkSequencing(bars, pours).size() == 1);
}

TEST_CASE("PourBuilder: recipe replay equals direct calls") {
    const std::vector<PourOp> recipe{
        SplitOp{"W1", {Axis::Z, 2750}, "W1-lift", "W1-top"},
        CombineOp{{"S1", "W1-top"}, "S1+head", std::nullopt},
        SequenceOp{"W1-lift", 1},
        SequenceOp{"S1+head", 2},
        RenameOp{"S1+head", "Slab with wall head"},
    };
    const auto pours = hosting::buildPours(wallAndSlab(), recipe);
    CHECK(pours.size() == 2);
    CHECK(pours[0].id == "W1-lift");
    CHECK(pours[1].name == "Slab with wall head");
    CHECK(pours[1].kind == PourKind::Horizontal);
    CHECK_THROWS(hosting::buildPours(wallAndSlab(), {SplitOp{"nope", {}, "a", "b"}}));
}

TEST_CASE("Export host: most length wins, member element wins ties") {
    Bar slabBar = verticalBar(4000, 2000, 2800, 2950);
    CHECK(hosting::sourceElementHost(slabBar, wallAndSlab(), {}, "") == "S1");
    Bar inBoth = verticalBar(100, 100, 2800, 2950);  // wall head overlaps slab
    CHECK(hosting::sourceElementHost(inBoth, wallAndSlab(), {}, "W1") == "W1");
    Bar wallBar = verticalBar(100, 100, 100, 2950);
    CHECK(hosting::sourceElementHost(wallBar, wallAndSlab(), {}, "S1") == "W1");  // not a tie
    CHECK(hosting::sourceElementHost(verticalBar(9e3, 9e3, 0, 10), wallAndSlab(), {}, "").empty());
}

TEST_CASE("Export host: follows the host pour's elements") {
    // Wall starter cast with the slab pour: host on the slab even though most length is in the wall.
    Bar starter = verticalBar(100, 100, 1000, 2950);
    CHECK(hosting::sourceElementHost(starter, wallAndSlab(), {"S1"}, "W1") == "S1");
    // Candidate not touched by the bar: fall back to all elements.
    CHECK(hosting::sourceElementHost(verticalBar(100, 100, 100, 500), wallAndSlab(), {"S1"}, "") == "W1");
}
