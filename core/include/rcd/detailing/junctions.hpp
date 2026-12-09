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
    Box3 box;            // the slab element's box
};

// Only slabs with a design are considered: the mat depth needs their bar sizes.
std::optional<SlabTopMat> slabTopMatAt(double x, double y, double topZ, const std::vector<SlabInput>& slabs,
                                       const std::vector<ConcreteElement>& elements,
                                       const std::vector<DetailingZone>& zones);

// Horizontal leg (BS 8666 dim B, before rounding) of a column or wall bar bobbed at its head into a slab.
// EC2 8.4.4(2) / Table 8.2: a bend gives lb,eq = alpha1 * lb,rqd with alpha1 = 0.7 (cd > 3 dia),
// lb,rqd at fyd (EC2 8.4.3). The leg makes up what the vertical embedment `embed` (from the
// slab soffit) does not provide, and is at least bend radius + dia + 5 dia (EC2 8.4.1, Fig. 8.1).
double headBobLeg(int dia, int fck, int fyk, double embed, bool goodBond);

// The slab flush with the top of a member's box, taken at the box's plan centre.
std::optional<SlabTopMat> slabTopMatOver(const Box3& member, const std::vector<SlabInput>& slabs,
                                         const std::vector<ConcreteElement>& elements,
                                       const std::vector<DetailingZone>& zones);

// The user's choice at the junction of members `me` and `other`: true if `me` is primary,
// false if `other` is, nullopt when no override names the pair.
std::optional<bool> primaryOverride(const std::vector<JunctionOverride>& overrides, const std::string& me,
                                    const std::string& other);

// Overrides that name unknown members or a primary outside the pair.
std::vector<Issue> checkJunctionOverrides(const Model& model);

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
