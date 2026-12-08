#include "rcd/detailing/slab_detailer.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"
#include "rcd/detailing/bar_runs.hpp"

namespace rcd::detailing {

std::vector<double> positionsAtSpacing(double a, double b, double spacing) {
    if (b <= a || spacing <= 0) return {(a + b) / 2};
    const int gaps = static_cast<int>(std::ceil((b - a) / spacing - 1e-9));
    std::vector<double> out;
    for (int i = 0; i <= gaps; ++i) out.push_back(a + (b - a) * i / std::max(gaps, 1));
    return out;
}

namespace {

struct Layer {
    const char* name;
    BarMat mat;
    bool alongX;
    double z;
    bool principal;
};

double areaPerMetre(const BarMat& m) { return std::numbers::pi * m.dia * m.dia / 4.0 * 1000.0 / m.spacing; }

}  // namespace

SlabDetail detailSlab(const SlabInput& slab, const std::vector<ConcreteElement>& elements,
                      const std::vector<Pour>& pours, const DetailingStandard& st) {
    SlabDetail out;
    const auto el = std::find_if(elements.begin(), elements.end(),
                                 [&](const ConcreteElement& e) { return e.id == slab.elementId; });
    if (el == elements.end()) {
        out.issues.push_back({Severity::Error, slab.id, "Slab element " + slab.elementId + " not found"});
        return out;
    }
    const auto& d = slab.design;
    const Box3& box = el->box;
    const double h = box.max.z - box.min.z;
    const double zB1 = box.min.z + d.coverBottom + d.b1.dia / 2.0;
    const double zB2 = box.min.z + d.coverBottom + d.b1.dia + d.b2.dia / 2.0;
    const double zT1 = box.max.z - d.coverTop - d.t1.dia / 2.0;
    const double zT2 = box.max.z - d.coverTop - d.t1.dia - d.t2.dia / 2.0;
    const Layer layers[] = {{"B1", d.b1, true, zB1, true},
                            {"B2", d.b2, false, zB2, false},
                            {"T1", d.t1, true, zT1, true},
                            {"T2", d.t2, false, zT2, false}};
    const double side = d.coverBottom;

    for (const auto& L : layers) {
        if (L.mat.spacing <= 0) continue;
        const double sMax = ec2::slabMaxSpacing(h, L.principal);
        if (L.mat.spacing > sMax)
            out.issues.push_back({Severity::Warning, slab.id,
                                  std::string(L.name) + " spacing " + std::to_string(static_cast<int>(L.mat.spacing)) +
                                      " exceeds " + std::to_string(static_cast<int>(sMax)) + " (EC2 9.3.1.1(3))"});
        const double lap = bs8666::roundUp(
            ec2::lapLength({L.mat.dia, d.fck, d.fyk, ec2::goodBond(L.z - box.min.z, h), 100.0}), st.lapRounding);

        const double u0 = (L.alongX ? box.min.x : box.min.y) + side, u1 = (L.alongX ? box.max.x : box.max.y) - side;
        const double v0 = (L.alongX ? box.min.y : box.min.x) + side + L.mat.dia / 2.0;
        const double v1 = (L.alongX ? box.max.y : box.max.x) - side - L.mat.dia / 2.0;
        auto at = [&](double u, double v) { return L.alongX ? Vec3{u, v, L.z} : Vec3{v, u, L.z}; };
        const Vec3 dir = L.alongX ? Vec3{1, 0, 0} : Vec3{0, 1, 0};

        int k = 0;
        for (double v : positionsAtSpacing(v0, v1, L.mat.spacing)) {
            const auto segs = splitAtJoints(at(u0, v), dir, u1 - u0, pours, lap);
            for (size_t s = 0; s < segs.size(); ++s) {
                Bar bar;
                bar.id = slab.id + "-" + L.name + "-" + std::to_string(s + 1) + "-" + std::to_string(++k);
                bar.memberId = slab.id;
                bar.role = BarRole::Main;
                bar.dia = L.mat.dia;
                bar.path = {at(u0 + segs[s].from, v), at(u0 + segs[s].to, v)};
                bar.shape = bs8666::straight(segs[s].to - segs[s].from);
                out.bars.push_back(std::move(bar));
            }
        }
    }

    // EC2 9.3.1.1(1): minimum tension steel per metre in the principal bottom layer.
    const double dEff = h - d.coverBottom - d.b1.dia / 2.0;
    if (d.b1.spacing > 0 && areaPerMetre(d.b1) < ec2::beamAsMin(d.fck, d.fyk, 1000, dEff))
        out.issues.push_back({Severity::Warning, slab.id, "B1 below As,min (EC2 9.3.1.1(1))"});
    return out;
}

}  // namespace rcd::detailing
