#include "rcd/codes/ec2.hpp"

#include <algorithm>
#include <cmath>

namespace rcd::ec2 {

double fctm(int fck) {
    return fck <= 50 ? 0.30 * std::pow(fck, 2.0 / 3.0) : 2.12 * std::log(1.0 + (fck + 8.0) / 10.0);
}

double fctk005(int fck) { return 0.7 * fctm(fck); }

bool goodBond(double distFromBottom, double h) {
    if (h <= 250) return true;
    if (h <= 600) return distFromBottom <= 250;
    return distFromBottom <= h - 300;
}

double beamAsMin(int fck, int fyk, double bt, double d) {
    return std::max(0.26 * fctm(fck) / fyk * bt * d, 0.0013 * bt * d);
}

double rhoWMin(int fck, int fyk) { return 0.08 * std::sqrt(static_cast<double>(fck)) / fyk; }

double beamLinkMaxSpacing(double d) { return 0.75 * d; }

double slabMaxSpacing(double h, bool principal) {
    return principal ? std::min(3.0 * h, 400.0) : std::min(3.5 * h, 450.0);
}

double wallHorizontalMin(double asVertical, double ac) { return std::max(0.25 * asVertical, 0.001 * ac); }

double wallVerticalMaxSpacing(double t) { return std::min(3.0 * t, 400.0); }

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

double minCoverBond(int dia) { return dia; }

double minPlacedCover(double nominalCover, int dia) {
    return std::max({nominalCover - kCoverDeviation, minCoverBond(dia), 10.0});
}

std::vector<std::size_t> barsToTie(const std::vector<double>& positions) {
    std::vector<std::size_t> tied;
    if (positions.size() < 3) return tied;
    const double reach = kMaxUnrestrainedDistance + 1e-6;
    const double endReach = positions.back() - reach;
    double covered = positions.front() + reach;  // the first corner restrains up to here
    for (std::size_t i = 1; i + 1 < positions.size(); ++i) {
        if (positions[i] <= covered || positions[i] >= endReach) continue;
        // Bar i is out of reach: tie the furthest bar within reach of it.
        std::size_t j = i;
        while (j + 2 < positions.size() && positions[j + 1] <= positions[i] + reach) ++j;
        tied.push_back(j);
        covered = positions[j] + reach;
    }
    return tied;
}

}  // namespace rcd::ec2
