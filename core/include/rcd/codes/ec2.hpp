#pragma once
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

// Table 8.3: alpha6.
double alpha6(double percentLapped);

// cl. 8.7.3: design lap length l0 (alpha1..alpha5 conservatively 1.0).
double lapLength(const LapInput& in);

// cl. 9.5.3 + UK NA: max transverse reinforcement spacing in columns.
double columnLinkMaxSpacing(int minLongDia, double minColumnDim);

// cl. 9.5.3(4): spacing factor in lap zones / near beams and slabs.
constexpr double kColumnLinkReductionFactor = 0.6;

// cl. 9.5.3(1): min link diameter.
int columnMinLinkDia(int maxLongDia);

// cl. 9.5.3(6): no compression bar further than 150 mm from a restrained bar.
constexpr double kMaxUnrestrainedDistance = 150;

}  // namespace rcd::ec2
