#include "rcd/codes/ec2.hpp"

#include <algorithm>
#include <cmath>

namespace rcd::ec2 {

double fctk005(int fck) {
    const double fctm = fck <= 50 ? 0.30 * std::pow(fck, 2.0 / 3.0)
                                  : 2.12 * std::log(1.0 + (fck + 8.0) / 10.0);
    return 0.7 * fctm;
}

double fbd(int fck, int dia, bool goodBond) {
    // fck capped at C60/75 for bond (cl. 3.1.6 note / 8.4.2)
    const int fckBond = std::min(fck, 60);
    const double fctd = kAlphaCt * fctk005(fckBond) / kGammaC;
    const double eta1 = goodBond ? 1.0 : 0.7;
    const double eta2 = dia <= 32 ? 1.0 : (132.0 - dia) / 100.0;
    return 2.25 * eta1 * eta2 * fctd;
}

double lbRqd(int dia, int fck, double sigmaSd, bool goodBond) {
    return (dia / 4.0) * (sigmaSd / fbd(fck, dia, goodBond));
}

double alpha6(double percentLapped) {
    // Table 8.3, interpolated, bounded 1.0..1.5
    const double a = std::sqrt(std::max(percentLapped, 0.0) / 25.0);
    return std::clamp(a, 1.0, 1.5);
}

double lapLength(const LapInput& in) {
    const double sigma = in.sigmaSd > 0 ? in.sigmaSd : in.fyk / kGammaS;
    const double lb = lbRqd(in.dia, in.fck, sigma, in.goodBond);
    const double a6 = alpha6(in.percentLapped);
    const double l0min = std::max({0.3 * a6 * lb, 15.0 * in.dia, 200.0});
    return std::max(a6 * lb, l0min);
}

double columnLinkMaxSpacing(int minLongDia, double minColumnDim) {
    return std::min({20.0 * minLongDia, minColumnDim, 400.0});
}

int columnMinLinkDia(int maxLongDia) {
    return std::max(6, static_cast<int>(std::ceil(maxLongDia / 4.0)));
}

}  // namespace rcd::ec2
