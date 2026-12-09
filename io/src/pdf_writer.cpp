#include "rcd/io/pdf_writer.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <set>
#include <sstream>

namespace rcd::io {
namespace {

// ---------- a minimal reader for the writers' SVG ----------

struct Tag {
    std::string name;
    std::map<std::string, std::string> attrs;
    bool closing = false;      // </name>
    bool selfClosing = false;  // <name ... />
};

// Tokens: tags, and the text between them.
struct Token {
    std::optional<Tag> tag;
    std::string text;
};

std::string unescape(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            out += s[i];
            continue;
        }
        const auto semi = s.find(';', i);
        if (semi == std::string::npos) {
            out += s[i];
            continue;
        }
        const std::string ent = s.substr(i + 1, semi - i - 1);
        if (ent == "lt") out += '<';
        else if (ent == "gt") out += '>';
        else if (ent == "amp") out += '&';
        else if (ent == "quot") out += '"';
        else if (ent == "apos") out += '\'';
        else out += "&" + ent + ";";
        i = semi;
    }
    return out;
}

std::vector<Token> tokens(const std::string& svg) {
    std::vector<Token> out;
    std::size_t i = 0;
    while (i < svg.size()) {
        if (svg[i] != '<') {
            const auto next = svg.find('<', i);
            out.push_back({std::nullopt, unescape(svg.substr(i, next - i))});
            i = next == std::string::npos ? svg.size() : next;
            continue;
        }
        if (svg.compare(i, 4, "<!--") == 0) {
            const auto end = svg.find("-->", i);
            i = end == std::string::npos ? svg.size() : end + 3;
            continue;
        }
        Tag t;
        std::size_t j = i + 1;
        if (svg[j] == '/') {
            t.closing = true;
            ++j;
        }
        while (j < svg.size() && !std::isspace(static_cast<unsigned char>(svg[j])) && svg[j] != '>' && svg[j] != '/')
            t.name += svg[j++];
        while (j < svg.size() && svg[j] != '>') {
            if (svg[j] == '/') {
                t.selfClosing = true;
                ++j;
                continue;
            }
            if (std::isspace(static_cast<unsigned char>(svg[j]))) {
                ++j;
                continue;
            }
            std::string key;
            while (j < svg.size() && svg[j] != '=' && svg[j] != '>' && !std::isspace(static_cast<unsigned char>(svg[j])))
                key += svg[j++];
            if (j < svg.size() && svg[j] == '=') {
                const char q = svg[++j];
                const auto end = svg.find(q, j + 1);
                t.attrs[key] = unescape(svg.substr(j + 1, end - j - 1));
                j = end + 1;
            }
        }
        out.push_back({t, {}});
        i = j + 1;
    }
    return out;
}

// ---------- drawing state ----------

struct Rgb {
    double r = 0, g = 0, b = 0;
};

std::optional<Rgb> colour(const std::string& s) {  // nullopt = none
    if (s == "none" || s == "transparent") return std::nullopt;
    if (s == "white") return Rgb{1, 1, 1};
    if (s == "black") return Rgb{0, 0, 0};
    if (s.size() == 4 && s[0] == '#') {
        auto h = [&](char c) { return std::stoi(std::string(2, c), nullptr, 16) / 255.0; };
        return Rgb{h(s[1]), h(s[2]), h(s[3])};
    }
    if (s.size() == 7 && s[0] == '#') {
        auto h = [&](std::size_t k) { return std::stoi(s.substr(k, 2), nullptr, 16) / 255.0; };
        return Rgb{h(1), h(3), h(5)};
    }
    return Rgb{0, 0, 0};
}

// Paint over white at an opacity.
Rgb overWhite(Rgb c, double a) { return {c.r * a + 1 - a, c.g * a + 1 - a, c.b * a + 1 - a}; }

struct Transform {  // user units -> page pt (y down; flipped when written)
    double sx = 1, sy = 1, tx = 0, ty = 0;
    std::pair<double, double> apply(double x, double y) const { return {tx + sx * x, ty + sy * y}; }
};

struct Style {
    std::optional<Rgb> fill = Rgb{0, 0, 0};
    std::optional<Rgb> stroke;
    double strokeWidth = 1, fillOpacity = 1, strokeOpacity = 1, fontSize = 16;
    bool bold = false;
    std::vector<double> dash;
    Transform t;
    double viewportW = 0, viewportH = 0;  // user units, for '%'
};

double number(const std::string& s, double fallback = 0) {
    try {
        return std::stod(s);
    } catch (...) {
        return fallback;
    }
}

// Length to pt: "12mm" or px (96 per inch).
double lengthPt(const std::string& s) {
    const double v = number(s);
    if (s.size() > 2 && s.compare(s.size() - 2, 2, "mm") == 0) return v * 72.0 / 25.4;
    return v * 0.75;
}

std::vector<double> numbers(const std::string& s) {
    std::vector<double> out;
    std::string cur;
    auto flush = [&] {
        if (!cur.empty()) out.push_back(number(cur));
        cur.clear();
    };
    for (char c : s) {
        if (c == ',' || std::isspace(static_cast<unsigned char>(c))) flush();
        else cur += c;
    }
    flush();
    return out;
}

void inherit(Style& st, const std::map<std::string, std::string>& a) {
    if (auto it = a.find("fill"); it != a.end()) st.fill = colour(it->second);
    if (auto it = a.find("stroke"); it != a.end()) st.stroke = colour(it->second);
    if (auto it = a.find("stroke-width"); it != a.end()) st.strokeWidth = number(it->second, 1);
    if (auto it = a.find("fill-opacity"); it != a.end()) st.fillOpacity = number(it->second, 1);
    if (auto it = a.find("stroke-opacity"); it != a.end()) st.strokeOpacity = number(it->second, 1);
    if (auto it = a.find("font-size"); it != a.end()) st.fontSize = number(it->second, st.fontSize);
    if (auto it = a.find("font-weight"); it != a.end()) st.bold = number(it->second, 400) >= 600 || it->second == "bold";
    if (auto it = a.find("stroke-dasharray"); it != a.end()) st.dash = numbers(it->second);
}

std::string fmt(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.3f", std::abs(v) < 5e-4 ? 0.0 : v);
    std::string s = buf;
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    return s;
}

std::string pdfText(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c == '(' || c == ')' || c == '\\') out += '\\';
        out += c < 128 ? static_cast<char>(c) : '?';
    }
    return out;
}

class PageWriter {
public:
    PageWriter(double heightPt, std::set<std::string>& unsupported) : h_(heightPt), unsupported_(unsupported) {}

    void element(const Tag& t, const Style& st, const std::string& text) {
        const auto& a = t.attrs;
        auto get = [&](const char* k, double f = 0) {
            const auto it = a.find(k);
            return it == a.end() ? f : number(it->second, f);
        };
        if (t.name == "rect") {
            auto len = [&](const char* k, double whole) {
                const auto it = a.find(k);
                if (it == a.end()) return 0.0;
                return it->second.back() == '%' ? whole * number(it->second) / 100 : number(it->second);
            };
            const double x = get("x"), y = get("y"), w = len("width", st.viewportW), hh = len("height", st.viewportH);
            path(st, {{x, y}, {x + w, y}, {x + w, y + hh}, {x, y + hh}}, true);
        } else if (t.name == "line") {
            path(st, {{get("x1"), get("y1")}, {get("x2"), get("y2")}}, false, /*fill=*/false);
        } else if (t.name == "polyline" || t.name == "polygon") {
            const auto v = numbers(a.count("points") ? a.at("points") : "");
            std::vector<std::pair<double, double>> pts;
            for (std::size_t i = 0; i + 1 < v.size(); i += 2) pts.push_back({v[i], v[i + 1]});
            path(st, pts, t.name == "polygon");
        } else if (t.name == "circle") {
            circle(st, get("cx"), get("cy"), get("r"));
        } else if (t.name == "text") {
            if (!st.fill || text.empty()) return;
            const Rgb c = overWhite(*st.fill, st.fillOpacity);
            const auto [x, y] = st.t.apply(get("x"), get("y"));
            os_ << fmt(c.r) << ' ' << fmt(c.g) << ' ' << fmt(c.b) << " rg BT /" << (st.bold ? "F2 " : "F1 ")
                << fmt(st.fontSize * st.t.sy) << " Tf " << fmt(x) << ' ' << fmt(h_ - y) << " Td (" << pdfText(text)
                << ") Tj ET\n";
        } else {
            unsupported_.insert(t.name);
        }
    }

    void pushClip(const Style& st, double x, double y, double w, double hh) {
        const auto [x0, y0] = st.t.apply(x, y);
        const auto [x1, y1] = st.t.apply(x + w, y + hh);
        os_ << "q " << fmt(x0) << ' ' << fmt(h_ - y1) << ' ' << fmt(x1 - x0) << ' ' << fmt(y1 - y0) << " re W n\n";
    }
    void popClip() { os_ << "Q\n"; }

    std::string content() const { return os_.str(); }

private:
    // Paint state, then the path. A closed path is filled and/or stroked; an open one only stroked.
    void path(const Style& st, const std::vector<std::pair<double, double>>& pts, bool closed, bool fill = true) {
        if (pts.size() < 2) return;
        const bool doFill = fill && closed && st.fill.has_value();
        const bool doStroke = st.stroke.has_value() && st.strokeWidth > 0;
        if (!doFill && !doStroke) return;
        paint(st, doFill, doStroke);
        for (std::size_t i = 0; i < pts.size(); ++i) {
            const auto [x, y] = st.t.apply(pts[i].first, pts[i].second);
            os_ << fmt(x) << ' ' << fmt(h_ - y) << (i == 0 ? " m " : " l ");
        }
        if (closed) os_ << "h ";
        os_ << (doFill && doStroke ? "B" : doFill ? "f" : "S") << "\n";
    }

    void circle(const Style& st, double cx, double cy, double r) {
        const bool doFill = st.fill.has_value();
        const bool doStroke = st.stroke.has_value() && st.strokeWidth > 0;
        if ((!doFill && !doStroke) || r <= 0) return;
        paint(st, doFill, doStroke);
        constexpr double k = 0.5522847498;  // Bezier quarter circle
        const auto [x, y] = st.t.apply(cx, cy);
        const double rx = r * st.t.sx, ry = r * st.t.sy, Y = h_ - y;
        os_ << fmt(x + rx) << ' ' << fmt(Y) << " m\n"
            << fmt(x + rx) << ' ' << fmt(Y + k * ry) << ' ' << fmt(x + k * rx) << ' ' << fmt(Y + ry) << ' ' << fmt(x)
            << ' ' << fmt(Y + ry) << " c\n"
            << fmt(x - k * rx) << ' ' << fmt(Y + ry) << ' ' << fmt(x - rx) << ' ' << fmt(Y + k * ry) << ' '
            << fmt(x - rx) << ' ' << fmt(Y) << " c\n"
            << fmt(x - rx) << ' ' << fmt(Y - k * ry) << ' ' << fmt(x - k * rx) << ' ' << fmt(Y - ry) << ' ' << fmt(x)
            << ' ' << fmt(Y - ry) << " c\n"
            << fmt(x + k * rx) << ' ' << fmt(Y - ry) << ' ' << fmt(x + rx) << ' ' << fmt(Y - k * ry) << ' '
            << fmt(x + rx) << ' ' << fmt(Y) << " c h " << (doFill && doStroke ? "B" : doFill ? "f" : "S") << "\n";
    }

    void paint(const Style& st, bool fill, bool stroke) {
        if (fill) {
            const Rgb c = overWhite(*st.fill, st.fillOpacity);
            os_ << fmt(c.r) << ' ' << fmt(c.g) << ' ' << fmt(c.b) << " rg ";
        }
        if (stroke) {
            const Rgb c = overWhite(*st.stroke, st.strokeOpacity);
            os_ << fmt(c.r) << ' ' << fmt(c.g) << ' ' << fmt(c.b) << " RG " << fmt(st.strokeWidth * st.t.sx) << " w [";
            for (double d : st.dash) os_ << fmt(d * st.t.sx) << ' ';
            os_ << "] 0 d ";
        }
    }

    double h_;
    std::set<std::string>& unsupported_;
    std::ostringstream os_;
};

struct Page {
    double w = 0, h = 0;  // pt
    std::string content;
};

Page renderPage(const std::string& svg, std::set<std::string>& unsupported) {
    const auto toks = tokens(svg);
    // Clip rects from <defs><clipPath id><rect/></clipPath>.
    std::map<std::string, std::array<double, 4>> clips;
    {
        std::string current;
        for (const auto& tk : toks) {
            if (!tk.tag) continue;
            const Tag& t = *tk.tag;
            if (t.name == "clipPath" && !t.closing) current = t.attrs.count("id") ? t.attrs.at("id") : "";
            else if (t.name == "clipPath" && t.closing) current.clear();
            else if (t.name == "rect" && !current.empty()) {
                auto g = [&](const char* k) { return t.attrs.count(k) ? number(t.attrs.at(k)) : 0.0; };
                clips[current] = {g("x"), g("y"), g("width"), g("height")};
            }
        }
    }

    Page page;
    std::vector<Style> stack;
    std::vector<int> clipDepth;  // per open element: clips it pushed
    std::optional<PageWriter> out;
    int skip = 0;                // inside <defs> / <title>
    std::optional<std::pair<Tag, Style>> openText;
    std::string text;

    for (const auto& tk : toks) {
        if (!tk.tag) {
            if (openText) text += tk.text;
            continue;
        }
        const Tag& t = *tk.tag;
        if (t.name == "defs" || t.name == "title" || t.name == "clipPath") {
            if (t.closing) --skip;
            else if (!t.selfClosing) ++skip;
            continue;
        }
        if (skip > 0) continue;
        if (t.closing) {
            if (t.name == "text" && openText) {
                out->element(openText->first, openText->second, text);
                openText.reset();
            }
            if ((t.name == "svg" || t.name == "g" || t.name == "text") && !stack.empty()) {
                for (int i = 0; i < clipDepth.back(); ++i) out->popClip();
                clipDepth.pop_back();
                stack.pop_back();
            }
            continue;
        }
        Style st = stack.empty() ? Style{} : stack.back();
        int clipsPushed = 0;
        if (t.name == "svg") {
            const auto& a = t.attrs;
            const auto vb = numbers(a.count("viewBox") ? a.at("viewBox") : "");
            if (stack.empty()) {
                page.w = lengthPt(a.count("width") ? a.at("width") : "0");
                page.h = lengthPt(a.count("height") ? a.at("height") : "0");
                out.emplace(page.h, unsupported);
                const double s = vb.size() == 4 && vb[2] > 0 ? page.w / vb[2] : 0.75;
                st.t = {s, s, 0, 0};
                st.viewportW = vb.size() == 4 ? vb[2] : page.w / 0.75;
                st.viewportH = vb.size() == 4 ? vb[3] : page.h / 0.75;
            } else {
                const double x = a.count("x") ? number(a.at("x")) : 0, y = a.count("y") ? number(a.at("y")) : 0;
                const double w = a.count("width") ? number(a.at("width")) : 0;
                const double hh = a.count("height") ? number(a.at("height")) : 0;
                const auto [tx, ty] = st.t.apply(x, y);
                const double sx = vb.size() == 4 && vb[2] > 0 ? w / vb[2] : 1, sy = vb.size() == 4 && vb[3] > 0 ? hh / vb[3] : 1;
                if (w > 0 && hh > 0) {  // a nested viewport clips its content
                    out->pushClip(st, x, y, w, hh);
                    clipsPushed = 1;
                }
                st.t = {st.t.sx * sx, st.t.sy * sy, tx, ty};
                st.viewportW = vb.size() == 4 ? vb[2] : w;
                st.viewportH = vb.size() == 4 ? vb[3] : hh;
            }
            inherit(st, a);
        } else {
            if (!out) continue;
            inherit(st, t.attrs);
            if (auto it = t.attrs.find("clip-path"); it != t.attrs.end()) {
                const auto open = it->second.find('#'), close = it->second.find(')');
                const auto id = it->second.substr(open + 1, close - open - 1);
                if (const auto c = clips.find(id); c != clips.end()) {
                    out->pushClip(st, c->second[0], c->second[1], c->second[2], c->second[3]);
                    clipsPushed = 1;
                }
            }
        }
        if (!out) continue;
        if (t.name == "svg" || t.name == "g" || t.name == "text") {
            if (t.selfClosing) {
                for (int i = 0; i < clipsPushed; ++i) out->popClip();
                continue;
            }
            stack.push_back(st);
            clipDepth.push_back(clipsPushed);
            if (t.name == "text") {
                openText = std::pair{t, st};
                text.clear();
            }
            continue;
        }
        out->element(t, st, {});
        for (int i = 0; i < clipsPushed; ++i) out->popClip();
    }
    if (out) page.content = out->content();
    return page;
}

}  // namespace

PdfDocument pdfFromSvg(const std::vector<std::string>& svgs) {
    std::set<std::string> unsupported;
    std::vector<Page> pages;
    for (const auto& s : svgs) pages.push_back(renderPage(s, unsupported));

    // Objects: 1 catalog, 2 page tree, 3 / 4 fonts, then a page and its content per page.
    std::vector<std::string> objects;
    std::string kids;
    for (std::size_t i = 0; i < pages.size(); ++i) kids += std::to_string(5 + 2 * i) + " 0 R ";
    objects.push_back("<< /Type /Catalog /Pages 2 0 R >>");
    objects.push_back("<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(pages.size()) + " >>");
    objects.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");
    objects.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>");
    for (std::size_t i = 0; i < pages.size(); ++i) {
        const auto& p = pages[i];
        objects.push_back("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + fmt(p.w) + " " + fmt(p.h) +
                          "] /Resources << /Font << /F1 3 0 R /F2 4 0 R >> >> /Contents " +
                          std::to_string(6 + 2 * i) + " 0 R >>");
        objects.push_back("<< /Length " + std::to_string(p.content.size()) + " >>\nstream\n" + p.content +
                          "endstream");
    }
    std::string pdf = "%PDF-1.4\n";
    std::vector<std::size_t> offsets;
    for (std::size_t i = 0; i < objects.size(); ++i) {
        offsets.push_back(pdf.size());
        pdf += std::to_string(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    const std::size_t xref = pdf.size();
    pdf += "xref\n0 " + std::to_string(objects.size() + 1) + "\n0000000000 65535 f \n";
    for (auto o : offsets) {
        char line[24];
        std::snprintf(line, sizeof line, "%010zu 00000 n \n", o);
        pdf += line;
    }
    pdf += "trailer\n<< /Size " + std::to_string(objects.size() + 1) + " /Root 1 0 R >>\nstartxref\n" +
           std::to_string(xref) + "\n%%EOF\n";
    return {pdf, {unsupported.begin(), unsupported.end()}};
}

}  // namespace rcd::io
