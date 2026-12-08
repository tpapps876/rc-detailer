#include "rcd/examples/beam_frame.hpp"

namespace rcd::examples {

Model beamFrame() {
    Model m;
    m.elements = {
        {"C1", ElementKind::Column, {{-200, -200, 0}, {200, 200, 3000}}, ""},
        {"C2", ElementKind::Column, {{5800, -200, 0}, {6200, 200, 3000}}, ""},
        {"B1", ElementKind::Beam, {{-200, -150, 2400}, {6200, 150, 3000}}, ""},
        {"S1", ElementKind::Slab, {{-1000, -3000, 2750}, {7000, 3000, 3000}}, ""},
    };
    m.pourRecipe = {
        // Column lifts stop at the beam soffit; heads are cast with the beam and slab.
        SplitOp{"C1", {Axis::Z, 2400}, "C1-lift", "C1-head"},
        SplitOp{"C2", {Axis::Z, 2400}, "C2-lift", "C2-head"},
        CombineOp{{"B1", "S1", "C1-head", "C2-head"}, "L1", std::nullopt},
        // Break line at mid-span: two bays.
        SplitOp{"L1", {Axis::X, 3000}, "L1-bayA", "L1-bayB"},
        SequenceOp{"C1-lift", 1},
        SequenceOp{"C2-lift", 2},
        SequenceOp{"L1-bayA", 3},
        SequenceOp{"L1-bayB", 4},
    };
    for (const char* id : {"C1", "C2"}) {
        ColumnInput c;
        const double x = id[1] == '1' ? 0 : 6000;
        c.column = {id, id, x, 0, 400, 400, 0, 3000};
        c.design.barsAlongB = c.design.barsAlongH = 2;
        c.design.barDia = 16;
        m.columns.push_back(c);
    }
    BeamInput b1;
    b1.id = "B1";
    b1.elementId = "B1";
    b1.design.bottom = {3, 20};
    b1.design.top = {2, 16};
    b1.design.linkDia = 8;
    b1.design.linkSpacing = 200;
    m.beams.push_back(b1);
    return m;
}

}  // namespace rcd::examples
