#pragma once
// Core data model. The key idea: a bar's host is the POUR it is cast in,
// not the element (column, slab...) it was generated for.
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "rcd/geometry.hpp"

namespace rcd {

enum class PourKind {
    Foundation,  // bases, pile caps
    Vertical,    // column / wall lifts
    Horizontal,  // slabs, beams (and the column heads cast with them)
};

const char* toString(PourKind k);

enum class ElementKind { Foundation, Pad, Column, Wall, Beam, Slab };
const char* toString(ElementKind k);
PourKind defaultPourKind(ElementKind k);

// The part an element plays in a standard construction system (systems/recognition.hpp).
enum class SystemRole { None, PileCap, Pile, GroundBeam, LiftPitWall, LiftPitBase };
const char* toString(SystemRole r);
// "PileCap", "Pile", "GroundBeam", "LiftPitWall", "LiftPitBase", "None" (case-insensitive).
std::optional<SystemRole> systemRoleFrom(const std::string& name);

// A concrete element as imported (IFC / Revit). It only contributes concrete;
// it never owns bars.
struct ConcreteElement {
    std::string id;
    ElementKind kind = ElementKind::Column;
    Box3 box;                // bounds (the whole element when `shape` is empty)
    std::string externalId;  // Revit UniqueId / IFC GlobalId, for round-tripping
    Solid shape{};           // real shape as convex pieces (sloped, round, polygonal); empty = box
    // What the host knows about it, for recognising construction systems:
    std::string typeName{};        // Revit "Family: Type" / IFC type or ObjectType name
    std::string predefinedType{};  // IFC PredefinedType (PILE_CAP, FOOTING_BEAM, ...; PILE for IfcPile)
    std::string systemTag{};       // the user's tag: a SystemRole name, or "None" to opt out
    Solid solid() const { return shape.empty() ? Solid({Piece(box)}) : shape; }
};

// A company's type-name mapping row: elements whose typeName matches `pattern` (case-insensitive,
// `*` any text) are `target`: a SystemRole name, or a system ("PiledFoundation", "LiftPit") whose
// role follows from the element's kind and shape.
struct TypeMapping {
    std::string pattern;
    std::string target;
};

// A pour is a volume of concrete cast in one go: the HOST for bars.
// Users build pours by combining elements and/or cutting them with break planes
// (see hosting::PourBuilder). Its faces are the construction joints.
// Where pours overlap (junction concrete), the earlier pour owns the overlap.
struct Pour {
    std::string id;
    std::string name;
    int sequence = 0;  // casting order: lower is cast earlier
    PourKind kind = PourKind::Vertical;
    Solid solid;
    std::vector<std::string> sourceElements;  // provenance
};

// How the user built the pours, replayable on re-import so pours survive model changes.
struct SplitOp {
    std::string pour;
    BreakPlane plane;
    std::string low, high;  // ids of the -ve / +ve side
};
struct CombineOp {
    std::vector<std::string> pours;
    std::string id;
    std::optional<PourKind> kind;
};
struct RenameOp {
    std::string pour, name;
};
struct SequenceOp {
    std::string pour;
    int sequence = 0;
};
struct KindOp {
    std::string pour;
    PourKind kind = PourKind::Vertical;
};
using PourOp = std::variant<SplitOp, CombineOp, RenameOp, SequenceOp, KindOp>;

// A logical member. Geometry only; it does NOT own any bars.
struct Column {
    std::string id;
    std::string elementId;  // concrete element it was derived from (export host tie-break)
    double x = 0, y = 0;  // plan centre (mm)
    double b = 400;       // size along x (mm)
    double h = 400;       // size along y (mm)
    double zBase = 0;     // top of the element it sits on (mm)
    double zTop = 3000;   // top of concrete (mm)
    double diameter = 0;  // > 0: circular section of this diameter (b and h are then its bounds)
    bool round() const { return diameter > 0; }
};

struct ColumnDesign {
    int barDia = 20;     // main bar diameter (mm)
    int barsAlongB = 2;  // bars on each face parallel to b, including corners
    int barsAlongH = 2;  // bars on each face parallel to h, including corners
    int barCount = 6;    // round columns: bars equally spaced round the circle
    int linkDia = 8;
    double cover = 40;   // nominal cover to links (mm)
    int fck = 32;        // MPa
    int fyk = 500;       // MPa
};

// Company standard / user preferences that are not code requirements.
struct DetailingStandard {
    double lapRounding = 25;            // round lap lengths up to this (mm)
    double lengthRounding = 5;          // round scheduled lengths up to this (mm)
    double foundationBottomCover = 75;  // mm
    double foundationMatAllowance = 40; // depth of bottom mat under the starter foot (mm)
    double starterFootMin = 300;        // mm
    double starterFootFactor = 12;      // x bar diameter
    double firstLinkOffset = 50;        // first link above a joint (mm)
    double stockLength = 12000;         // max bar length before a warning (mm)
    bool openingDiagonals = true;       // diagonal bars at opening corners (good practice, not EC2)
    bool wallOpeningUBars = true;       // U-bars round wall openings, lapping the cut bars (good practice)
    bool wallCornerUBars = false;       // L corners: straight horizontals + a U-bar per level, not L-bars
    bool autoResolveClashes = true;     // nudge links / step bars clear of clashes (detailing/clash_resolver)
    double maxLinkShift = 50;           // largest automatic link nudge (mm)
    bool crankClashes = true;           // step straight bars with a local crank, not a whole-bar move
    double crankSlope = 6;              // crank run per unit offset (1 in 6)
    double maxCastInShift = 100;        // largest automatic move of a bar clear of a cast-in (mm)
    double kickerHeight = 75;           // proposed pours: kicker above each floor / base (mm; 0 = none)
    double maxWallLift = 3500;          // proposed pours: longest wall lift (mm)
    bool liftPitCornerUBars = true;     // lift pit walls: U-bars at the corners (wallCornerUBars for them)
    double liftPitMaxPlan = 5000;       // geometry: a box of walls this size or smaller (outside, mm) is a lift pit
    double liftPitMaxDepth = 2500;      // ... with walls no taller than this above the base (taller: a core, not a pit)
};

struct BarShape {
    std::string code;                // BS 8666 shape code, e.g. "00", "11", "51"
    std::array<double, 5> dims{};    // A..E (mm), external dimensions
};

enum class BarRole { Main, Starter, Link };
const char* toString(BarRole r);

struct Bar {
    std::string id;
    std::string memberId;
    BarRole role = BarRole::Main;
    int dia = 0;
    std::vector<Vec3> path;   // centreline
    BarShape shape;
    int count = 1;            // identical bars represented by this one (links)

    // Filled by hosting:
    std::string hostPourId;               // pour it is cast in
    std::vector<std::string> pours;       // all pours it passes through
    bool hostOverridden = false;
    double projection = 0;                // total length in later pours (mm)
    std::string projectsInto;             // first later pour it projects into
    std::string sourceElementId;          // element to host it on in Revit/IFC export
    std::vector<std::pair<std::string, double>> projections;  // per later pour, in order

    // Set by detailing::applyOverrides: the engineer moved or resized it in the host app,
    // so the clash resolver leaves it where it is.
    bool userEdited = false;

    // Filled by scheduling:
    std::string mark;
};

// Items cast into the concrete (not rebar): base plates, holding-down bolts, anchors,
// sleeves, ducts. Like bars, each belongs to the pour it is cast in.
enum class CastInType { BasePlate, HoldingDownBolt, Anchor, Sleeve, Duct, Other };
const char* toString(CastInType t);

struct CastInItem {
    std::string id;
    CastInType type = CastInType::Other;
    Box3 envelope;               // bounding volume (mm)
    std::string description;
    std::string externalId;      // Revit UniqueId / IFC GlobalId

    // Filled by hosting (or set by the user with pourOverridden):
    std::string pourId;
    bool pourOverridden = false;
};

// Another discipline's element the bars must keep clear of: services (MEP), steelwork,
// precast units. Read from linked models (Revit links, IFC); never detailed or hosted.
enum class Discipline { Mep, Steel, Precast, Other };
const char* toString(Discipline d);

struct Obstruction {
    std::string id;
    Discipline discipline = Discipline::Other;
    Box3 box;                // bounds (the whole obstruction when `shape` is empty)
    std::string description;
    std::string externalId;  // GUID in the linked model
    std::string source;      // the linked model / file it came from
    Solid shape{};           // real shape as convex pieces; empty = box
    Solid solid() const { return shape.empty() ? Solid({Piece(box)}) : shape; }
};

enum class Severity { Info, Warning, Error };
const char* toString(Severity s);

// A clash / cover finding compared with the last run (see checks::trackFindings).
enum class FindingStatus { None, New, Active, Resolved };
const char* toString(FindingStatus s);

struct Issue {
    Severity severity = Severity::Info;
    std::string memberId;
    std::string message;
    // Where a check found it, so views and host apps can highlight it (clashes, cover):
    std::vector<std::string> barIds{};  // the bars involved (a clash: both)
    std::optional<Vec3> at{};           // the worst location (mm)
    // Stable id of a clash / cover finding ("bar:<mark>|<mark>", "castin:<item>|<mark>",
    // "cover:<mark>", "outside:<mark>"): what an approval refers to. Empty for other issues.
    std::string key{};
    FindingStatus status = FindingStatus::None;
};

struct ColumnInput {
    Column column;
    ColumnDesign design;
};

struct BarLayer {
    int count = 2;
    int dia = 16;
};

// Beam design from the engineer's calcs. Geometry comes from the beam's element.
struct BeamDesign {
    BarLayer bottom{3, 20};
    BarLayer top{2, 16};
    int linkDia = 8;
    double linkSpacing = 200;  // mm, capped at EC2 0.75 d
    double cover = 30;         // nominal cover to links
    int fck = 32;
    int fyk = 500;
};

// A layer of bars at a spacing (slab mats, wall faces). spacing 0 = no layer.
struct BarMat {
    int dia = 12;
    double spacing = 200;  // mm
};

// Slab design. B1/T1 span along X (outer layers), B2/T2 along Y (inner layers).
struct SlabDesign {
    BarMat b1{12, 200}, b2{12, 200};
    BarMat t1{12, 200}, t2{12, 200};
    double coverBottom = 25, coverTop = 25;
    bool freeEdgeUBars = true;  // U-bars along unsupported edges (EC2 9.3.1.4)
    int fck = 32;
    int fyk = 500;
};

// A user detailing zone (detailing/zones.hpp): a region where one slab layer is detailed
// differently from the member's design.
//  * Replace: across the region's band (its extent square to the layer's bars) the layer uses
//    `mat` for the bars' full length (column / middle strips).
//  * Add: extra `mat.dia` bars between the layer's bars, about every `mat.spacing`, over the
//    region only (e.g. top steel over a support).
// Where zones of one layer overlap, the higher `priority` wins (equal: the first listed).
enum class ZoneMode { Replace, Add };
const char* toString(ZoneMode m);

struct DetailingZone {
    std::string id;
    std::string memberId;  // empty: every slab whose element the region overlaps
    std::string layer;     // B1, B2, T1, T2
    ZoneMode mode = ZoneMode::Replace;
    BarMat mat;
    Box3 region;           // overlaps the slab; its plan extents bound the zone
    int priority = 0;
    std::string name;
    std::string externalId;
};

struct SlabInput {
    std::string id;
    std::string elementId;  // geometry from the element's box
    SlabDesign design;
    bool designDefault = false;  // host had no design: a construction system's design replaces it
};

// Wall design: same bars on both faces. Horizontal bars outside the verticals (EC2 9.6.3(1)).
struct WallDesign {
    BarMat vertical{12, 200};
    BarMat horizontal{10, 200};
    double cover = 30;
    int fck = 32;
    int fyk = 500;
};

struct WallInput {
    std::string id;
    std::string elementId;  // geometry from the element's box (length along the longer plan side)
    WallDesign design;
    // One straight leg of a wall element that is not straight (an L or T in one element): the
    // leg's box replaces the element's. Set by `normalised`, not by hosts.
    std::optional<Box3> leg{};
    bool designDefault = false;  // host had no design: a construction system's design replaces it
};

struct BeamInput {
    std::string id;
    std::string elementId;  // its concrete element (axis-aligned box: span along the longer plan side)
    BeamDesign design;
    // The host had no design for it (defaults): a construction system's design replaces it.
    bool designDefault = false;
};

// Pile cap design. Bottom mat: U-bars, legs up the faces (B1 along X, B2 along Y on top of it);
// top mat straight (T1 along X over T2); horizontal U-bars round the sides between the mats.
// Spacing 0 = no layer.
struct PileCapDesign {
    BarMat bottom{20, 150};
    BarMat top{16, 200};
    BarMat sides{12, 200};
    double cover = 75;  // to the outermost bars, every face
    int fck = 32;
    int fyk = 500;
};

struct PileCapInput {
    std::string id;
    std::string elementId;  // the cap's element; pieces hanging below its top body are piles
    PileCapDesign design;
    bool designDefault = false;
};

// Pile projection bars: the top of the pile's cage, lapped into the cap above.
struct PileDesign {
    int barCount = 6;
    int barDia = 16;
    double cover = 75;
    double projection = 0;  // above the pile head (mm); 0 = anchorage lb,rqd at fyd, good bond (EC2 8.4.3)
    int fck = 32;
    int fyk = 500;
};

struct PileInput {
    std::string id;
    std::string elementId;
    PileDesign design;
    // The pile's own body when it is part of another element (a cap family with nested piles):
    // set by `normalised`, not by hosts.
    std::optional<Box3> body{};
    bool designDefault = false;
};

// A detail group: members detailed as one (shared marks, "No. of mbrs" on the BBS),
// e.g. 12 identical pads or columns. Independent of pours: members can be cast at
// different times. A member is in at most one group.
struct DetailGroup {
    std::string id;  // also the mark prefix, e.g. "PC1" -> PC1/01
    std::string name;
    std::vector<std::string> memberIds;
};

// What the user owns: elements, how they cut them into pours, members, groups, standards.
// Pours themselves are derived (hosting::buildPours) so they are rebuilt on re-import.
// A hole through a wall or slab (doors, windows, risers). Bars stop at it and trimmers
// replace the bars it cuts.
struct Opening {
    std::string id;
    std::string elementId;  // the wall or slab element it passes through
    Box3 box;
    std::string externalId;  // Revit UniqueId / IFC GlobalId
};

// User override at a junction of two members: which one is primary (beams: the primary
// beam; walls: the through wall, the other being the stem). Replaces the automatic choice.
struct JunctionOverride {
    std::string a, b;     // member ids
    std::string primary;  // a or b
};

// An engineer's edit to a generated bar, read back from the host app (Revit) and applied
// on every later run, so re-detailing keeps it. Matched by bar id.
enum class BarEdit { Remove, Move, Diameter };
const char* toString(BarEdit e);

struct BarOverride {
    std::string barId;
    BarEdit edit = BarEdit::Move;
    Vec3 offset{};      // Move: translation of the whole bar (mm)
    int dia = 0;        // Diameter: the new size (mm)
    std::string note;   // who / why
};

// A finding the engineer has accepted (e.g. a bar touching a sleeve by design).
struct ApprovedClash {
    std::string key;   // Issue::key
    std::string note;  // why, by whom
};

// Project clash rules: tolerances and approvals. Kept with the pour recipe.
struct ClashRules {
    double barTolerance = 0.5;     // overlap below which two bars count as touching (mm)
    double castInClearance = 0;    // clearance from bar surface to cast-in items (mm)
    double obstructionClearance = 0;  // clearance from bar surface to obstructions (mm)
    std::vector<ApprovedClash> approved;
    // Keys of the findings still open after the last run, written back by the host (Revit,
    // CLI --previous) so this run can mark findings new / active and list the resolved ones.
    std::vector<std::string> previousKeys;
};

struct Model {
    std::vector<ConcreteElement> elements;
    std::vector<PourOp> pourRecipe;
    std::vector<ColumnInput> columns;
    std::vector<BeamInput> beams;
    std::vector<SlabInput> slabs;
    std::vector<WallInput> walls;
    std::vector<PileCapInput> pileCaps;
    std::vector<PileInput> piles;
    std::vector<TypeMapping> systemMappings;  // the company's type-name mapping table (first match wins)
    std::vector<DetailGroup> detailGroups;
    std::vector<CastInItem> castIns;
    std::vector<Obstruction> obstructions;
    std::vector<DetailingZone> zones;
    std::vector<Opening> openings;
    std::vector<JunctionOverride> junctions;
    std::vector<BarOverride> barOverrides;
    ClashRules clashRules;
    DetailingStandard standard;
};

}  // namespace rcd
