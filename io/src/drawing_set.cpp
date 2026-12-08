#include "rcd/io/drawing_set.hpp"

#include <algorithm>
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
                                                        {"WallElevation", ViewKind::WallElevation}};

template <typename Members>
bool hasMember(const Members& members, const std::string& id) {
    return std::any_of(members.begin(), members.end(), [&](const auto& m) { return m.id == id; });
}

const Column* columnOf(const Model& model, const std::string& id) {
    for (const auto& c : model.columns)
        if (c.column.id == id) return &c.column;
    return nullptr;
}

bool hasPour(const DetailingRun& run, const std::string& id) {
    return std::any_of(run.pours.begin(), run.pours.end(), [&](const Pour& p) { return p.id == id; });
}

bool drawable(const ViewDef& v, const DetailingRun& run, const Model& model) {
    switch (v.kind) {
        case ViewKind::PourView: return hasPour(run, v.target);
        case ViewKind::ColumnElevation: return columnOf(model, v.target) != nullptr;
        case ViewKind::BeamElevation: return hasMember(model.beams, v.target);
        case ViewKind::WallElevation: return hasMember(model.walls, v.target);
    }
    return false;
}

const char* targetNoun(ViewKind k) {
    switch (k) {
        case ViewKind::PourView: return "pour";
        case ViewKind::ColumnElevation: return "column";
        case ViewKind::BeamElevation: return "beam";
        case ViewKind::WallElevation: return "wall";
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
        for (const auto& m : ids) sheet.views.push_back({"elevation:" + m, kind, m});
        set.sheets.push_back(std::move(sheet));
    };
    std::vector<std::string> cols, beams, walls;
    for (const auto& c : model.columns) cols.push_back(c.column.id);
    for (const auto& b : model.beams) beams.push_back(b.id);
    for (const auto& w : model.walls) walls.push_back(w.id);
    addSheet("COLUMNS", "Column elevations", ViewKind::ColumnElevation, cols);
    addSheet("BEAMS", "Beam elevations", ViewKind::BeamElevation, beams);
    addSheet("WALLS", "Wall elevations", ViewKind::WallElevation, walls);
    return set;
}

std::optional<ViewRegion> viewRegion(const ViewDef& v, const DetailingRun& run, const Model& model) {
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
            return ViewRegion{grow(*box, 500, 300, 300, alongX), alongX ? Axis::Y : Axis::X};
        }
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

void writeSheetSvg(std::ostream& os, const DetailingRun& run, const Model& model, const SheetDef& sheet,
                   const PresentationSettings& presentation) {
    // Draw each view, then tile them left to right under the title block.
    struct Placed {
        std::string svg;
        double w, h;
    };
    std::vector<Placed> placed;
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
                writeMemberElevationSvg(s, run, model, v.target, presentation, ctx);
                break;
        }
        const auto [w, h] = svgSize(s.str());
        placed.push_back({s.str(), w, h});
    }
    constexpr double kGap = 20, kTitle = 60;
    double width = kGap, height = 0;
    for (const auto& p : placed) {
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
    for (const auto& p : placed) {
        // Nest the view's own SVG at its place on the sheet.
        std::string svg = p.svg;
        const auto at = svg.find("<svg ");
        svg.replace(at, 5, "<svg x='" + std::to_string(x) + "' y='" + std::to_string(kTitle) + "' ");
        os << svg;
        x += p.w + kGap;
    }
    os << "</svg>\n";
}

}  // namespace rcd::io
