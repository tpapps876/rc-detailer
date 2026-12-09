#include <algorithm>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"
#include "rcd/detailing/bar_runs.hpp"
#include "rcd/engine.hpp"
#include "rcd/examples/beam_frame.hpp"
#include "rcd/exchange/json_io.hpp"
#include "rcd/hosting/pour_builder.hpp"
#include "test_framework.hpp"

using namespace rcd;

namespace {

std::vector<const Bar*> beamBars(const DetailingRun& run, const std::string& pour, BarRole role, int dia) {
    std::vector<const Bar*> out;
    for (const auto& b : run.bars)
        if (b.memberId == "B1" && b.hostPourId == pour && b.role == role && b.dia == dia) out.push_back(&b);
    return out;
}

std::vector<Pour> twoBays(int seqA, int seqB) {
    return hosting::buildPours({{"S", ElementKind::Slab, {{0, 0, 0}, {10000, 1000, 300}}, ""}},
                               {SplitOp{"S", {Axis::X, 4000}, "A", "B"}, SequenceOp{"A", seqA}, SequenceOp{"B", seqB}});
}

}  // namespace

TEST_CASE("EC2: bond conditions (Fig. 8.2)") {
    CHECK(ec2::goodBond(200, 250));   // shallow: always good
    CHECK(ec2::goodBond(240, 600));   // lower 250 mm of a 600 deep section
    CHECK(!ec2::goodBond(550, 600));  // top bars of a 600 deep beam
    CHECK(ec2::goodBond(600, 1000));  // h > 600: good below the top 300 mm
    CHECK(!ec2::goodBond(800, 1000));
}

TEST_CASE("EC2: beam minimums") {
    // As,min = max(0.26 x 3.02/500, 0.0013) x 300 x 550 = 259 mm2 for C32/40
    CHECK_NEAR(ec2::beamAsMin(32, 500, 300, 550), 259.1, 0.5);
    CHECK_NEAR(ec2::rhoWMin(32, 500), 0.000905, 1e-6);
    CHECK_NEAR(ec2::beamLinkMaxSpacing(550), 412.5, 1e-9);
}

TEST_CASE("BS 8666: shape 21 length") {
    // A + B + C - r - 2d, r = 70 for H20: 500 + 3000 + 500 - 70 - 40
    CHECK_NEAR(bs8666::totalLength(bs8666::uBar(500, 3000, 500), 20), 3890, 1e-9);
}

TEST_CASE("Bar runs: earlier pour projects by the lap") {
    const Vec3 start{100, 500, 50}, dir{1, 0, 0};
    auto segs = detailing::splitAtJoints(start, dir, 9800, twoBays(1, 2), 1000);
    CHECK(segs.size() == 2);
    CHECK_NEAR(segs[0].to, 3900 + 1000, 1e-6);  // joint at x=4000 is 3900 along the run
    CHECK_NEAR(segs[1].from, 3900, 1e-6);
    CHECK(segs[0].atRunStart && !segs[0].atRunEnd && segs[1].atRunEnd);

    segs = detailing::splitAtJoints(start, dir, 9800, twoBays(2, 1), 1000);  // bay B first
    CHECK_NEAR(segs[0].to, 3900, 1e-6);
    CHECK_NEAR(segs[1].from, 2900, 1e-6);
}

TEST_CASE("Bar runs: no joint gives one segment") {
    const auto pours = hosting::buildPours({{"S", ElementKind::Slab, {{0, 0, 0}, {10000, 1000, 300}}, ""}}, {});
    const auto segs = detailing::splitAtJoints({100, 500, 50}, {1, 0, 0}, 9800, pours, 1000);
    CHECK(segs.size() == 1);
    CHECK_NEAR(segs[0].to, 9800, 1e-6);
}

TEST_CASE("Beam: bars lap across the bay joint, bobbed at the ends") {
    const auto run = runDetailing(examples::beamFrame());
    CHECK(std::none_of(run.issues.begin(), run.issues.end(),
                       [](const Issue& i) { return i.severity == Severity::Error; }));
    const auto botA = beamBars(run, "L1-bayA", BarRole::Main, 20);
    const auto botB = beamBars(run, "L1-bayB", BarRole::Main, 20);
    CHECK(botA.size() == 3 && botB.size() == 3);
    // Bay A: from inside C1's links (-200 + 40 cover + 8 link = -152) to joint + lap (3000 + 1050).
    CHECK(botA[0]->shape.code == "11");
    CHECK_NEAR(botA[0]->shape.dims[0], 4200, 1e-9);  // 4202 -> 4200
    CHECK(botA[0]->projectsInto == "L1-bayB");
    CHECK_NEAR(botA[0]->projection, 1050, 1.0);
    // Bay B: from the joint to the far end.
    CHECK_NEAR(botB[0]->shape.dims[0], 3150, 1e-9);  // 3000 to 6152
    // Bob: 600 deep beam, 30 cover, H8 links, H20 bottom / H16 top -> leg 510.
    CHECK_NEAR(botA[0]->shape.dims[1], 510, 1e-9);
}

TEST_CASE("Beam: top bars use poor-bond laps") {
    const auto run = runDetailing(examples::beamFrame());
    CHECK_NEAR(run.members.at("B1").lapLength, 1050, 1e-9);
    const auto topA = beamBars(run, "L1-bayA", BarRole::Main, 16);
    CHECK(topA.size() == 2);
    CHECK_NEAR(topA[0]->projection, 1175, 1.0);  // 1.5 x 4/4 x 434.8 / (0.7 x 3.175) = 1174
}

TEST_CASE("Beam: links stop at column faces and are hosted per bay") {
    const auto run = runDetailing(examples::beamFrame());
    int a = 0, b = 0;
    for (const auto& bar : run.bars) {
        if (bar.memberId != "B1" || bar.role != BarRole::Link) continue;
        const double x = bar.path[0].x;
        CHECK(!(x > -200 && x < 200) && !(x > 5800 && x < 6200));
        (bar.hostPourId == "L1-bayA" ? a : b)++;
    }
    CHECK(a > 0 && b > 0);
}

TEST_CASE("Beam: spacing over 0.75d is reduced and flagged") {
    Model m = examples::beamFrame();
    m.beams[0].design.linkSpacing = 600;
    const auto run = runDetailing(m);
    CHECK(std::any_of(run.issues.begin(), run.issues.end(), [](const Issue& i) {
        return i.memberId == "B1" && i.message.find("0.75d") != std::string::npos;
    }));
}

TEST_CASE("Beam: export host is the beam element, round-trips through JSON") {
    const Model m = examples::beamFrame();
    const auto run = runDetailing(m);
    for (const auto& b : run.bars)
        if (b.memberId == "B1") CHECK(b.sourceElementId == "B1");
    const Model back = exchange::modelFromJson(exchange::modelToJson(m));
    CHECK(back.beams.size() == 1);
    CHECK(back.beams[0].design.bottom.dia == 20);
    CHECK(back.beams[0].design.top.count == 2);
}
