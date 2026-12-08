#include <algorithm>
#include <cmath>

#include "rcd/codes/bs8666.hpp"
#include "rcd/detailing/column_detailer.hpp"
#include "rcd/detailing/junctions.hpp"
#include "rcd/engine.hpp"
#include "rcd/examples/beam_frame.hpp"
#include "rcd/examples/wall_slab.hpp"
#include "rcd/exchange/json_io.hpp"
#include "test_framework.hpp"

using namespace rcd;

namespace {

// Beam frame with a designed slab: T1/T2 H12 at 25 cover, so the top mat is 49 deep.
Model beamFrameWithSlab() {
    Model m = examples::beamFrame();
    SlabInput s;
    s.id = s.elementId = "S1";
    m.slabs.push_back(s);
    return m;
}

std::vector<const Bar*> barsWith(const DetailingRun& run, const std::string& idPart) {
    std::vector<const Bar*> out;
    for (const auto& b : run.bars)
        if (b.id.find(idPart) != std::string::npos) out.push_back(&b);
    return out;
}

bool hasIssue(const DetailingRun& run, const std::string& member, const std::string& text) {
    return std::any_of(run.issues.begin(), run.issues.end(), [&](const Issue& i) {
        return i.memberId == member && i.message.find(text) != std::string::npos;
    });
}

}  // namespace

TEST_CASE("Junctions: slab top mat depth and lookup") {
    SlabDesign d;  // cover 25, T1/T2 H12
    CHECK_NEAR(detailing::topMatDepth(d), 49, 1e-9);
    d.t2.spacing = 0;  // no T2 layer
    CHECK_NEAR(detailing::topMatDepth(d), 37, 1e-9);

    const Model m = beamFrameWithSlab();
    const auto over = detailing::slabTopMatAt(0, 0, 3000, m.slabs, m.elements);
    CHECK(over && over->slabId == "S1" && std::abs(over->soffitZ - 2750) < 1e-9);
    CHECK(!detailing::slabTopMatAt(0, 0, 2900, m.slabs, m.elements));   // not flush
    CHECK(!detailing::slabTopMatAt(9000, 0, 3000, m.slabs, m.elements));  // outside in plan
}

TEST_CASE("Junctions: slab free edges") {
    const Model m = examples::wallSlab();
    const auto& slab = m.elements[2];
    const auto free = detailing::freeEdges(slab, m.elements);
    CHECK(free.size() == 3);  // the Y-min edge sits on wall W1
    CHECK(std::none_of(free.begin(), free.end(),
                       [](const detailing::FreeEdge& e) { return e.normal == Axis::Y && !e.atMax; }));
}

TEST_CASE("Junctions: beam top bars and links drop below the slab top mat") {
    const auto run = runDetailing(beamFrameWithSlab());
    // Top cover 49 (slab mat) instead of 30: H16 top bars at 3000 - 49 - 8 - 8 = 2935.
    const auto tops = barsWith(run, "B1-T");
    CHECK(!tops.empty());
    for (const auto* b : tops) CHECK_NEAR(b->path[1].z, 2935, 1e-9);
    // Link: A = 300 - 2x30 = 240, B = 600 - 30 - 49 = 521 -> 520.
    const auto links = barsWith(run, "B1-K-");
    CHECK(!links.empty());
    CHECK_NEAR(links[0]->shape.dims[0], 240, 1e-9);
    CHECK_NEAR(links[0]->shape.dims[1], 520, 1e-9);
    CHECK(hasIssue(run, "B1", "dropped below the S1 top mat"));
}

TEST_CASE("EC2 8.4.4: column head bob leg") {
    // H16, C32: lb,rqd = 16/4 x 434.8/3.175 = 547.8; x0.7 = 383.4; less 193 embedded = 190.4.
    CHECK_NEAR(detailing::headBobLeg(16, 32, 500, 193, true), 190.4, 0.2);
    // Deep embedment: the minimum leg r + d + 5d = 32 + 16 + 80 = 128 governs.
    CHECK_NEAR(detailing::headBobLeg(16, 32, 500, 400, true), 128, 1e-9);
}

TEST_CASE("Junctions: column top bars bob into the slab under its top mat") {
    const auto run = runDetailing(beamFrameWithSlab());
    const auto top = barsWith(run, "C1-L1-");
    CHECK(top.size() == 4);
    for (const auto* b : top) {
        CHECK(b->shape.code == "11");
        CHECK_NEAR(b->shape.dims[1], 200, 1e-9);           // 190.4 rounded up to 25
        CHECK_NEAR(b->path.back().z, 3000 - 49 - 8, 1e-9);  // under the slab top mat
        CHECK(std::abs(b->path.back().x) < std::abs(b->path[1].x));  // bob points inwards
    }
    CHECK(hasIssue(run, "C1", "Top bars bobbed 200 into S1"));
    // Without a slab design the column keeps straight bars to cover.
    const auto plain = runDetailing(examples::beamFrame());
    CHECK(barsWith(plain, "C1-L1-")[0]->shape.code == "00");
}

TEST_CASE("EC2 9.3.1.4: free-edge U-bars") {
    const auto run = runDetailing(examples::wallSlab());
    const auto xmin = barsWith(run, "S1-U-Xmin-");
    // B1 positions across 4028 mm at 200 max -> 22 bars, a U-bar between each pair.
    CHECK(xmin.size() == 21);
    CHECK(xmin[0]->shape.code == "21");
    CHECK_NEAR(xmin[0]->shape.dims[0], 500, 1e-9);  // leg 2h
    CHECK_NEAR(xmin[0]->shape.dims[1], 200, 1e-9);  // 2970 - 2781 + 12 = 201 -> 200
    CHECK_NEAR(bs8666::totalLength(xmin[0]->shape, 12), 1152, 1e-9);
    CHECK(barsWith(run, "S1-U-Ymin-").empty());  // on the wall
    CHECK(barsWith(run, "S1-U-Ymax-").size() == 35);

    Model off = examples::wallSlab();
    off.slabs[0].design.freeEdgeUBars = false;
    CHECK(barsWith(runDetailing(off), "S1-U-").empty());
    const Model back = exchange::modelFromJson(exchange::modelToJson(off));
    CHECK(!back.slabs[0].design.freeEdgeUBars);
}
