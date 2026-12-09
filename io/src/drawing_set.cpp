#include "rcd/io/drawing_set.hpp"

#include <algorithm>
#include <cmath>
#include <ostream>
#include <regex>
#include <set>
#include <sstream>

#include "rcd/io/pour_view_svg.hpp"
#include "rcd/io/svg_elevation.hpp"

namespace rcd::io {
namespace {

constexpr std::pair<const char*, ViewKind> kKinds[] = {{"PourView", ViewKind::PourView},
                                                        {"ColumnElevation", ViewKind::ColumnElevation},
                                                        {"BeamElevation", ViewKind::BeamElevation},
                                                        {"WallElevation", ViewKind::WallElevation},
                                                        {"Section", ViewKind::Section},
                                                        {"SlabPlan", ViewKind::SlabPlan}};

template <typename Members>
bool hasMember(const Members& members, const std::string& id) {
    return std::any_of(members.begin(), members.end(), [&](const auto& m) { return m.id == id; });
}

const Column* columnOf(const Model& model, const std::string& id) {
    for (const auto& c : model.columns)
        if (c.column.id == id) return &c.column;
    return nullptr;
}

const Box3* elementBox(const DetailingRun& run, const std::string& elementId) {
    for (const auto& e : run.elements)
        if (e.id == elementId) return &e.box;
    return nullptr;
}

// Element box of a beam / wall / slab member (nullptr if not one, or its element is missing).
template <typename Members>
const Box3* memberBox(const Members& members, const DetailingRun& run, const std::string& id) {
    for (const auto& m : members)
        if (m.id == id) return elementBox(run, m.elementId);
    return nullptr;
}

const ConcreteElement* slabElement(const DetailingRun& run, const Model& model, const std::string& slabId) {
    for (const auto& s : model.slabs)
        if (s.id == slabId)
            for (const auto& e : run.elements)
                if (e.id == s.elementId) return &e;
    return nullptr;
}

// The sloped soffit of a slab element (a cut facing down that is not horizontal), if any.
std::optional<Plane> slopedSoffit(const ConcreteElement& e) {
    for (const auto& piece : e.shape.pieces())
        for (const auto& c : piece.cuts())
            if (c.normal.z < -1e-9 && c.normal.z > -1 + 1e-12) return c;
    return std::nullopt;
}

bool alongX(const Box3& b) { return (b.max.x - b.min.x) >= (b.max.y - b.min.y); }

std::string formatMm(double v) { return std::to_string(std::lround(v)); }

bool hasPour(const DetailingRun& run, const std::string& id) {
    return std::any_of(run.pours.begin(), run.pours.end(), [&](const Pour& p) { return p.id == id; });
}

bool drawable(const ViewDef& v, const DetailingRun& run, const Model& model) {
    switch (v.kind) {
        case ViewKind::PourView: return hasPour(run, v.target);
        case ViewKind::ColumnElevation: return columnOf(model, v.target) != nullptr;
        case ViewKind::BeamElevation: return hasMember(model.beams, v.target);
        case ViewKind::WallElevation: return hasMember(model.walls, v.target);
        case ViewKind::Section:
        case ViewKind::SlabPlan: return sectionCut(v, run, model).has_value();
    }
    return false;
}

const char* targetNoun(ViewKind k) {
    switch (k) {
        case ViewKind::PourView: return "pour";
        case ViewKind::ColumnElevation: return "column";
        case ViewKind::BeamElevation: return "beam";
        case ViewKind::WallElevation: return "wall";
        case ViewKind::Section: return "column, beam or wall";
        case ViewKind::SlabPlan: return "slab";
    }
    return "target";
}

// Width and height of an SVG written by this library (root attributes width='..' height='..').
std::pair<double, double> svgSize(const std::string& svg) {
    static const std::regex re("<svg[^>]*width='([0-9.]+)'[^>]*height='([0-9.]+)'");
    std::smatch m;
    if (!std::regex_search(svg, m, re)) return {0, 0};
    return {std::stod(m[1]), std::stod(m[2])};
}

std::string escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else out += c;
    }
    return out;
}

}  // namespace

const char* toString(SlabMat m) { return m == SlabMat::Top ? "Top" : "Bottom"; }

std::optional<SlabMat> parseSlabMat(const std::string& s) {
    if (s == "Bottom") return SlabMat::Bottom;
    if (s == "Top") return SlabMat::Top;
    return std::nullopt;
}

const char* toString(WallFace f) { return f == WallFace::Far ? "Far" : "Near"; }

std::optional<WallFace> parseWallFace(const std::string& s) {
    if (s == "Near") return WallFace::Near;
    if (s == "Far") return WallFace::Far;
    return std::nullopt;
}

std::optional<SectionCut> sectionCut(const ViewDef& v, const DetailingRun& run, const Model& model) {
    if (v.kind == ViewKind::SlabPlan) {
        const Box3* box = memberBox(model.slabs, run, v.target);
        if (!box) return std::nullopt;
        const double mid = (box->min.z + box->max.z) / 2;
        SectionCut c;
        c.normal = Axis::Z;
        c.lookDown = true;
        const bool top = v.mat == SlabMat::Top;
        c.at = top ? box->max.z + 50 : mid;
        c.depth = top ? box->max.z + 50 - mid : mid - box->min.z + 50;
        c.window = {{box->min.x - 500, box->min.y - 500, box->min.z}, {box->max.x + 500, box->max.y + 500, box->max.z}};
        c.nearestPerMark = false;
        c.onlyMember = v.target;
        c.title = "Slab " + v.target + " " + (top ? "top" : "bottom") + " mat plan";
        const ConcreteElement* el = slabElement(run, model, v.target);
        if (const auto soffit = el ? slopedSoffit(*el) : std::nullopt) {
            // Sloped slab: levels above the soffit, so the slices follow the mats.
            c.datum = soffit;
            const double cx = (box->min.x + box->max.x) / 2, cy = (box->min.y + box->max.y) / 2;
            const Solid solid = el->solid();
            const double thick = solid.topAt(cx, cy).value_or(0) - solid.bottomAt(cx, cy).value_or(0);  // vertical
            c.at = top ? thick + 50 : thick / 2;
            c.depth = top ? thick / 2 + 50 : thick / 2 + 50;
            c.window.min.z = box->min.z - 1e5;  // the window's z is not used for plans
            c.window.max.z = box->max.z + 1e5;
        }
        return c;
    }
    if (v.kind != ViewKind::Section) return std::nullopt;
    if (const Column* col = columnOf(model, v.target)) {
        SectionCut c;
        c.normal = Axis::Z;
        c.lookDown = true;
        c.at = v.at.value_or((col->zBase + col->zTop) / 2);
        c.window = {{col->x - col->b / 2 - 500, col->y - col->h / 2 - 500, col->zBase},
                    {col->x + col->b / 2 + 500, col->y + col->h / 2 + 500, col->zTop}};
        c.title = "Section " + v.target + " at level " + formatMm(c.at);
        return c;
    }
    const Box3* box = memberBox(model.beams, run, v.target);
    const bool isBeam = box != nullptr;
    if (!box) box = memberBox(model.walls, run, v.target);
    if (!box) return std::nullopt;
    const bool x = alongX(*box);
    const double start = x ? box->min.x : box->min.y, length = (x ? box->max.x : box->max.y) - start;
    SectionCut c;
    c.normal = x ? Axis::X : Axis::Y;
    c.at = start + v.at.value_or(length / 2);
    const double across = isBeam ? 1000 : 500;  // a beam section shows the slab either side
    c.window = *box;
    (x ? c.window.min.y : c.window.min.x) -= across;
    (x ? c.window.max.y : c.window.max.x) += across;
    c.window.min.z -= 300;
    c.window.max.z += 300;
    c.title = std::string("Section ") + v.target + " at " + formatMm(c.at - start) + " from its start";
    return c;
}

const char* toString(ViewKind k) {
    for (const auto& [name, kind] : kKinds)
        if (kind == k) return name;
    return "PourView";
}

std::optional<ViewKind> parseViewKind(const std::string& s) {
    for (const auto& [name, kind] : kKinds)
        if (s == name) return kind;
    return std::nullopt;
}

DrawingSet defaultDrawingSet(const DetailingRun& run, const Model& model) {
    DrawingSet set;
    for (const auto& p : run.pours)
        set.sheets.push_back({"P" + std::to_string(p.sequence), "Pour " + std::to_string(p.sequence) + ": " + p.name,
                              {{"pour:" + p.id, ViewKind::PourView, p.id}}});
    auto addSheet = [&](const char* id, const char* title, ViewKind kind, const std::vector<std::string>& ids) {
        if (ids.empty()) return;
        SheetDef sheet{id, title, {}};
        for (const auto& m : ids) {
            sheet.views.push_back({"elevation:" + m, kind, m});
            if (kind == ViewKind::WallElevation)
                sheet.views.push_back({"elevation:" + m + ":far", kind, m, std::nullopt, SlabMat::Bottom, WallFace::Far});
        }
        set.sheets.push_back(std::move(sheet));
    };
    std::vector<std::string> cols, beams, walls;
    for (const auto& c : model.columns) cols.push_back(c.column.id);
    for (const auto& b : model.beams) beams.push_back(b.id);
    for (const auto& w : model.walls) walls.push_back(w.id);
    addSheet("COLUMNS", "Column elevations", ViewKind::ColumnElevation, cols);
    addSheet("BEAMS", "Beam elevations", ViewKind::BeamElevation, beams);
    addSheet("WALLS", "Wall elevations", ViewKind::WallElevation, walls);

    SheetDef sections{"SECTIONS", "Sections", {}};
    for (const auto& m : beams) sections.views.push_back({"section:" + m, ViewKind::Section, m});
    for (const auto& m : cols) sections.views.push_back({"section:" + m, ViewKind::Section, m});
    if (!sections.views.empty()) set.sheets.push_back(std::move(sections));
    SheetDef slabs{"SLABS", "Slab plans", {}};
    for (const auto& s : model.slabs) {
        slabs.views.push_back({"plan:" + s.id + ":B", ViewKind::SlabPlan, s.id, std::nullopt, SlabMat::Bottom});
        slabs.views.push_back({"plan:" + s.id + ":T", ViewKind::SlabPlan, s.id, std::nullopt, SlabMat::Top});
    }
    if (!slabs.views.empty()) set.sheets.push_back(std::move(slabs));
    return set;
}

std::optional<ViewRegion> viewRegion(const ViewDef& v, const DetailingRun& run, const Model& model) {
    if (v.kind == ViewKind::Section || v.kind == ViewKind::SlabPlan) {
        const auto cut = sectionCut(v, run, model);
        if (!cut) return std::nullopt;
        Box3 box = cut->window;
        auto& nMin = cut->normal == Axis::X ? box.min.x : cut->normal == Axis::Y ? box.min.y : box.min.z;
        auto& nMax = cut->normal == Axis::X ? box.max.x : cut->normal == Axis::Y ? box.max.y : box.max.z;
        nMin = cut->sliceMin();
        nMax = cut->sliceMax();
        return ViewRegion{box, cut->normal};
    }
    auto elementBox = [&](const std::string& elementId) -> std::optional<Box3> {
        for (const auto& e : run.elements)
            if (e.id == elementId) return e.box;
        return std::nullopt;
    };
    auto grow = [](Box3 b, double along, double below, double above, bool alongX) {
        (alongX ? b.min.x : b.min.y) -= along;
        (alongX ? b.max.x : b.max.y) += along;
        b.min.z -= below;
        b.max.z += above;
        return b;
    };
    switch (v.kind) {
        case ViewKind::PourView:
            for (const auto& p : run.pours)
                if (p.id == v.target) return ViewRegion{grow(p.solid.bounds(), 1000, 500, 2000, true), Axis::Y};
            return std::nullopt;
        case ViewKind::ColumnElevation:
            if (const Column* c = columnOf(model, v.target)) {
                double zMin = c->zBase;
                for (const auto& b : run.bars)
                    if (b.memberId == c->id)
                        for (const auto& p : b.path) zMin = std::min(zMin, p.z);
                const Box3 box{{c->x - 1500, c->y - c->h / 2, zMin - 300}, {c->x + 1500, c->y + c->h / 2, c->zTop + 300}};
                return ViewRegion{box, Axis::Y};
            }
            return std::nullopt;
        case ViewKind::BeamElevation:
        case ViewKind::WallElevation: {
            std::string elementId;
            for (const auto& b : model.beams)
                if (v.kind == ViewKind::BeamElevation && b.id == v.target) elementId = b.elementId;
            for (const auto& w : model.walls)
                if (v.kind == ViewKind::WallElevation && w.id == v.target) elementId = w.elementId;
            const auto box = elementBox(elementId);
            if (!box) return std::nullopt;
            const bool alongX = (box->max.x - box->min.x) >= (box->max.y - box->min.y);
            const bool far = v.kind == ViewKind::WallElevation && v.face == WallFace::Far;
            return ViewRegion{grow(*box, 500, 300, 300, alongX), alongX ? Axis::Y : Axis::X, far};
        }
        case ViewKind::Section:
        case ViewKind::SlabPlan: break;  // handled above
    }
    return std::nullopt;
}

std::vector<std::string> validateDrawingSet(const DrawingSet& set, const DetailingRun& run, const Model& model) {
    std::vector<std::string> problems;
    std::set<std::string> sheets, views;
    for (const auto& s : set.sheets) {
        if (!sheets.insert(s.id).second) problems.push_back("Duplicate sheet id " + s.id);
        for (const auto& v : s.views) {
            if (!views.insert(v.id).second) problems.push_back("Duplicate view id " + v.id);
            if (!drawable(v, run, model))
                problems.push_back("Sheet " + s.id + ", view " + v.id + ": unknown " + targetNoun(v.kind) + " " +
                                   v.target);
        }
    }
    return problems;
}

namespace {

// A view as drawn: its SVG, size in px and px per model mm (the writers' data-scale).
struct DrawnView {
    std::string id, svg;
    double w = 0, h = 0, scale = 1;
};

double dataScale(const std::string& svg) {
    static const std::regex re("data-scale='([0-9.eE+-]+)'");
    std::smatch m;
    return std::regex_search(svg, m, re) ? std::stod(m[1]) : 1.0;
}

std::vector<DrawnView> drawViews(const DetailingRun& run, const Model& model, const SheetDef& sheet,
                                 const PresentationSettings& presentation) {
    std::vector<DrawnView> out;
    for (const auto& v : sheet.views) {
        if (!drawable(v, run, model)) continue;
        std::ostringstream s;
        const ViewContext ctx{v.id, sheet.id};
        switch (v.kind) {
            case ViewKind::PourView: writePourViewSvg(s, run, v.target, {}, presentation, ctx); break;
            case ViewKind::ColumnElevation:
                writeColumnElevationSvg(s, run, *columnOf(model, v.target), presentation, ctx);
                break;
            case ViewKind::BeamElevation:
            case ViewKind::WallElevation:
                writeMemberElevationSvg(s, run, model, v.target, presentation, ctx,
                                        v.kind == ViewKind::WallElevation && v.face == WallFace::Far);
                break;
            case ViewKind::Section:
            case ViewKind::SlabPlan: writeSectionSvg(s, run, *sectionCut(v, run, model), presentation, ctx); break;
        }
        const auto [w, h] = svgSize(s.str());
        out.push_back({v.id, s.str(), w, h, dataScale(s.str())});
    }
    return out;
}

// The view's own <svg> tag re-sized and placed: x, y, width, height on the parent, its px as viewBox.
std::string placed(const DrawnView& v, double x, double y, double w, double h) {
    std::string svg = v.svg;
    const auto end = svg.find('>');
    std::ostringstream tag;
    tag << "<svg x='" << x << "' y='" << y << "' width='" << w << "' height='" << h << "' viewBox='0 0 " << v.w << ' '
        << v.h << "' data-scale='" << v.scale << "' font-family='Segoe UI, Arial, sans-serif' font-size='12'";
    return tag.str() + svg.substr(end);
}

void writeTitleBlock(std::ostream& os, const SheetDef& sheet, const TitleBlock& tb, const SheetLayout& lay) {
    const double x0 = kBindingMargin, x1 = lay.paper.width - kMargin;
    const double y0 = lay.paper.height - kMargin - kTitleBlockHeight, y1 = lay.paper.height - kMargin;
    // Two rows of cells: label (small, grey) over value.
    const std::string rev = sheet.revision.empty() ? tb.revision : sheet.revision;
    const std::vector<std::pair<std::string, std::string>> top = {
        {"Company", tb.company}, {"Project", tb.project}, {"Title", sheet.title}, {"Drawing no.", sheet.id}};
    const std::vector<std::pair<std::string, std::string>> bottom = {
        {"Scale", "1:" + std::to_string(lay.scale) + " @ " + lay.paper.name}, {"Rev", rev}, {"Status", tb.status},
        {"Drawn", tb.drawnBy}, {"Checked", tb.checkedBy}, {"Date", tb.date}};
    os << "<rect x='" << x0 << "' y='" << y0 << "' width='" << x1 - x0 << "' height='" << y1 - y0
       << "' fill='none' stroke='#333' stroke-width='0.5'/>\n";
    const double ym = (y0 + y1) / 2;
    os << "<line x1='" << x0 << "' y1='" << ym << "' x2='" << x1 << "' y2='" << ym
       << "' stroke='#333' stroke-width='0.35'/>\n";
    auto row = [&](const std::vector<std::pair<std::string, std::string>>& cells, double ya, double yb) {
        const double w = (x1 - x0) / static_cast<double>(cells.size());
        for (std::size_t i = 0; i < cells.size(); ++i) {
            const double x = x0 + w * static_cast<double>(i);
            if (i > 0)
                os << "<line x1='" << x << "' y1='" << ya << "' x2='" << x << "' y2='" << yb
                   << "' stroke='#333' stroke-width='0.35'/>\n";
            os << "<text x='" << x + 2 << "' y='" << ya + 4 << "' font-size='2.5' fill='#555'>" << escape(cells[i].first)
               << "</text>\n<text x='" << x + 2 << "' y='" << yb - 5 << "' font-size='5' font-weight='600'>"
               << escape(cells[i].second) << "</text>\n";
        }
    };
    row(top, y0, ym);
    row(bottom, ym, y1);
}

}  // namespace

std::optional<SheetLayout> sheetLayout(const DetailingRun& run, const Model& model, const SheetDef& sheet,
                                       const PresentationSettings& presentation) {
    const auto paper = paperSize(sheet.size);
    if (!paper) return std::nullopt;
    std::vector<ViewExtent> extents;
    for (const auto& v : drawViews(run, model, sheet, presentation))
        extents.push_back({v.id, v.w / v.scale, v.h / v.scale});
    return layoutSheet(extents, *paper);
}

void writeSheetSvg(std::ostream& os, const DetailingRun& run, const Model& model, const SheetDef& sheet,
                   const PresentationSettings& presentation, const TitleBlock& titleBlock) {
    const auto views = drawViews(run, model, sheet, presentation);
    if (const auto paper = paperSize(sheet.size)) {
        std::vector<ViewExtent> extents;
        for (const auto& v : views) extents.push_back({v.id, v.w / v.scale, v.h / v.scale});
        if (const auto lay = layoutSheet(extents, *paper)) {
            os << "<svg xmlns='http://www.w3.org/2000/svg' width='" << paper->width << "mm' height='" << paper->height
               << "mm' viewBox='0 0 " << paper->width << ' ' << paper->height
               << "' font-family='Segoe UI, Arial, sans-serif' font-size='3.5'>\n"
               << "<rect width='100%' height='100%' fill='white'/>\n"
               << "<rect x='" << kBindingMargin << "' y='" << kMargin << "' width='"
               << paper->width - kBindingMargin - kMargin << "' height='" << paper->height - 2 * kMargin
               << "' fill='none' stroke='#333' stroke-width='0.7'/>\n";
            for (std::size_t i = 0; i < views.size(); ++i) {
                const auto& p = lay->views[i];
                os << placed(views[i], p.x, p.y, p.width, p.height);
            }
            writeTitleBlock(os, sheet, titleBlock, *lay);
            os << "</svg>\n";
            return;
        }
    }
    // Sized to fit: views side by side under the heading.
    constexpr double kGap = 20, kTitle = 60;
    double width = kGap, height = 0;
    for (const auto& p : views) {
        width += p.w + kGap;
        height = std::max(height, p.h);
    }
    width = std::max(width, 600.0);
    height += kTitle + kGap;

    // The sheet's own style (views and members may override it).
    const ViewContext sheetCtx{"", sheet.id};
    os << "<svg xmlns='http://www.w3.org/2000/svg' width='" << width << "' height='" << height
       << "' font-family='Segoe UI, Arial, sans-serif' font-size='12'>\n"
       << "<rect width='100%' height='100%' fill='white'/>\n"
       << "<rect x='4' y='4' width='" << width - 8 << "' height='" << height - 8
       << "' fill='none' stroke='#333' stroke-width='1.5'/>\n"
       << "<text x='" << kGap << "' y='32' font-size='18' font-weight='600'>" << escape(sheet.id) << "  "
       << escape(sheet.title) << "</text>\n"
       << "<text x='" << kGap << "' y='50' fill='#555'>Style: " << toString(resolveStyle(presentation, sheetCtx, ""))
       << "</text>\n";
    double x = kGap;
    for (const auto& p : views) {
        os << placed(p, x, kTitle, p.w, p.h);
        x += p.w + kGap;
    }
    os << "</svg>\n";
}

}  // namespace rcd::io
