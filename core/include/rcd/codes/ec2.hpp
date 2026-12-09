#pragma once
#include <cstddef>
#include <vector>
// BS EN 1992-1-1 (EC2) with UK National Annex: detailing rules used by the engine.
// Pure functions, no state. Units: mm, MPa.

namespace rcd::ec2 {

constexpr double kGammaC = 1.5;   // UK NA, persistent
constexpr double kGammaS = 1.15;  // UK NA
constexpr double kAlphaCt = 1.0;  // UK NA for bond (cl. 3.1.6(2))

// Table 3.1: characteristic 5% fractile tensile strength.
double fctk005(int fck);

// cl. 8.4.2: ultimate bond stress.
double fbd(int fck, int dia, bool goodBond);

// cl. 8.4.3: basic required anchorage length for stress sigmaSd.
double lbRqd(int dia, int fck, double sigmaSd, bool goodBond);

struct LapInput {
    int dia = 20;
    int fck = 32;
    int fyk = 500;
    bool goodBond = true;
    double percentLapped = 100;  // % of bars lapped at one section (Table 8.3)
    double sigmaSd = -1;         // design stress; <0 means fyd (conservative)
};

// Fig. 8.2: bond conditions for a horizontal bar `distFromBottom` above the bottom of
// a section of depth h (mm) cast in one lift. Good if h <= 250; for 250 < h <= 600 good
// within 250 mm of the bottom; for h > 600 good unless within 300 mm of the top.
bool goodBond(double distFromBottom, double sectionDepth);

// Table 3.1: mean tensile strength.
double fctm(int fck);

// cl. 9.2.1.1(1): minimum tension reinforcement in beams (mm2).
double beamAsMin(int fck, int fyk, double bt, double d);

// cl. 9.2.2(5): minimum shear reinforcement ratio rho_w,min = 0.08 sqrt(fck) / fyk.
double rhoWMin(int fck, int fyk);

// cl. 9.2.2(6): max longitudinal spacing of links, 0.75 d (alpha = 90 deg).
double beamLinkMaxSpacing(double d);

// cl. 9.3.1.1(3) + UK NA: max bar spacing in slabs. Principal: min(3h, 400);
// secondary: min(3.5h, 450).
double slabMaxSpacing(double h, bool principal);

// cl. 9.6.2(1) UK NA: min vertical reinforcement in walls 0.002 Ac (both faces together).
constexpr double kWallVerticalMinRatio = 0.002;
// cl. 9.6.2(1): max vertical reinforcement 0.04 Ac.
constexpr double kWallVerticalMaxRatio = 0.04;
// cl. 9.6.3(1) UK NA: horizontal >= max(25% of vertical, 0.001 Ac).
double wallHorizontalMin(double asVertical, double ac);
// cl. 9.6.2(3) / 9.6.3(2): max spacing of vertical bars min(3t, 400); horizontal 400.
double wallVerticalMaxSpacing(double t);
constexpr double kWallHorizontalMaxSpacing = 400;

// Table 8.3: alpha6.
double alpha6(double percentLapped);

// cl. 8.7.3: design lap length l0 (alpha1..alpha5 conservatively 1.0).
double lapLength(const LapInput& in);

// cl. 9.5.3 + UK NA: max transverse reinforcement spacing in columns.
double columnLinkMaxSpacing(int minLongDia, double minColumnDim);

// cl. 9.5.2(4): a circular column has at least 4 longitudinal bars.
constexpr int kCircularColumnMinBars = 4;

// cl. 9.5.3(4): spacing factor in lap zones / near beams and slabs.
constexpr double kColumnLinkReductionFactor = 0.6;

// cl. 9.5.3(1): min link diameter.
int columnMinLinkDia(int maxLongDia);

// cl. 9.5.3(6): no compression bar further than 150 mm from a restrained bar.
constexpr double kMaxUnrestrainedDistance = 150;

// cl. 9.5.3(6): which bars along one face need a tie so that none is further than
// kMaxUnrestrainedDistance from a restrained bar. `positions` are the bars' positions along
// the face, ascending; the first and last (corners, inside the link's bends) are restrained.
// Fewest ties: from the corner, each tie goes on the furthest bar that still restrains the
// first bar not yet within reach. Returns the indices to tie, ascending.
std::vector<std::size_t> barsToTie(const std::vector<double>& positions);

// cl. 4.4.1.3(1)P + UK NA: allowance in design for deviation, delta c_dev = 10 mm.
constexpr double kCoverDeviation = 10;

// cl. 4.4.1.2(3) Table 4.2: minimum cover for bond, c_min,b = bar diameter (separated bars).
double minCoverBond(int dia);

// Least cover a fixed bar may have: c_min = c_nom - delta c_dev (cl. 4.4.1.1(2), 4.4.1.3), never
// below c_min,b (Table 4.2) or 10 mm (eq. 4.2).
double minPlacedCover(double nominalCover, int dia);

}  // namespace rcd::ec2
