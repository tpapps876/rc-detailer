#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"
#include "test_framework.hpp"

using namespace rcd;

TEST_CASE("EC2: fctk,0.05 and fbd for C32/40") {
    CHECK_NEAR(ec2::fctk005(32), 2.117, 0.002);
    CHECK_NEAR(ec2::fbd(32, 20, true), 3.175, 0.002);
    CHECK_NEAR(ec2::fbd(32, 20, false), 0.7 * 3.175, 0.002);
    CHECK_NEAR(ec2::fbd(32, 40, true), 0.92 * 3.175, 0.003);  // eta2 for 40 mm bars
}

TEST_CASE("EC2: lap length H20 C32/40, 100% lapped") {
    // lb,rqd = (20/4)(434.8/3.175) = 684.7; l0 = 1.5 x 684.7 = 1027
    CHECK_NEAR(ec2::lapLength({20, 32, 500, true, 100.0}), 1027.0, 1.0);
    // alpha6 = 1.0 below 25% lapped -> l0 = lb,rqd
    CHECK_NEAR(ec2::lapLength({20, 32, 500, true, 25.0}), 684.7, 1.0);
}

TEST_CASE("EC2: lap length minimum governs for low stress") {
    ec2::LapInput in{12, 32, 500, true, 100.0, 50.0};
    CHECK_NEAR(ec2::lapLength(in), 200.0, 1e-9);  // max(15d=180, 200)
}

TEST_CASE("EC2: column link rules") {
    CHECK_NEAR(ec2::columnLinkMaxSpacing(20, 400), 400, 1e-9);
    CHECK_NEAR(ec2::columnLinkMaxSpacing(16, 400), 320, 1e-9);
    CHECK_NEAR(ec2::columnLinkMaxSpacing(25, 300), 300, 1e-9);
    CHECK(ec2::columnMinLinkDia(20) == 6);
    CHECK(ec2::columnMinLinkDia(32) == 8);
}

TEST_CASE("BS 8666: shape lengths") {
    CHECK_NEAR(bs8666::totalLength(bs8666::straight(4050), 20), 4050, 1e-9);
    // 11: A + B - 0.5r - d, r = 70 for H20
    CHECK_NEAR(bs8666::totalLength(bs8666::lBar(1000, 300), 20), 1245, 1e-9);
    // 51: 2(A+B+C) - 2.5r - 5d, r = 16, C = max(10d, 70) = 80 for H8
    CHECK_NEAR(bs8666::totalLength(bs8666::closedLink(320, 320, 8), 8), 1360, 1e-9);
    // 99 (other, with a sketch): A is the developed length.
    CHECK_NEAR(bs8666::totalLength(bs8666::otherShape(921.7), 12), 920, 1e-9);
    CHECK_THROWS(bs8666::totalLength({"98", {}}, 10));
}

TEST_CASE("BS 8666: rounding") {
    CHECK_NEAR(bs8666::roundDim(1027), 1025, 1e-9);
    CHECK_NEAR(bs8666::roundUp(1027, 25), 1050, 1e-9);
    CHECK_NEAR(bs8666::roundUp(1050, 25), 1050, 1e-9);
}
