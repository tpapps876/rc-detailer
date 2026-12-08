#include "rcd/examples/two_storey_column.hpp"

#include "rcd/hosting/pour_builder.hpp"

namespace rcd::examples {

Model twoStoreyColumn() {
    Model m;
    // Concrete elements as they would come from IFC (they overlap at junctions).
    m.elements = {
        {"F1", ElementKind::Foundation, {{-900, -900, -600}, {900, 900, 0}}},
        {"C1", ElementKind::Column, {{-200, -200, 0}, {200, 200, 6250}}},
        {"S1", ElementKind::Slab, {{-4000, -4000, 2750}, {6000, 4000, 3000}}},
        {"S2", ElementKind::Slab, {{-4000, -4000, 6000}, {6000, 4000, 6250}}},
    };

    hosting::PourBuilder pb(m.elements);
    // Break planes through the column at the slab soffits and tops.
    pb.split("C1", {Axis::Z, 2750}, "C1-lift1", "C1-rest");
    pb.split("C1-rest", {Axis::Z, 3000}, "C1-head1", "C1-rest2");
    pb.split("C1-rest2", {Axis::Z, 6000}, "C1-lift2", "C1-head2");
    // Combine each slab with the column head cast monolithically with it.
    pb.combine({"S1", "C1-head1"}, "L1-slab");
    pb.combine({"S2", "C1-head2"}, "Roof-slab");
    // Break line in plan: level 1 slab cast in two bays.
    pb.split("L1-slab", {Axis::X, 2000}, "L1-bayA", "L1-bayB");

    pb.rename("F1", "Pad base F1");
    pb.rename("C1-lift1", "C1 lift GF-L1");
    pb.rename("L1-bayA", "L1 slab bay A (incl. C1 head)");
    pb.rename("L1-bayB", "L1 slab bay B");
    pb.rename("C1-lift2", "C1 lift L1-Roof");
    pb.rename("Roof-slab", "Roof slab (incl. C1 head)");

    pb.setSequence("F1", 1);
    pb.setSequence("C1-lift1", 2);
    pb.setSequence("L1-bayA", 3);
    pb.setSequence("L1-bayB", 4);
    pb.setSequence("C1-lift2", 5);
    pb.setSequence("Roof-slab", 6);
    m.pours = pb.build();

    ColumnInput c1;
    c1.column = {"C1", 0, 0, 400, 400, 0, 6250};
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
