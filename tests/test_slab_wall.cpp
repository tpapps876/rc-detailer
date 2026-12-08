#include <algorithm>

#include "rcd/codes/ec2.hpp"
#include "rcd/detailing/slab_detailer.hpp"
#include "rcd/engine.hpp"
#include "rcd/examples/wall_slab.hpp"
#include "rcd/exchange/json_io.hpp"
#include "test_framework.hpp"

using namespace rcd;

namespace {

int count(const DetailingRun& run, const std::string& member, const std::string& pour, BarRole role, int dia,
          const std::string& idPart = "") {
    return static_cast<int>(std::count_if(run.bars.begin(), run.bars.end(), [&](const Bar& b) {
        return b.memberId == member && b.hostPourId == pour && b.role == role && b.dia == dia &&
               b.id.find(idPart) != std::string::npos;
    }));
}

const Bar* first(const DetailingRun& run, const std::string& idPart, const std::string& pour) {
    for (const auto& b : run.bars)
        if (b.id.find(idPart) != std::string::npos && b.hostPourId == pour) return &b;
    return nullptr;
}

bool hasIssue(const DetailingRun& run, const std::string& member, const std::string& text) {
    return std::any_of(run.issues.begin(), run.issues.end(), [&](const Issue& i) {
        return i.memberId == member && i.message.find(text) != std::string::npos;
    });
}

}  // namespace

TEST_CASE("EC2: slab and wall rules") {
    CHECK_NEAR(ec2::slabMaxSpacing(250, true), 400, 1e-9);
    CHECK_NEAR(ec2::slabMaxSpacing(100, true), 300, 1e-9);
    CHECK_NEAR(ec2::slabMaxSpacing(100, false), 350, 1e-9);
    CHECK_NEAR(ec2::wallVerticalMaxSpacing(100), 300, 1e-9);
    CHECK_NEAR(ec2::wallHorizontalMin(2000, 200000), 500, 1e-9);  // 25% of vertical governs
    CHECK_NEAR(ec2::wallHorizontalMin(400, 200000), 200, 1e-9);   // 0.001 Ac governs
}

TEST_CASE("Spacing: positions are even and never further apart than asked") {
    const auto p = detailing::positionsAtSpacing(0, 1000, 300);
    CHECK(p.size() == 5);  // 4 gaps of 250
    CHECK_NEAR(p[1] - p[0], 250, 1e-9);
    CHECK(detailing::positionsAtSpacing(0, 1000, 250).size() == 5);
}

TEST_CASE("Slab: B1 laps across the bay joint, B2 stays in its bay") {
    const auto run = runDetailing(examples::wallSlab());
    // B1 (H12 along X): 22 bars across 4038 mm at <= 200, split at the bay joint.
    CHECK(count(run, "S1", "L1-bayA", BarRole::Main, 12, "-B1-") == 22);
    CHECK(count(run, "S1", "L1-bayB", BarRole::Main, 12, "-B1-") == 22);
    const Bar* b1 = first(run, "-B1-", "L1-bayA");
    CHECK(b1 && b1->projectsInto == "L1-bayB");
    // H12 bottom, good bond: 1.5 x (12/4)(434.8/3.175) = 616 -> 625.
    CHECK(b1 && std::abs(b1->projection - 625) < 1.0);
    CHECK(b1 && b1->shape.dims[0] == 3600);  // x = -475 .. 2500 + 625
    // B2 runs along Y, parallel to the joint: one piece each, in the bay that owns it.
    const Bar* b2 = first(run, "-B2-", "L1-bayA");
    CHECK(b2 && b2->projection == 0 && b2->shape.dims[0] == 4050);
}

TEST_CASE("Slab: spacing check") {
    Model m = examples::wallSlab();
    m.slabs[0].design.b1.spacing = 500;
    CHECK(hasIssue(runDetailing(m), "S1", "B1 spacing 500 exceeds 400"));
}

TEST_CASE("Wall: starters in the footing, one lift, head bars lap across the slab bay joint") {
    const auto run = runDetailing(examples::wallSlab());
    CHECK(std::none_of(run.issues.begin(), run.issues.end(),
                       [](const Issue& i) { return i.severity != Severity::Info; }));
    // 31 positions along 5908 mm at <= 200, two faces.
    CHECK(count(run, "W1", "F1", BarRole::Starter, 12) == 62);
    CHECK(count(run, "W1", "W1-lift", BarRole::Main, 12) == 62);
    CHECK(run.members.at("W1").spliceLevels.size() == 1);  // slab top is the wall top: no splice
    // Horizontal rows at 50..2650 are in the lift; the row at 2850 is in the slab bays.
    CHECK(count(run, "W1", "W1-lift", BarRole::Main, 10) == 28);
    const Bar* head = first(run, "-H-", "L1-bayA");
    CHECK(head && head->projectsInto == "L1-bayB");
    CHECK(head && std::abs(head->projection - 750) < 1.0);  // poor bond near the top: 734 -> 750
}

TEST_CASE("Wall: minimum vertical steel check") {
    Model m = examples::wallSlab();
    m.walls[0].design.vertical = {8, 400};
    const auto run = runDetailing(m);
    CHECK(hasIssue(run, "W1", "0.002 Ac"));
    CHECK(hasIssue(run, "W1", "min(3t, 400)") == false);  // 400 <= min(600, 400)
}

TEST_CASE("Slab and wall: round-trip through model JSON, export host is own element") {
    const Model m = examples::wallSlab();
    const Model back = exchange::modelFromJson(exchange::modelToJson(m));
    CHECK(back.slabs.size() == 1 && back.walls.size() == 1);
    CHECK(back.slabs[0].design.b2.dia == 10);
    CHECK(back.walls[0].design.vertical.spacing == 200);
    const auto run = runDetailing(m);
    for (const auto& b : run.bars)
        if (b.memberId == "S1") CHECK(b.sourceElementId == "S1");
}
