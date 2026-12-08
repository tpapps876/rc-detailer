#include "rcd/detailing/wall_detailer.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"
#include "rcd/detailing/bar_runs.hpp"
#include "rcd/detailing/slab_detailer.hpp"
#include "rcd/detailing/vertical_runs.hpp"

namespace rcd::detailing {
namespace {

// Wall frame: u along the length, v through the thickness, z up.
struct Frame {
    bool alongX;
    double u0, u1, v0, v1, z0, z1;
    static Frame of(const Box3& b) {
        const bool x = (b.max.x - b.min.x) >= (b.max.y - b.min.y);
        return x ? Frame{true, b.min.x, b.max.x, b.min.y, b.max.y, b.min.z, b.max.z}
                 : Frame{false, b.min.y, b.max.y, b.min.x, b.max.x, b.min.z, b.max.z};
    }
    Vec3 at(double u, double v, double z) const { return alongX ? Vec3{u, v, z} : Vec3{v, u, z}; }
    Vec3 dir() const { return alongX ? Vec3{1, 0, 0} : Vec3{0, 1, 0}; }
    double thickness() const { return v1 - v0; }
};

double area(int dia) { return std::numbers::pi * dia * dia / 4.0; }

}  // namespace

WallDetail detailWall(const WallInput& wall, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st,
                      const std::optional<SlabTopMat>& head) {
    WallDetail out;
    const auto el = std::find_if(elements.begin(), elements.end(),
                                 [&](const ConcreteElement& e) { return e.id == wall.elementId; });
    if (el == elements.end()) {
        out.issues.push_back({Severity::Error, wall.id, "Wall element " + wall.elementId + " not found"});
        return out;
    }
    const Frame f = Frame::of(el->box);
    const auto& d = wall.design;
    const auto& V = d.vertical;
    const auto& H = d.horizontal;
    const double t = f.thickness(), height = f.z1 - f.z0;

    // --- EC2 9.6 checks (per metre run, both faces).
    const double asV = 2 * area(V.dia) * 1000.0 / V.spacing, asH = 2 * area(H.dia) * 1000.0 / H.spacing;
    const double ac = t * 1000.0;
    if (asV < ec2::kWallVerticalMinRatio * ac)
        out.issues.push_back({Severity::Warning, wall.id, "Vertical bars below 0.002 Ac (EC2 9.6.2(1))"});
    if (asV > ec2::kWallVerticalMaxRatio * ac)
        out.issues.push_back({Severity::Error, wall.id, "Vertical bars above 0.04 Ac (EC2 9.6.2(1))"});
    if (asH < ec2::wallHorizontalMin(asV, ac))
        out.issues.push_back({Severity::Warning, wall.id, "Horizontal bars below EC2 9.6.3(1) minimum"});
    if (V.spacing > ec2::wallVerticalMaxSpacing(t))
        out.issues.push_back({Severity::Warning, wall.id, "Vertical bar spacing above min(3t, 400) (EC2 9.6.2(3))"});
    if (H.spacing > ec2::kWallHorizontalMaxSpacing)
        out.issues.push_back({Severity::Warning, wall.id, "Horizontal bar spacing above 400 (EC2 9.6.3(2))"});

    // --- Vertical bars: starters + lifts spliced at support pours (taken at the wall's middle).
    const double um = (f.u0 + f.u1) / 2, vm = (f.v0 + f.v1) / 2;
    const Vec3 mid = f.at(um, vm, f.z0);
    out.lapVertical = bs8666::roundUp(ec2::lapLength({V.dia, d.fck, d.fyk, true, 100.0}), st.lapRounding);
    out.spliceLevels = spliceLevelsAt(mid.x, mid.y, f.z0, f.z1, pours);
    const double vInset = d.cover + H.dia + V.dia / 2.0;  // horizontals are outside
    const double faces[] = {f.v0 + vInset, f.v1 - vInset};
    const auto uPositions = positionsAtSpacing(f.u0 + vInset, f.u1 - vInset, V.spacing);

    const Pour* base = supportPourBelow(mid.x, mid.y, f.z0, pours);
    int k = 0;
    if (base) {
        const double footZ = *base->solid.bottomAt(mid.x, mid.y) + st.foundationBottomCover +
                             st.foundationMatAllowance + V.dia / 2.0;
        const double topZ = f.z0 + out.lapVertical;
        const double foot = std::max(st.starterFootMin, st.starterFootFactor * V.dia);
        for (double v : faces)
            for (double u : uPositions) {
                const double out_ = v < vm ? -1.0 : 1.0;  // foot points away from the wall centre
                Bar bar;
                bar.id = wall.id + "-S-" + std::to_string(++k);
                bar.memberId = wall.id;
                bar.role = BarRole::Starter;
                bar.dia = V.dia;
                bar.path = {f.at(u, v + out_ * (foot - V.dia / 2.0), footZ), f.at(u, v, footZ), f.at(u, v, topZ)};
                bar.shape = bs8666::lBar(topZ - (footZ - V.dia / 2.0), foot);
                out.bars.push_back(std::move(bar));
            }
    } else {
        out.issues.push_back({Severity::Info, wall.id, "No foundation/slab pour below the wall; no starters"});
    }
    // Head: under a flush slab both faces bob towards the side the slab extends. The face
    // away from the slab bobs just under the top mat; the slab-side face one bar lower.
    const bool bobbed = head && std::abs(head->topZ - f.z1) < 1.0;
    double bobDir = 1.0;
    if (bobbed) {
        const double s0 = f.alongX ? head->box.min.y : head->box.min.x;
        const double s1 = f.alongX ? head->box.max.y : head->box.max.x;
        bobDir = (s1 - f.v1) >= (f.v0 - s0) ? 1.0 : -1.0;
    }
    auto headZ = [&](double v) {
        if (!bobbed) return f.z1 - d.cover;
        const double zTopBob = head->topZ - head->depth - V.dia / 2.0;
        const bool awayFromSlab = (v < vm) == (bobDir > 0);
        return awayFromSlab ? zTopBob : zTopBob - V.dia;
    };
    auto bobLeg = [&](double z) {
        const double embed = z - head->soffitZ;
        const bool good = ec2::goodBond(embed, head->topZ - head->soffitZ);
        return bs8666::roundUp(headBobLeg(V.dia, d.fck, d.fyk, embed, good), st.lapRounding);
    };
    if (bobbed)
        out.issues.push_back({Severity::Info, wall.id,
                              "Vertical bars bobbed into " + head->slabId + " under its top mat (EC2 8.4.4)"});

    const auto& lv = out.spliceLevels;
    for (size_t i = 0; i < lv.size(); ++i) {
        const bool last = i + 1 == lv.size();
        k = 0;
        for (double v : faces)
            for (double u : uPositions) {
                const double z0 = lv[i], z1 = last ? headZ(v) : lv[i + 1] + out.lapVertical;
                Bar bar;
                bar.id = wall.id + "-V" + std::to_string(i + 1) + "-" + std::to_string(++k);
                bar.memberId = wall.id;
                bar.role = BarRole::Main;
                bar.dia = V.dia;
                bar.path = {f.at(u, v, z0), f.at(u, v, z1)};
                bar.shape = bs8666::straight(z1 - z0);
                if (last && bobbed) {
                    const double leg = bobLeg(z1);
                    bar.path.push_back(f.at(u, v + bobDir * (leg - V.dia / 2.0), z1));
                    bar.shape = bs8666::lBar(z1 + V.dia / 2.0 - z0, leg);
                }
                out.bars.push_back(std::move(bar));
            }
    }

    // --- Horizontal bars: outer layer on each face, lapped at vertical joints.
    const double hInset = d.cover + H.dia / 2.0;
    const double hFaces[] = {f.v0 + hInset, f.v1 - hInset};
    const double ua = f.u0 + d.cover, ub = f.u1 - d.cover;
    // Horizontals stay below the head bobs, which cross both faces.
    const double zHMax = bobbed ? std::min(headZ(faces[0]), headZ(faces[1])) - (V.dia + H.dia) / 2.0 : f.z1 - d.cover;
    k = 0;
    for (double z = f.z0 + st.firstLinkOffset; z <= zHMax; z += H.spacing) {
        const double lap = bs8666::roundUp(
            ec2::lapLength({H.dia, d.fck, d.fyk, ec2::goodBond(z - f.z0, height), 100.0}), st.lapRounding);
        for (double v : hFaces) {
            const auto segs = splitAtJoints(f.at(ua, v, z), f.dir(), ub - ua, pours, lap);
            for (size_t s = 0; s < segs.size(); ++s) {
                Bar bar;
                bar.id = wall.id + "-H-" + std::to_string(++k);
                bar.memberId = wall.id;
                bar.role = BarRole::Main;
                bar.dia = H.dia;
                bar.path = {f.at(ua + segs[s].from, v, z), f.at(ua + segs[s].to, v, z)};
                bar.shape = bs8666::straight(segs[s].to - segs[s].from);
                out.bars.push_back(std::move(bar));
            }
        }
    }
    return out;
}

}  // namespace rcd::detailing
