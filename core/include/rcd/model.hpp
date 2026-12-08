#pragma once
// Core data model. The key idea: a bar's host is the POUR it is cast in,
// not the element (column, slab...) it was generated for.
#include <array>
#include <string>
#include <utility>
#include <vector>

#include "rcd/geometry.hpp"

namespace rcd {

enum class PourKind {
    Foundation,  // bases, pile caps
    Vertical,    // column / wall lifts
    Horizontal,  // slabs, beams (and the column heads cast with them)
};

const char* toString(PourKind k);

enum class ElementKind { Foundation, Column, Wall, Beam, Slab };
const char* toString(ElementKind k);
PourKind defaultPourKind(ElementKind k);

// A concrete element as imported (IFC / Revit). It only contributes concrete;
// it never owns bars.
struct ConcreteElement {
    std::string id;
    ElementKind kind = ElementKind::Column;
    Box3 box;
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

// A logical member. Geometry only; it does NOT own any bars.
struct Column {
    std::string id;
    double x = 0, y = 0;  // plan centre (mm)
    double b = 400;       // size along x (mm)
    double h = 400;       // size along y (mm)
    double zBase = 0;     // top of the element it sits on (mm)
    double zTop = 3000;   // top of concrete (mm)
};

struct ColumnDesign {
    int barDia = 20;     // main bar diameter (mm)
    int barsAlongB = 2;  // bars on each face parallel to b, including corners
    int barsAlongH = 2;  // bars on each face parallel to h, including corners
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
    std::vector<std::pair<std::string, double>> projections;  // per later pour, in order

    // Filled by scheduling:
    std::string mark;
};

enum class Severity { Info, Warning, Error };
const char* toString(Severity s);

struct Issue {
    Severity severity = Severity::Info;
    std::string memberId;
    std::string message;
};

struct ColumnInput {
    Column column;
    ColumnDesign design;
};

struct Model {
    std::vector<ConcreteElement> elements;
    std::vector<Pour> pours;
    std::vector<ColumnInput> columns;
    DetailingStandard standard;

    const Pour* findPour(const std::string& id) const;
};

}  // namespace rcd
