#include "rcd/examples/two_storey_column.hpp"

namespace rcd::examples {

Model twoStoreyColumn() {
    Model m;
    // Concrete elements as they would come from Revit/IFC (they overlap at junctions).
    m.elements = {
        {"F1", ElementKind::Foundation, {{-900, -900, -600}, {900, 900, 0}}, ""},
        {"C1", ElementKind::Column, {{-200, -200, 0}, {200, 200, 6250}}, ""},
        {"S1", ElementKind::Slab, {{-4000, -4000, 2750}, {6000, 4000, 3000}}, ""},
        {"S2", ElementKind::Slab, {{-4000, -4000, 6000}, {6000, 4000, 6250}}, ""},
        {"GF", ElementKind::Slab, {{-4000, -4000, 0}, {6000, 4000, 200}}, ""},  // ground slab, cast round C1 later
    };

    // Cast-in items, placed in pours automatically.
    m.castIns = {
        {"SL1", CastInType::Sleeve, {{2950, -50, 2750}, {3050, 50, 3000}}, "100 dia drainage sleeve", "", "", false},
        {"AP1", CastInType::Anchor, {{-1500, -150, 6230}, {-1200, 150, 6250}}, "roof plant anchor plate", "", "", false},
        {"D1", CastInType::Duct, {{1500, -50, 50}, {3500, 50, 150}}, "ground slab cable duct", "", "", false},
    };

    // The user's pour recipe, replayed on every re-import.
    m.pourRecipe = {
        // Break planes through the column at the slab soffits and tops.
        SplitOp{"C1", {Axis::Z, 2750}, "C1-lift1", "C1-rest"},
        SplitOp{"C1-rest", {Axis::Z, 3000}, "C1-head1", "C1-rest2"},
        SplitOp{"C1-rest2", {Axis::Z, 6000}, "C1-lift2", "C1-head2"},
        // Combine each slab with the column head cast monolithically with it.
        CombineOp{{"S1", "C1-head1"}, "L1-slab", std::nullopt},
        CombineOp{{"S2", "C1-head2"}, "Roof-slab", std::nullopt},
        // Break line in plan: level 1 slab cast in two bays.
        SplitOp{"L1-slab", {Axis::X, 2000}, "L1-bayA", "L1-bayB"},

        RenameOp{"F1", "Pad base F1"},
        RenameOp{"C1-lift1", "C1 lift GF-L1"},
        RenameOp{"L1-bayA", "L1 slab bay A (incl. C1 head)"},
        RenameOp{"L1-bayB", "L1 slab bay B"},
        RenameOp{"C1-lift2", "C1 lift L1-Roof"},
        RenameOp{"Roof-slab", "Roof slab (incl. C1 head)"},
        RenameOp{"GF", "Ground slab"},

        SequenceOp{"F1", 1},
        SequenceOp{"C1-lift1", 2},
        SequenceOp{"L1-bayA", 3},
        SequenceOp{"L1-bayB", 4},
        SequenceOp{"C1-lift2", 5},
        SequenceOp{"Roof-slab", 6},
        SequenceOp{"GF", 7},  // ground slab poured late, round the column
    };

    ColumnInput c1;
    c1.column = {"C1", "C1", 0, 0, 400, 400, 0, 6250};
    c1.design.barDia = 20;
    c1.design.barsAlongB = 3;
    c1.design.barsAlongH = 3;
    c1.design.linkDia = 8;
    c1.design.cover = 40;
    c1.design.fck = 32;
    m.columns.push_back(c1);
    return m;
}

}  // namespace rcd::examples
