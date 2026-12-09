#pragma once
// PourBuilder: how users make their own hosts.
//
// Starts with one pour per imported element (the Revit-like default), then the
// user reshapes them in two ways, in any order:
//   * combine(): merge elements/pours into one host (e.g. slab + column heads);
//   * split():   draw a break line / plane that cuts a host in two
//                (e.g. a construction joint at slab soffit, a pour-strip line).
// build() returns the pours in casting order and reports overlaps.
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "rcd/model.hpp"

namespace rcd::hosting {

class PourBuilder {
public:
    explicit PourBuilder(const std::vector<ConcreteElement>& elements);

    // Merges the given pours (element ids are pour ids at the start) into one new pour.
    // Kind defaults to the "most horizontal" kind of the inputs.
    const Pour& combine(const std::vector<std::string>& ids, const std::string& newId,
                        std::optional<PourKind> kind = std::nullopt);

    // Cuts a pour with a break plane. Returns {below/-ve side id, above/+ve side id}.
    // Throws if the plane does not cut the pour.
    std::pair<std::string, std::string> split(const std::string& id, BreakPlane plane,
                                              const std::string& lowId, const std::string& highId);

    // Replays one recorded user operation.
    void apply(const PourOp& op);

    void rename(const std::string& id, const std::string& name);
    void setSequence(const std::string& id, int sequence);
    void setKind(const std::string& id, PourKind kind);

    const Pour& get(const std::string& id) const;
    bool contains(const std::string& id) const;

    // Pours sorted by sequence. Pours with sequence 0 get numbered after the rest.
    std::vector<Pour> build() const;

    // Junction concrete claimed by more than one pour (owned by the earliest).
    std::vector<Issue> overlaps() const;

private:
    Pour& find(const std::string& id);
    void requireNew(const std::string& id) const;

    std::vector<Pour> pours_;
};

// Builds pours from elements by replaying the user's recipe.
std::vector<Pour> buildPours(const std::vector<ConcreteElement>& elements, const std::vector<PourOp>& recipe);

}  // namespace rcd::hosting
