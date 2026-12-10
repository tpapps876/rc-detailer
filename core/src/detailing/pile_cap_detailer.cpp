#include "rcd/detailing/pile_cap_detailer.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>

#include "rcd/codes/bs8666.hpp"
#include "rcd/codes/ec2.hpp"
#include "rcd/detailing/slab_detailer.hpp"

namespace rcd::detailing {
namespace {

std::string mm(double v) { return std::to_string(std::lround(v)); }

// Top of the U-bar legs and the top mat levels.
struct CapLevels {
    double zB1, zB2, zT1, zT2, zLegTop;
};

CapLevels levels(const PileCapDesign& d, const Box3& b) {
    const double c = d.cover, d1 = d.bottom.dia, t = d.top.dia;
    CapLevels l{};
    l.zB1 = b.min.z + c + d1 / 2.0;
    l.zB2 = l.zB1 + d1;
    const bool top = d.top.spacing > 0;
    l.zT1 = b.max.z - c - t / 2.0;
    l.zT2 = l.zT1 - t;
    l.zLegTop = (top ? l.zT2 - t / 2.0 : b.max.z - c) - d1 / 2.0;
    return l;
}

}  // namespace

double capFreeTop(const PileCapDesign& d, const Box3& body) {
    const auto l = levels(d, body);
    return d.top.spacing > 0 ? l.zT2 - d.top.dia / 2.0 : body.max.z - d.cover;
}

FoundationDetail detailPileCap(const PileCapInput& cap, const Box3& b, const DetailingStandard& st) {
    (void)st;
    FoundationDetail out;
    const auto& d = cap.design;
    const double c = d.cover;
    const int d1 = d.bottom.dia;
    const auto lv = levels(d, b);
    if (lv.zLegTop <= lv.zB2 + d1) {
        out.issues.push_back({Severity::Error, cap.id, "Pile cap too shallow for its cover and mats"});
        return out;
    }
    int k = 0;
    auto add = [&](const std::string& tag, BarRole role, int dia, std::vector<Vec3> path, BarShape shape) {
        Bar bar;
        bar.id = cap.id + "-" + tag + "-" + std::to_string(++k);
        bar.memberId = cap.id;
        bar.role = role;
        bar.dia = dia;
        bar.path = std::move(path);
        bar.shape = std::move(shape);
        out.bars.push_back(std::move(bar));
    };

    // Bottom mat: U-bars, B1 along X (legs at the X faces), B2 along Y inside B1's legs.
    if (d.bottom.spacing > 0) {
        const double leg = lv.zLegTop - lv.zB1 + d1;  // outside dimension, bar bottom to leg top
        const double xa = b.min.x + c + d1 / 2.0, xb = b.max.x - c - d1 / 2.0;
        for (double y : positionsAtSpacing(b.min.y + c + 1.5 * d1, b.max.y - c - 1.5 * d1, d.bottom.spacing))
            add("B1", BarRole::Main, d1, {{xa, y, lv.zLegTop}, {xa, y, lv.zB1}, {xb, y, lv.zB1}, {xb, y, lv.zLegTop}},
                bs8666::uBar(leg, xb - xa + d1, leg));
        const double ya = b.min.y + c + d1 / 2.0, yb = b.max.y - c - d1 / 2.0;
        const double leg2 = lv.zLegTop - lv.zB2 + d1;
        for (double x : positionsAtSpacing(b.min.x + c + 1.5 * d1, b.max.x - c - 1.5 * d1, d.bottom.spacing))
            add("B2", BarRole::Main, d1, {{x, ya, lv.zLegTop}, {x, ya, lv.zB2}, {x, yb, lv.zB2}, {x, yb, lv.zLegTop}},
                bs8666::uBar(leg2, yb - ya + d1, leg2));
    }
    // Top mat: straight, cover to cover.
    if (d.top.spacing > 0) {
        const int t = d.top.dia;
        const double xa = b.min.x + c, xb = b.max.x - c, ya = b.min.y + c, yb = b.max.y - c;
        for (double y : positionsAtSpacing(ya + t / 2.0, yb - t / 2.0, d.top.spacing))
            add("T1", BarRole::Main, t, {{xa, y, lv.zT1}, {xb, y, lv.zT1}}, bs8666::straight(xb - xa));
        for (double x : positionsAtSpacing(xa + t / 2.0, xb - t / 2.0, d.top.spacing))
            add("T2", BarRole::Main, t, {{x, ya, lv.zT2}, {x, yb, lv.zT2}}, bs8666::straight(yb - ya));
    }
    // Sides: two horizontal U-bars per level inside the bottom mat's legs, legs the full length.
    if (d.sides.spacing > 0) {
        const int s = d.sides.dia;
        const double in = c + d1 + s / 2.0;
        const double xa = b.min.x + in, xb = b.max.x - in, ya = b.min.y + in, yb = b.max.y - in;
        const double z0 = lv.zB2 + d1 / 2.0 + s / 2.0 + d.sides.spacing;
        const double z1 = lv.zLegTop - s - s / 2.0;
        if (z1 >= z0)
            for (double z : positionsAtSpacing(z0, z1, d.sides.spacing)) {
                const double legX = xb - xa + s;
                add("S", BarRole::Main, s, {{xb, ya, z}, {xa, ya, z}, {xa, yb, z}, {xb, yb, z}},
                    bs8666::uBar(legX, yb - ya + s, legX));
                const double z2 = z + s;
                add("S", BarRole::Main, s, {{xa, ya, z2}, {xb, ya, z2}, {xb, yb, z2}, {xa, yb, z2}},
                    bs8666::uBar(legX, yb - ya + s, legX));
            }
    }
    out.issues.push_back({Severity::Info, cap.id,
                          "Pile cap: bottom U-bars H" + std::to_string(d1) + "@" + mm(d.bottom.spacing) +
                              " both ways, cover " + mm(c)});
    return out;
}

FoundationDetail detailPile(const PileInput& pile, const Box3& body, const std::optional<CapOver>& cap,
                            const DetailingStandard& st) {
    FoundationDetail out;
    const auto& d = pile.design;
    const double cx = (body.min.x + body.max.x) / 2, cy = (body.min.y + body.max.y) / 2;
    const double dia = std::min(body.max.x - body.min.x, body.max.y - body.min.y);
    const double r = dia / 2 - d.cover - d.barDia / 2.0;
    if (r <= 0 || d.barCount < 1) {
        out.issues.push_back({Severity::Error, pile.id, "Pile too small for its cover and bars"});
        return out;
    }
    const double head = body.max.z;
    const double fyd = d.fyk / 1.15;
    const double wanted =
        d.projection > 0 ? d.projection : bs8666::roundUp(ec2::lbRqd(d.barDia, d.fck, fyd, true), st.lapRounding);
    double top = head + wanted;
    if (cap) {
        const double free = capFreeTop(cap->design, cap->body) - d.barDia / 2.0;
        if (top > free) {
            top = free;
            out.issues.push_back({Severity::Warning, pile.id,
                                  "Pile projection " + mm(top - head) + " mm fits in the cap, less than the " +
                                      mm(wanted) + " mm anchorage: bob the bars or deepen the cap"});
        }
    }
    out.projection = top - head;
    const double lap = bs8666::roundUp(ec2::lapLength({d.barDia, d.fck, d.fyk, true, 100.0}), st.lapRounding);
    const double bottom = std::max(body.min.z + d.cover, head - lap);  // laps with the pile's own cage
    for (int i = 0; i < d.barCount; ++i) {
        const double a = 2 * std::numbers::pi * i / d.barCount;
        const double x = cx + r * std::cos(a), y = cy + r * std::sin(a);
        Bar bar;
        bar.id = pile.id + "-PB-" + std::to_string(i + 1);
        bar.memberId = pile.id;
        bar.role = BarRole::Starter;
        bar.dia = d.barDia;
        bar.path = {{x, y, bottom}, {x, y, top}};
        bar.shape = bs8666::straight(top - bottom);
        out.bars.push_back(std::move(bar));
    }
    out.issues.push_back({Severity::Info, pile.id,
                          std::to_string(d.barCount) + "H" + std::to_string(d.barDia) + " projection bars, " +
                              mm(out.projection) + " mm into the cap, lapped " + mm(head - bottom) +
                              " mm with the pile cage"});
    return out;
}

}  // namespace rcd::detailing
