#include "rcd/exchange/json_io.hpp"

#include <cmath>
#include <cstdint>
#include <iomanip>
#include <map>
#include <sstream>
#include <set>

#include <nlohmann/json.hpp>

#include "rcd/checks/clash.hpp"
#include "rcd/codes/bs8666.hpp"
#include "rcd/hosting/export_host.hpp"
#include "rcd/hosting/pour_relations.hpp"
#include "rcd/io/schedule.hpp"

namespace rcd::exchange {
namespace {

using nlohmann::json;

// Optional field: absent or null both mean "use defaults".
json optional(const json& j, const char* key, json fallback) {
    const auto it = j.find(key);
    return it == j.end() || it->is_null() ? fallback : *it;
}

// ---------- enums ----------

template <typename E, size_t N>
E parseEnum(const json& j, const char* field, const std::pair<const char*, E> (&table)[N]) {
    const auto s = j.get<std::string>();
    for (const auto& [name, value] : table)
        if (s == name) return value;
    throw FormatError(std::string("Unknown ") + field + ": " + s);
}

constexpr std::pair<const char*, ElementKind> kElementKinds[] = {
    {"Foundation", ElementKind::Foundation}, {"Pad", ElementKind::Pad}, {"Column", ElementKind::Column}, {"Wall", ElementKind::Wall},
    {"Beam", ElementKind::Beam}, {"Slab", ElementKind::Slab}};
constexpr std::pair<const char*, PourKind> kPourKinds[] = {
    {"Foundation", PourKind::Foundation}, {"Vertical", PourKind::Vertical}, {"Horizontal", PourKind::Horizontal}};
constexpr std::pair<const char*, CastInType> kCastInTypes[] = {
    {"BasePlate", CastInType::BasePlate}, {"HoldingDownBolt", CastInType::HoldingDownBolt},
    {"Anchor", CastInType::Anchor}, {"Sleeve", CastInType::Sleeve}, {"Duct", CastInType::Duct},
    {"Other", CastInType::Other}};

constexpr std::pair<const char*, ZoneMode> kZoneModes[] = {{"replace", ZoneMode::Replace}, {"add", ZoneMode::Add}};
constexpr const char* kZoneLayers[] = {"B1", "B2", "T1", "T2"};

constexpr std::pair<const char*, BarEdit> kBarEdits[] = {
    {"remove", BarEdit::Remove}, {"move", BarEdit::Move}, {"diameter", BarEdit::Diameter}};
constexpr std::pair<const char*, Discipline> kDisciplines[] = {
    {"MEP", Discipline::Mep}, {"Steel", Discipline::Steel}, {"Precast", Discipline::Precast},
    {"Other", Discipline::Other}};
constexpr std::pair<const char*, Axis> kAxes[] = {{"X", Axis::X}, {"Y", Axis::Y}, {"Z", Axis::Z}};

const char* axisName(Axis a) { return a == Axis::X ? "X" : a == Axis::Y ? "Y" : "Z"; }

// ---------- geometry ----------

json vec(Vec3 v) { return json::array({v.x, v.y, v.z}); }

Vec3 vecFrom(const json& j) {
    if (!j.is_array() || j.size() != 3) throw FormatError("Expected [x, y, z]");
    return {j[0].get<double>(), j[1].get<double>(), j[2].get<double>()};
}

json box(const Box3& b) { return {{"min", vec(b.min)}, {"max", vec(b.max)}}; }
Box3 boxFrom(const json& j) { return {vecFrom(j.at("min")), vecFrom(j.at("max"))}; }

// A plane: {"normal": [x,y,z], "offset": d} or {"normal": [...], "point": [...]}.
json planeJson(const Plane& p) { return {{"normal", vec(p.normal)}, {"offset", p.offset}}; }
Plane planeFrom(const json& j) {
    const Vec3 n = vecFrom(j.at("normal"));
    if (j.contains("point")) return Plane::through(vecFrom(j["point"]), n);
    const double len = length(n);
    if (len < 1e-12) throw FormatError("Plane normal is zero");
    return {n * (1.0 / len), j.at("offset").get<double>() / len};
}

// A break plane: {"axis": "Z", "value": 3000} or a tilted plane (see planeFrom).
json breakPlaneJson(const BreakPlane& b) {
    if (b.tilted) return planeJson(*b.tilted);
    return {{"axis", axisName(b.axis)}, {"value", b.value}};
}
BreakPlane breakPlaneFrom(const json& j) {
    if (j.contains("normal")) return BreakPlane::of(planeFrom(j));
    return {parseEnum(j.at("axis"), "axis", kAxes), j.at("value").get<double>()};
}

// A convex piece: {"box": {...}, "cuts": [plane, ...]} (cuts optional).
json pieceJson(const Piece& p) {
    json j{{"box", box(p.bounds())}};
    if (!p.isBox()) {
        json cuts = json::array();
        for (const auto& c : p.cuts()) cuts.push_back(planeJson(c));
        j["cuts"] = cuts;
    }
    return j;
}
Piece pieceFrom(const json& j) {
    std::vector<Plane> cuts;
    if (j.contains("cuts"))
        for (const auto& c : j["cuts"]) cuts.push_back(planeFrom(c));
    auto p = Piece::clipped(boxFrom(j.at("box")), std::move(cuts));
    if (!p) throw FormatError("Empty piece");
    return *p;
}

// ---------- pour recipe ----------

json opToJson(const PourOp& op) {
    return std::visit(
        [](const auto& o) -> json {
            using T = std::decay_t<decltype(o)>;
            if constexpr (std::is_same_v<T, SplitOp>)
                return {{"op", "split"}, {"pour", o.pour},
                        {"plane", breakPlaneJson(o.plane)},
                        {"low", o.low}, {"high", o.high}};
            else if constexpr (std::is_same_v<T, CombineOp>) {
                json j{{"op", "combine"}, {"pours", o.pours}, {"id", o.id}};
                if (o.kind) j["kind"] = toString(*o.kind);
                return j;
            } else if constexpr (std::is_same_v<T, RenameOp>)
                return {{"op", "rename"}, {"pour", o.pour}, {"name", o.name}};
            else if constexpr (std::is_same_v<T, SequenceOp>)
                return {{"op", "sequence"}, {"pour", o.pour}, {"value", o.sequence}};
            else
                return {{"op", "kind"}, {"pour", o.pour}, {"value", toString(o.kind)}};
        },
        op);
}

PourOp opFromJson(const json& j) {
    const auto op = j.at("op").get<std::string>();
    if (op == "split") {
        return SplitOp{j.at("pour"), breakPlaneFrom(j.at("plane")), j.at("low"), j.at("high")};
    }
    if (op == "combine") {
        CombineOp c{j.at("pours").get<std::vector<std::string>>(), j.at("id"), std::nullopt};
        if (j.contains("kind")) c.kind = parseEnum(j["kind"], "pour kind", kPourKinds);
        return c;
    }
    if (op == "rename") return RenameOp{j.at("pour"), j.at("name")};
    if (op == "sequence") return SequenceOp{j.at("pour"), j.at("value").get<int>()};
    if (op == "kind") return KindOp{j.at("pour"), parseEnum(j.at("value"), "pour kind", kPourKinds)};
    throw FormatError("Unknown pour operation: " + op);
}

// ---------- members / standard ----------

json columnToJson(const ColumnInput& c) {
    const auto& col = c.column;
    const auto& d = c.design;
    json j{{"id", col.id}, {"elementId", col.elementId}, {"x", col.x}, {"y", col.y}, {"b", col.b},
           {"h", col.h}, {"zBase", col.zBase}, {"zTop", col.zTop},
           {"design", {{"barDia", d.barDia}, {"barsAlongB", d.barsAlongB}, {"barsAlongH", d.barsAlongH},
                       {"barCount", d.barCount}, {"linkDia", d.linkDia}, {"cover", d.cover}, {"fck", d.fck},
                       {"fyk", d.fyk}}}};
    if (col.round()) j["diameter"] = col.diameter;
    return j;
}

ColumnInput columnFromJson(const json& j) {
    ColumnInput c;
    auto& col = c.column;
    col.id = j.at("id");
    col.elementId = j.value("elementId", col.id);
    col.x = j.at("x");
    col.y = j.at("y");
    col.b = j.at("b");
    col.h = j.at("h");
    col.zBase = j.at("zBase");
    col.zTop = j.at("zTop");
    col.diameter = j.value("diameter", 0.0);
    if (col.round()) col.b = col.h = col.diameter;
    const json d = optional(j, "design", json::object());
    auto& cd = c.design;
    cd.barDia = d.value("barDia", cd.barDia);
    cd.barsAlongB = d.value("barsAlongB", cd.barsAlongB);
    cd.barsAlongH = d.value("barsAlongH", cd.barsAlongH);
    cd.barCount = d.value("barCount", cd.barCount);
    cd.linkDia = d.value("linkDia", cd.linkDia);
    cd.cover = d.value("cover", cd.cover);
    cd.fck = d.value("fck", cd.fck);
    cd.fyk = d.value("fyk", cd.fyk);
    return c;
}

json layerToJson(const BarLayer& l) { return {{"count", l.count}, {"dia", l.dia}}; }
BarLayer layerFrom(const json& j, BarLayer l) {
    if (j.is_null()) return l;
    return {j.value("count", l.count), j.value("dia", l.dia)};
}

json beamToJson(const BeamInput& b) {
    const auto& d = b.design;
    return {{"id", b.id}, {"elementId", b.elementId}, {"designDefault", b.designDefault},
            {"design", {{"bottom", layerToJson(d.bottom)}, {"top", layerToJson(d.top)}, {"linkDia", d.linkDia},
                        {"linkSpacing", d.linkSpacing}, {"cover", d.cover}, {"fck", d.fck}, {"fyk", d.fyk}}}};
}

BeamInput beamFromJson(const json& j) {
    BeamInput b;
    b.id = j.at("id");
    b.elementId = j.value("elementId", b.id);
    b.designDefault = j.value("designDefault", false);
    const json d = optional(j, "design", json::object());
    auto& bd = b.design;
    bd.bottom = layerFrom(optional(d, "bottom", nullptr), bd.bottom);
    bd.top = layerFrom(optional(d, "top", nullptr), bd.top);
    bd.linkDia = d.value("linkDia", bd.linkDia);
    bd.linkSpacing = d.value("linkSpacing", bd.linkSpacing);
    bd.cover = d.value("cover", bd.cover);
    bd.fck = d.value("fck", bd.fck);
    bd.fyk = d.value("fyk", bd.fyk);
    return b;
}

json matToJson(const BarMat& m) { return {{"dia", m.dia}, {"spacing", m.spacing}}; }
BarMat matFrom(const json& j, BarMat m) {
    if (j.is_null()) return m;
    return {j.value("dia", m.dia), j.value("spacing", m.spacing)};
}

json slabToJson(const SlabInput& s) {
    const auto& d = s.design;
    return {{"id", s.id}, {"elementId", s.elementId}, {"designDefault", s.designDefault},
            {"design", {{"b1", matToJson(d.b1)}, {"b2", matToJson(d.b2)}, {"t1", matToJson(d.t1)},
                        {"t2", matToJson(d.t2)}, {"coverBottom", d.coverBottom}, {"coverTop", d.coverTop},
                        {"freeEdgeUBars", d.freeEdgeUBars},
                        {"fck", d.fck}, {"fyk", d.fyk}}}};
}

SlabInput slabFromJson(const json& j) {
    SlabInput s;
    s.id = j.at("id");
    s.elementId = j.value("elementId", s.id);
    s.designDefault = j.value("designDefault", false);
    const json d = optional(j, "design", json::object());
    auto& sd = s.design;
    sd.b1 = matFrom(optional(d, "b1", nullptr), sd.b1);
    sd.b2 = matFrom(optional(d, "b2", nullptr), sd.b2);
    sd.t1 = matFrom(optional(d, "t1", nullptr), sd.t1);
    sd.t2 = matFrom(optional(d, "t2", nullptr), sd.t2);
    sd.coverBottom = d.value("coverBottom", sd.coverBottom);
    sd.coverTop = d.value("coverTop", sd.coverTop);
    sd.freeEdgeUBars = d.value("freeEdgeUBars", sd.freeEdgeUBars);
    sd.fck = d.value("fck", sd.fck);
    sd.fyk = d.value("fyk", sd.fyk);
    return s;
}

json wallToJson(const WallInput& w) {
    const auto& d = w.design;
    return {{"id", w.id}, {"elementId", w.elementId}, {"designDefault", w.designDefault},
            {"design", {{"vertical", matToJson(d.vertical)}, {"horizontal", matToJson(d.horizontal)},
                        {"cover", d.cover}, {"fck", d.fck}, {"fyk", d.fyk}}}};
}

WallInput wallFromJson(const json& j) {
    WallInput w;
    w.id = j.at("id");
    w.elementId = j.value("elementId", w.id);
    w.designDefault = j.value("designDefault", false);
    const json d = optional(j, "design", json::object());
    auto& wd = w.design;
    wd.vertical = matFrom(optional(d, "vertical", nullptr), wd.vertical);
    wd.horizontal = matFrom(optional(d, "horizontal", nullptr), wd.horizontal);
    wd.cover = d.value("cover", wd.cover);
    wd.fck = d.value("fck", wd.fck);
    wd.fyk = d.value("fyk", wd.fyk);
    return w;
}

json pileCapToJson(const PileCapInput& c) {
    const auto& d = c.design;
    return {{"id", c.id}, {"elementId", c.elementId}, {"designDefault", c.designDefault},
            {"design", {{"bottom", matToJson(d.bottom)}, {"top", matToJson(d.top)}, {"sides", matToJson(d.sides)},
                        {"cover", d.cover}, {"fck", d.fck}, {"fyk", d.fyk}}}};
}

PileCapInput pileCapFromJson(const json& j) {
    PileCapInput c;
    c.id = j.at("id");
    c.elementId = j.value("elementId", c.id);
    c.designDefault = j.value("designDefault", false);
    const json d = optional(j, "design", json::object());
    auto& cd = c.design;
    cd.bottom = matFrom(optional(d, "bottom", nullptr), cd.bottom);
    cd.top = matFrom(optional(d, "top", nullptr), cd.top);
    cd.sides = matFrom(optional(d, "sides", nullptr), cd.sides);
    cd.cover = d.value("cover", cd.cover);
    cd.fck = d.value("fck", cd.fck);
    cd.fyk = d.value("fyk", cd.fyk);
    return c;
}

json pileToJson(const PileInput& p) {
    const auto& d = p.design;
    json j{{"id", p.id}, {"elementId", p.elementId}, {"designDefault", p.designDefault},
           {"design", {{"barCount", d.barCount}, {"barDia", d.barDia}, {"cover", d.cover},
                       {"projection", d.projection}, {"fck", d.fck}, {"fyk", d.fyk}}}};
    if (p.body) j["body"] = box(*p.body);
    return j;
}

PileInput pileFromJson(const json& j) {
    PileInput p;
    p.id = j.at("id");
    p.elementId = j.value("elementId", p.id);
    p.designDefault = j.value("designDefault", false);
    if (j.contains("body")) p.body = boxFrom(j["body"]);
    const json d = optional(j, "design", json::object());
    auto& pd = p.design;
    pd.barCount = d.value("barCount", pd.barCount);
    pd.barDia = d.value("barDia", pd.barDia);
    pd.cover = d.value("cover", pd.cover);
    pd.projection = d.value("projection", pd.projection);
    pd.fck = d.value("fck", pd.fck);
    pd.fyk = d.value("fyk", pd.fyk);
    return p;
}

json standardToJson(const DetailingStandard& s) {
    return {{"lapRounding", s.lapRounding},
            {"lengthRounding", s.lengthRounding},
            {"foundationBottomCover", s.foundationBottomCover},
            {"foundationMatAllowance", s.foundationMatAllowance},
            {"starterFootMin", s.starterFootMin},
            {"starterFootFactor", s.starterFootFactor},
            {"firstLinkOffset", s.firstLinkOffset},
            {"stockLength", s.stockLength},
            {"openingDiagonals", s.openingDiagonals},
            {"wallOpeningUBars", s.wallOpeningUBars},
            {"wallCornerUBars", s.wallCornerUBars},
            {"autoResolveClashes", s.autoResolveClashes},
            {"maxLinkShift", s.maxLinkShift},
            {"crankClashes", s.crankClashes},
            {"crankSlope", s.crankSlope},
            {"maxCastInShift", s.maxCastInShift},
            {"kickerHeight", s.kickerHeight},
            {"maxWallLift", s.maxWallLift},
            {"liftPitCornerUBars", s.liftPitCornerUBars},
            {"liftPitMaxPlan", s.liftPitMaxPlan},
            {"liftPitMaxDepth", s.liftPitMaxDepth}};
}

DetailingStandard standardFromJson(const json& j) {
    DetailingStandard s;
    s.lapRounding = j.value("lapRounding", s.lapRounding);
    s.lengthRounding = j.value("lengthRounding", s.lengthRounding);
    s.foundationBottomCover = j.value("foundationBottomCover", s.foundationBottomCover);
    s.foundationMatAllowance = j.value("foundationMatAllowance", s.foundationMatAllowance);
    s.starterFootMin = j.value("starterFootMin", s.starterFootMin);
    s.starterFootFactor = j.value("starterFootFactor", s.starterFootFactor);
    s.firstLinkOffset = j.value("firstLinkOffset", s.firstLinkOffset);
    s.stockLength = j.value("stockLength", s.stockLength);
    s.openingDiagonals = j.value("openingDiagonals", s.openingDiagonals);
    s.wallOpeningUBars = j.value("wallOpeningUBars", s.wallOpeningUBars);
    s.wallCornerUBars = j.value("wallCornerUBars", s.wallCornerUBars);
    s.autoResolveClashes = j.value("autoResolveClashes", s.autoResolveClashes);
    s.maxLinkShift = j.value("maxLinkShift", s.maxLinkShift);
    s.crankClashes = j.value("crankClashes", s.crankClashes);
    s.crankSlope = j.value("crankSlope", s.crankSlope);
    s.maxCastInShift = j.value("maxCastInShift", s.maxCastInShift);
    s.kickerHeight = j.value("kickerHeight", s.kickerHeight);
    s.maxWallLift = j.value("maxWallLift", s.maxWallLift);
    s.liftPitCornerUBars = j.value("liftPitCornerUBars", s.liftPitCornerUBars);
    s.liftPitMaxPlan = j.value("liftPitMaxPlan", s.liftPitMaxPlan);
    s.liftPitMaxDepth = j.value("liftPitMaxDepth", s.liftPitMaxDepth);
    return s;
}

}  // namespace

// An element's or obstruction's real shape: `pieces`, else `brep` (when a reader is given);
// empty = its box.
Solid shapeFrom(const json& e, const std::string& id, const BrepReader& readBrep) {
    if (e.contains("pieces")) {
        std::vector<Piece> pieces;
        for (const auto& p : e["pieces"]) pieces.push_back(pieceFrom(p));
        return Solid(std::move(pieces));
    }
    if (e.contains("brep") && readBrep)
        if (auto shape = readBrep(id, e["brep"].get<std::string>(), e.value("brepScale", 1.0))) return std::move(*shape);
    return {};
}

json piecesJson(const Solid& s) {
    json pieces = json::array();
    for (const auto& p : s.pieces()) pieces.push_back(pieceJson(p));
    return pieces;
}

Model modelFromJson(const std::string& text, const BrepReader& readBrep) {
    try {
        const json j = json::parse(text);
        if (j.value("schema", "") != kModelSchema)
            throw FormatError(std::string("Expected schema ") + kModelSchema);
        Model m;
        for (const auto& e : j.at("elements")) {
            ConcreteElement el{e.at("id"), parseEnum(e.at("kind"), "element kind", kElementKinds),
                               boxFrom(e.at("box")), e.value("externalId", "")};
            el.shape = shapeFrom(e, el.id, readBrep);
            el.typeName = e.value("typeName", "");
            el.predefinedType = e.value("predefinedType", "");
            el.systemTag = e.value("systemTag", "");
            m.elements.push_back(std::move(el));
        }
        for (const auto& op : optional(j, "pourRecipe", json::array())) m.pourRecipe.push_back(opFromJson(op));
        for (const auto& c : optional(j, "columns", json::array())) m.columns.push_back(columnFromJson(c));
        for (const auto& b : optional(j, "beams", json::array())) m.beams.push_back(beamFromJson(b));
        for (const auto& s : optional(j, "slabs", json::array())) m.slabs.push_back(slabFromJson(s));
        for (const auto& w : optional(j, "walls", json::array())) m.walls.push_back(wallFromJson(w));
        for (const auto& c : optional(j, "pileCaps", json::array())) m.pileCaps.push_back(pileCapFromJson(c));
        for (const auto& p : optional(j, "piles", json::array())) m.piles.push_back(pileFromJson(p));
        for (const auto& r : optional(j, "systemMappings", json::array()))
            m.systemMappings.push_back({r.at("pattern"), r.at("target")});
        for (const auto& g : optional(j, "detailGroups", json::array()))
            m.detailGroups.push_back({g.at("id"), g.value("name", g.at("id").get<std::string>()),
                                      g.at("members").get<std::vector<std::string>>()});
        for (const auto& c : optional(j, "castIns", json::array())) {
            CastInItem item{c.at("id"), parseEnum(c.at("type"), "cast-in type", kCastInTypes), boxFrom(c.at("box")),
                            c.value("description", ""), c.value("externalId", ""), "", false};
            if (const auto pour = optional(c, "pour", nullptr); !pour.is_null()) {
                item.pourId = pour.get<std::string>();
                item.pourOverridden = true;
            }
            m.castIns.push_back(std::move(item));
        }
        for (const auto& z : optional(j, "zones", json::array())) {
            DetailingZone zone{z.at("id"),
                               z.value("member", ""),
                               z.at("layer"),
                               parseEnum(z.value("mode", "replace"), "zone mode", kZoneModes),
                               matFrom(z.at("bar"), {}),
                               boxFrom(z.at("region")),
                               z.value("priority", 0),
                               z.value("name", ""),
                               z.value("externalId", "")};
            if (std::find(std::begin(kZoneLayers), std::end(kZoneLayers), zone.layer) == std::end(kZoneLayers))
                throw FormatError("Unknown zone layer '" + zone.layer + "' (B1, B2, T1, T2)");
            m.zones.push_back(std::move(zone));
        }
        for (const auto& o : optional(j, "obstructions", json::array())) {
            Obstruction ob{o.at("id"), parseEnum(o.value("discipline", "Other"), "discipline", kDisciplines),
                           boxFrom(o.at("box")), o.value("description", ""), o.value("externalId", ""),
                           o.value("source", "")};
            ob.shape = shapeFrom(o, ob.id, readBrep);
            m.obstructions.push_back(std::move(ob));
        }
        for (const auto& o : optional(j, "junctions", json::array())) {
            const auto ids = o.at("members").get<std::vector<std::string>>();
            if (ids.size() != 2) throw FormatError("A junction override needs exactly two members");
            m.junctions.push_back({ids[0], ids[1], o.at("primary")});
        }
        for (const auto& o : optional(j, "barOverrides", json::array())) {
            BarOverride bo{o.at("bar"), parseEnum(o.at("edit"), "bar edit", kBarEdits), {},
                           o.value("dia", 0), o.value("note", "")};
            if (bo.edit == BarEdit::Move) bo.offset = vecFrom(o.at("offset"));
            if (bo.edit == BarEdit::Diameter && !o.contains("dia"))
                throw FormatError("Bar override for " + bo.barId + ": a diameter edit needs 'dia'");
            m.barOverrides.push_back(std::move(bo));
        }
        for (const auto& o : optional(j, "openings", json::array()))
            m.openings.push_back({o.at("id"), o.at("element"), boxFrom(o.at("box")), o.value("externalId", "")});
        m.standard = standardFromJson(optional(j, "standard", json::object()));
        if (const json cr = optional(j, "clashRules", nullptr); !cr.is_null()) {
            m.clashRules.barTolerance = cr.value("barTolerance", m.clashRules.barTolerance);
            m.clashRules.castInClearance = cr.value("castInClearance", m.clashRules.castInClearance);
            m.clashRules.obstructionClearance = cr.value("obstructionClearance", m.clashRules.obstructionClearance);
            for (const auto& a : optional(cr, "approved", json::array()))
                m.clashRules.approved.push_back({a.at("key"), a.value("note", "")});
            m.clashRules.previousKeys = optional(cr, "previousKeys", json::array()).get<std::vector<std::string>>();
        }
        return m;
    } catch (const json::exception& e) {
        throw FormatError(std::string("Invalid model JSON: ") + e.what());
    }
}

std::string modelToJson(const Model& m) {
    json j{{"schema", kModelSchema}, {"units", "mm"}};
    j["elements"] = json::array();
    for (const auto& e : m.elements) {
        json ej{{"id", e.id}, {"kind", toString(e.kind)}, {"box", box(e.box)}, {"externalId", e.externalId}};
        if (!e.shape.empty()) ej["pieces"] = piecesJson(e.shape);
        if (!e.typeName.empty()) ej["typeName"] = e.typeName;
        if (!e.predefinedType.empty()) ej["predefinedType"] = e.predefinedType;
        if (!e.systemTag.empty()) ej["systemTag"] = e.systemTag;
        j["elements"].push_back(ej);
    }
    j["pourRecipe"] = json::array();
    for (const auto& op : m.pourRecipe) j["pourRecipe"].push_back(opToJson(op));
    j["columns"] = json::array();
    for (const auto& c : m.columns) j["columns"].push_back(columnToJson(c));
    j["beams"] = json::array();
    for (const auto& b : m.beams) j["beams"].push_back(beamToJson(b));
    j["slabs"] = json::array();
    for (const auto& s : m.slabs) j["slabs"].push_back(slabToJson(s));
    j["walls"] = json::array();
    for (const auto& w : m.walls) j["walls"].push_back(wallToJson(w));
    j["pileCaps"] = json::array();
    for (const auto& c : m.pileCaps) j["pileCaps"].push_back(pileCapToJson(c));
    j["piles"] = json::array();
    for (const auto& p : m.piles) j["piles"].push_back(pileToJson(p));
    j["systemMappings"] = json::array();
    for (const auto& r : m.systemMappings) j["systemMappings"].push_back({{"pattern", r.pattern}, {"target", r.target}});
    j["detailGroups"] = json::array();
    for (const auto& g : m.detailGroups)
        j["detailGroups"].push_back({{"id", g.id}, {"name", g.name}, {"members", g.memberIds}});
    j["castIns"] = json::array();
    for (const auto& c : m.castIns) {
        json cj{{"id", c.id}, {"type", toString(c.type)}, {"box", box(c.envelope)},
                {"description", c.description}, {"externalId", c.externalId}};
        if (c.pourOverridden) cj["pour"] = c.pourId;
        j["castIns"].push_back(cj);
    }
    j["zones"] = json::array();
    for (const auto& z : m.zones)
        j["zones"].push_back({{"id", z.id},
                              {"member", z.memberId},
                              {"layer", z.layer},
                              {"mode", toString(z.mode)},
                              {"bar", matToJson(z.mat)},
                              {"region", box(z.region)},
                              {"priority", z.priority},
                              {"name", z.name},
                              {"externalId", z.externalId}});
    j["obstructions"] = json::array();
    for (const auto& o : m.obstructions) {
        json oj{{"id", o.id},           {"discipline", toString(o.discipline)}, {"box", box(o.box)},
                {"description", o.description}, {"externalId", o.externalId},  {"source", o.source}};
        if (!o.shape.empty()) oj["pieces"] = piecesJson(o.shape);
        j["obstructions"].push_back(oj);
    }
    j["junctions"] = json::array();
    for (const auto& o : m.junctions) j["junctions"].push_back({{"members", {o.a, o.b}}, {"primary", o.primary}});
    j["barOverrides"] = json::array();
    for (const auto& o : m.barOverrides) {
        json oj{{"bar", o.barId}, {"edit", toString(o.edit)}, {"note", o.note}};
        if (o.edit == BarEdit::Move) oj["offset"] = vec(o.offset);
        if (o.edit == BarEdit::Diameter) oj["dia"] = o.dia;
        j["barOverrides"].push_back(oj);
    }
    json approved = json::array();
    for (const auto& a : m.clashRules.approved) approved.push_back({{"key", a.key}, {"note", a.note}});
    j["clashRules"] = {{"barTolerance", m.clashRules.barTolerance},
                       {"castInClearance", m.clashRules.castInClearance},
                       {"obstructionClearance", m.clashRules.obstructionClearance},
                       {"approved", approved},
                       {"previousKeys", m.clashRules.previousKeys}};
    j["openings"] = json::array();
    for (const auto& o : m.openings)
        j["openings"].push_back(
            {{"id", o.id}, {"element", o.elementId}, {"box", box(o.box)}, {"externalId", o.externalId}});
    j["standard"] = standardToJson(m.standard);
    return j.dump(2);
}

io::PresentationSettings presentationFromJson(const std::string& text) {
    try {
        const json j = json::parse(text);
        io::PresentationSettings p;
        const json pj = optional(j, "presentation", json::object());
        auto style = [](const json& v) {
            const auto s = io::parsePresentationStyle(v.get<std::string>());
            if (!s) throw FormatError("Unknown presentation style: " + v.get<std::string>());
            return *s;
        };
        if (pj.contains("project")) p.project = style(pj["project"]);
        for (auto [key, target] : {std::pair{"sheets", &p.sheets}, std::pair{"views", &p.views},
                                   std::pair{"members", &p.members}}) {
            // Bind to a local: iterating items() of a temporary would dangle.
            const json section = optional(pj, key, json::object());
            for (const auto& [id, v] : section.items()) (*target)[id] = style(v);
        }
        return p;
    } catch (const json::exception& e) {
        throw FormatError(std::string("Invalid presentation JSON: ") + e.what());
    }
}

std::string withPresentation(const std::string& modelJson, const io::PresentationSettings& p) {
    json j = json::parse(modelJson);
    json pj{{"project", io::toString(p.project)}};
    for (auto [key, source] : {std::pair{"sheets", &p.sheets}, std::pair{"views", &p.views},
                               std::pair{"members", &p.members}}) {
        pj[key] = json::object();
        for (const auto& [id, s] : *source) pj[key][id] = io::toString(s);
    }
    j["presentation"] = pj;
    return j.dump(2);
}

namespace {

// FNV-1a 64 of a canonical text, as 16 hex digits: stable signatures for hosts to compare.
std::string signatureOf(const std::string& text) {
    std::uint64_t h = 14695981039346656037ull;
    for (const unsigned char c : text) {
        h ^= c;
        h *= 1099511628211ull;
    }
    std::ostringstream hex;
    hex << std::hex << std::setw(16) << std::setfill('0') << h;
    return hex.str();
}

}  // namespace

std::string barSignature(const Bar& b) {
    std::ostringstream text;
    text << b.dia << '|' << toString(b.role) << '|' << b.hostPourId << '|' << b.sourceElementId;
    for (const auto& p : b.path)
        text << '|' << std::llround(p.x * 10) << ',' << std::llround(p.y * 10) << ',' << std::llround(p.z * 10);
    return signatureOf(text.str());
}

std::string cutsSignature(const std::vector<hosting::ElementCut>& cuts) {
    std::ostringstream text;
    auto mm = [&](const Vec3& v) { text << std::llround(v.x) << ',' << std::llround(v.y) << ',' << std::llround(v.z); };
    for (const auto& c : cuts) {
        if (c.plane.tilted)
            text << 'T' << std::llround(c.plane.tilted->normal.x * 1e6) << ',' << std::llround(c.plane.tilted->normal.y * 1e6)
                 << ',' << std::llround(c.plane.tilted->normal.z * 1e6) << '@' << std::llround(c.plane.tilted->offset * 10)
                 << ':';
        else
            text << static_cast<int>(c.plane.axis) << '@' << std::llround(c.plane.value * 10) << ':';
        mm(c.extent.min);
        text << '/';
        mm(c.extent.max);
        text << '|';
    }
    return signatureOf(text.str());
}

std::vector<std::string> openFindingKeysFromResult(const std::string& text) {
    try {
        const json j = json::parse(text);
        return optional(j, "openFindingKeys", json::array()).get<std::vector<std::string>>();
    } catch (const json::exception& e) {
        throw FormatError(std::string("Invalid result JSON: ") + e.what());
    }
}

std::optional<io::DrawingSet> drawingSetFromJson(const std::string& text) {
    try {
        const json j = json::parse(text);
        const json dj = optional(j, "drawings", nullptr);
        if (dj.is_null()) return std::nullopt;
        io::DrawingSet set;
        for (const auto& sj : optional(dj, "sheets", json::array())) {
            io::SheetDef sheet{sj.at("id"), sj.value("title", sj.at("id").get<std::string>()), {},
                               sj.value("size", ""), sj.value("revision", "")};
            if (!sheet.size.empty() && !io::paperSize(sheet.size))
                throw FormatError("Unknown sheet size: " + sheet.size + " (A0, A1, A2, A3, A4)");
            for (const auto& vj : optional(sj, "views", json::array())) {
                const std::string kind = vj.at("kind");
                const auto k = io::parseViewKind(kind);
                if (!k)
                    throw FormatError("Unknown view kind: " + kind +
                                      " (PourView, ColumnElevation, BeamElevation, WallElevation, Section, SlabPlan)");
                io::ViewDef v{vj.at("id"), *k, vj.at("target")};
                if (vj.contains("at")) v.at = vj.at("at").get<double>();
                if (vj.contains("mat")) {
                    const std::string mat = vj.at("mat");
                    const auto m = io::parseSlabMat(mat);
                    if (!m) throw FormatError("Unknown slab mat: " + mat + " (Bottom, Top)");
                    v.mat = *m;
                }
                if (vj.contains("face")) {
                    const std::string face = vj.at("face");
                    const auto f = io::parseWallFace(face);
                    if (!f) throw FormatError("Unknown wall face: " + face + " (Near, Far)");
                    v.face = *f;
                }
                sheet.views.push_back(std::move(v));
            }
            set.sheets.push_back(std::move(sheet));
        }
        if (const json tb = optional(dj, "titleBlock", nullptr); !tb.is_null())
            set.titleBlock = {tb.value("company", ""), tb.value("project", ""), tb.value("drawnBy", ""),
                              tb.value("checkedBy", ""), tb.value("date", ""),  tb.value("revision", ""),
                              tb.value("status", "")};
        return set;
    } catch (const json::exception& e) {
        throw FormatError(std::string("Invalid drawings JSON: ") + e.what());
    }
}

json titleBlockJson(const io::TitleBlock& tb) {
    return {{"company", tb.company}, {"project", tb.project}, {"drawnBy", tb.drawnBy}, {"checkedBy", tb.checkedBy},
            {"date", tb.date},       {"revision", tb.revision}, {"status", tb.status}};
}

std::string withDrawingSet(const std::string& modelJson, const io::DrawingSet& set) {
    json j = json::parse(modelJson);
    json sheets = json::array();
    for (const auto& s : set.sheets) {
        json views = json::array();
        for (const auto& v : s.views) {
            json vj = {{"id", v.id}, {"kind", io::toString(v.kind)}, {"target", v.target}};
            if (v.at) vj["at"] = *v.at;
            if (v.kind == io::ViewKind::SlabPlan) vj["mat"] = io::toString(v.mat);
            if (v.kind == io::ViewKind::WallElevation && v.face == io::WallFace::Far) vj["face"] = io::toString(v.face);
            views.push_back(std::move(vj));
        }
        json sj = {{"id", s.id}, {"title", s.title}, {"views", views}};
        if (!s.size.empty()) sj["size"] = s.size;
        if (!s.revision.empty()) sj["revision"] = s.revision;
        sheets.push_back(std::move(sj));
    }
    j["drawings"] = {{"sheets", sheets}, {"titleBlock", titleBlockJson(set.titleBlock)}};
    return j.dump(2);
}

std::string resultToJson(const DetailingRun& run, const Model& model) {
    return resultToJson(run, model, io::defaultDrawingSet(run, model), {});
}

std::string resultToJson(const DetailingRun& run, const Model& model, const io::DrawingSet& drawings,
                         const io::PresentationSettings& presentation) {
    std::set<const Bar*> representatives;
    std::map<const Bar*, json> rangeOf;  // representative -> its set's range (sets of 2+)
    {
        std::vector<const Bar*> all;
        for (const auto& b : run.bars) all.push_back(&b);
        for (const auto& set : io::typicalSets(all)) {
            representatives.insert(set.front());
            if (set.size() < 2) continue;
            int n = 0;
            for (const auto* b : set) n += b->count;
            rangeOf[set.front()] = {{"count", n},
                                    {"from", vec(io::barMidpoint(*set.front()))},
                                    {"to", vec(io::barMidpoint(*set.back()))}};
        }
    }
    std::map<std::string, std::string> externalOf;
    for (const auto& e : run.elements) externalOf[e.id] = e.externalId;

    json j{{"schema", kResultSchema}, {"units", "mm"}};
    j["pours"] = json::array();
    for (const auto& p : run.pours) {
        json boxes = json::array(), pieces = json::array();
        for (const auto& piece : p.solid.pieces()) {
            boxes.push_back(box(piece.bounds()));
            pieces.push_back(pieceJson(piece));
        }
        json inter = json::array();
        for (const auto& pi : hosting::interactions(p.id, run.pours, run.bars))
            inter.push_back({{"pour", pi.pourId}, {"touches", pi.touches}, {"barsOut", pi.barsOut},
                             {"barsIn", pi.barsIn}});
        j["pours"].push_back({{"id", p.id}, {"name", p.name}, {"sequence", p.sequence},
                              {"kind", toString(p.kind)}, {"sourceElements", p.sourceElements},
                              {"boxes", boxes}, {"interactions", inter}});
        if (!p.solid.isBoxes()) j["pours"].back()["pieces"] = pieces;
    }
    j["bars"] = json::array();
    for (const auto& b : run.bars) {
        json path = json::array();
        for (const auto& v : b.path) path.push_back(vec(v));
        json proj = json::array();
        for (const auto& [pid, len] : b.projections) proj.push_back({{"pour", pid}, {"length", len}});
        const auto& d = b.shape.dims;
        j["bars"].push_back({
            {"id", b.id},
            {"mark", b.mark},
            {"member", b.memberId},
            {"role", toString(b.role)},
            {"dia", b.dia},
            {"count", b.count},
            {"shape", {{"code", b.shape.code}, {"A", d[0]}, {"B", d[1]}, {"C", d[2]}, {"D", d[3]}, {"E", d[4]}}},
            {"length", bs8666::totalLength(b.shape, b.dia)},
            {"path", path},
            {"hostPour", b.hostPourId},
            {"pours", b.pours},
            {"projections", proj},
            {"exportHost", {{"elementId", b.sourceElementId}, {"externalId", externalOf[b.sourceElementId]}}},
            {"typical", representatives.count(&b) > 0},
            {"signature", barSignature(b)},
        });
        if (const auto r = rangeOf.find(&b); r != rangeOf.end()) j["bars"].back()["range"] = r->second;
        if (b.userEdited) j["bars"].back()["edited"] = true;
    }
    j["partCuts"] = json::array();
    for (const auto& e : run.elements) {
        const auto cuts = hosting::elementCuts(e, run.pours);
        if (cuts.empty()) continue;
        json cj = json::array();
        for (const auto& c : cuts) {
            if (c.plane.tilted)
                cj.push_back({{"axis", "tilted"}, {"plane", planeJson(*c.plane.tilted)}, {"extent", box(c.extent)}});
            else
                cj.push_back({{"axis", axisName(c.plane.axis)}, {"at", c.plane.value}, {"extent", box(c.extent)}});
        }
        j["partCuts"].push_back({{"element", e.id},
                                 {"externalId", e.externalId},
                                 {"box", box(e.box)},
                                 {"cuts", cj},
                                 {"signature", cutsSignature(cuts)}});
    }
    j["castIns"] = json::array();
    for (const auto& c : run.castIns)
        j["castIns"].push_back({{"id", c.id}, {"type", toString(c.type)}, {"box", box(c.envelope)},
                                {"description", c.description}, {"externalId", c.externalId}, {"pour", c.pourId}});
    j["openFindingKeys"] = checks::openFindingKeys(run.issues);
    j["issues"] = json::array();
    for (const auto& i : run.issues) {
        json ij = {{"severity", toString(i.severity)}, {"member", i.memberId}, {"message", i.message}};
        if (!i.barIds.empty()) ij["bars"] = i.barIds;
        if (i.at) ij["at"] = vec(*i.at);
        if (!i.key.empty()) ij["key"] = i.key;
        if (i.status != FindingStatus::None) ij["status"] = toString(i.status);
        j["issues"].push_back(std::move(ij));
    }
    j["schedule"] = json::array();
    for (const auto& r : io::buildSchedule(run, model.standard.lengthRounding))
        j["schedule"].push_back({{"pourSequence", r.pourSequence}, {"pour", r.pourId}, {"member", r.memberId},
                                 {"mark", r.mark}, {"typeAndSize", r.typeAndSize},
                                 {"numberOfMembers", r.numberOfMembers}, {"numberInEach", r.numberInEach},
                                 {"totalNumber", r.totalNumber}, {"length", r.length},
                                 {"shapeCode", r.shapeCode}, {"dims", r.dims}, {"massKg", r.massKg}});
    j["systems"] = json::array();
    for (const auto& sm : run.systems) {
        json sj{{"element", sm.elementId}, {"externalId", externalOf[sm.elementId]},
                {"system", systems::systemOf(sm.role)}, {"role", toString(sm.role)},
                {"recognisedBy", systems::toString(sm.by)}, {"why", sm.why}};
        if (!sm.instance.empty()) sj["instance"] = sm.instance;
        j["systems"].push_back(std::move(sj));
    }
    j["members"] = json::object();
    for (const auto& [id, s] : run.members)
        j["members"][id] = {{"lapLength", s.lapLength}, {"spliceLevels", s.spliceLevels}};

    json sheets = json::array();
    for (const auto& s : drawings.sheets) {
        json views = json::array();
        for (const auto& v : s.views) {
            const auto region = io::viewRegion(v, run, model);
            if (!region) continue;  // unknown target (validateDrawingSet reports it)
            views.push_back({{"id", v.id},
                             {"kind", io::toString(v.kind)},
                             {"target", v.target},
                             {"style", io::toString(io::resolveStyle(presentation, {v.id, s.id}, ""))},
                             {"lookAlong", region->lookAlong == Axis::X   ? "X"
                                           : region->lookAlong == Axis::Y ? "Y"
                                                                          : "Z"},
                             {"fromHigh", region->fromHigh},
                             {"box", box(region->box)}});
        }
        json sj = {{"id", s.id},
                   {"title", s.title},
                   {"style", io::toString(io::resolveStyle(presentation, {"", s.id}, ""))},
                   {"views", views}};
        // Paper sheets: size, scale and where each view goes (mm from the sheet's top left).
        if (const auto lay = io::sheetLayout(run, model, s, presentation)) {
            sj["size"] = lay->paper.name;
            sj["paper"] = {lay->paper.width, lay->paper.height};
            sj["scale"] = lay->scale;
            sj["revision"] = s.revision.empty() ? drawings.titleBlock.revision : s.revision;
            for (auto& vj : sj["views"])
                for (const auto& p : lay->views)
                    if (p.id == vj["id"].get<std::string>()) vj["place"] = {{"x", p.x}, {"y", p.y}, {"width", p.width}, {"height", p.height}};
        }
        sheets.push_back(std::move(sj));
    }
    j["drawings"] = {{"sheets", sheets}, {"titleBlock", titleBlockJson(drawings.titleBlock)}};
    j["memberStyles"] = json::object();
    for (const auto& [id, st] : presentation.members) j["memberStyles"][id] = io::toString(st);
    return j.dump(2);
}

std::string runFromJson(const std::string& modelJson, const Logger& log) {
    const Model m = [&] {
        const LogStage stage(log, "read model");
        log.debug(stage.name(), std::to_string(modelJson.size()) + " bytes");
        return normalised(modelFromJson(modelJson));
    }();
    const DetailingRun run = runDetailing(m, log);
    const LogStage stage(log, "write result");
    const auto saved = drawingSetFromJson(modelJson);
    return resultToJson(run, m, saved ? *saved : io::defaultDrawingSet(run, m), presentationFromJson(modelJson));
}

std::string proposePoursFromJson(const std::string& modelJson, const Logger& log) {
    const Model m = [&] {
        const LogStage stage(log, "read model");
        return modelFromJson(modelJson);
    }();
    const auto recipe = proposePours(m, log);
    json out = {{"schema", kRecipeSchema}, {"pourRecipe", json::array()}};
    for (const auto& op : recipe) out["pourRecipe"].push_back(opToJson(op));
    return out.dump();
}

std::string logToJson(const std::vector<LogRecord>& records) {
    json out = {{"schema", kLogSchema}, {"records", json::array()}};
    for (const auto& r : records) {
        json j = {{"level", std::string(toString(r.level))}, {"stage", r.stage}, {"message", r.message}};
        if (r.durationMs) j["ms"] = std::round(*r.durationMs * 10) / 10;
        out["records"].push_back(std::move(j));
    }
    return out.dump();
}

}  // namespace rcd::exchange
