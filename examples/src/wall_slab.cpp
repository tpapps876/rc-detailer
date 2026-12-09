#include "rcd/examples/wall_slab.hpp"

namespace rcd::examples {

Model wallSlab() {
    Model m;
    m.elements = {
        {"F1", ElementKind::Foundation, {{0, -400, -500}, {6000, 400, 0}}, ""},
        {"W1", ElementKind::Wall, {{0, -100, 0}, {6000, 100, 3000}}, ""},
        {"S1", ElementKind::Slab, {{-500, -100, 2750}, {6500, 4000, 3000}}, ""},
    };
    m.pourRecipe = {
        SplitOp{"W1", {Axis::Z, 2750}, "W1-lift", "W1-head"},
        CombineOp{{"S1", "W1-head"}, "L1", std::nullopt},
        SplitOp{"L1", {Axis::X, 2500}, "L1-bayA", "L1-bayB"},
        SequenceOp{"F1", 1},
        SequenceOp{"W1-lift", 2},
        SequenceOp{"L1-bayA", 3},
        SequenceOp{"L1-bayB", 4},
    };
    WallInput w;
    w.id = w.elementId = "W1";
    w.design.vertical = {12, 200};
    w.design.horizontal = {10, 200};
    m.walls.push_back(w);

    SlabInput s;
    s.id = s.elementId = "S1";
    s.design.b1 = {12, 200};
    s.design.b2 = {10, 200};
    s.design.t1 = {10, 200};
    s.design.t2 = {10, 200};
    m.slabs.push_back(s);
    return m;
}

}  // namespace rcd::examples
