#pragma once
// Junctions: where one member's bars must give way to, or anchor into, another's.
// Pure geometry queries over the model; the detailers apply the results.
#include <optional>
#include <string>
#include <vector>

#include "rcd/model.hpp"

namespace rcd::detailing {

// Depth from a slab's top face to the underside of its top mat (cover + T1 + T2).
double topMatDepth(const SlabDesign& d);

// The top mat of a slab whose top face is flush with `topZ` over plan point (x, y).
struct SlabTopMat {
    std::string slabId;
    double topZ = 0;     // slab top face
    double soffitZ = 0;  // slab soffit
    double depth = 0;    // topMatDepth of the slab
};

// Only slabs with a design are considered: the mat depth needs their bar sizes.
std::optional<SlabTopMat> slabTopMatAt(double x, double y, double topZ, const std::vector<SlabInput>& slabs,
                                       const std::vector<ConcreteElement>& elements);

// A vertical edge face of a slab with nothing cast against or under it.
struct FreeEdge {
    Axis normal;  // X: edge face at x = at; Y: edge face at y = at
    double at = 0;
    bool atMax = false;  // the face is the box's max side (outward normal +)
};

// Free edges of a slab: an edge is supported when another element touches the edge
// line over at least half its length (a wall or beam under it, or a slab beyond it).
std::vector<FreeEdge> freeEdges(const ConcreteElement& slab, const std::vector<ConcreteElement>& elements);

}  // namespace rcd::detailing
