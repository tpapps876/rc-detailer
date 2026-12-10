"""Builds the test IFC fixture: the two-storey column example, as an IFC4 model.

    python make_fixture.py out.ifc

Elements are rectangular extrusions (mm project units): pad, column, two slabs,
a ground slab, plus cast-ins (anchor bolts, a sleeve proxy tagged via property set).
"""
import sys

import numpy as np
import ifcopenshell
import ifcopenshell.api


def run(cmd, f, **kw):
    return ifcopenshell.api.run(cmd, f, **kw)


def new_file(name):
    """An IFC4 file in mm with a Body context and one storey: (file, body context, storey)."""
    f = ifcopenshell.api.run("project.create_file", version="IFC4")
    project = run("root.create_entity", f, ifc_class="IfcProject", name=name)
    run("unit.assign_unit", f, length={"is_metric": True, "raw": "MILLIMETERS"})
    model = run("context.add_context", f, context_type="Model")
    body = run("context.add_context", f, context_type="Model", context_identifier="Body",
               target_view="MODEL_VIEW", parent=model)
    site = run("root.create_entity", f, ifc_class="IfcSite", name="Site")
    building = run("root.create_entity", f, ifc_class="IfcBuilding", name="Building")
    storey = run("root.create_entity", f, ifc_class="IfcBuildingStorey", name="GF")
    run("aggregate.assign_object", f, relating_object=project, products=[site])
    run("aggregate.assign_object", f, relating_object=site, products=[building])
    run("aggregate.assign_object", f, relating_object=building, products=[storey])
    return f, body, storey


def box_maker(f, body, storey):
    def box(ifc_class, name, min_mm, max_mm, predefined=None, props=None, material=None):
        """Rectangular extrusion occupying the axis-aligned box min..max (mm)."""
        e = run("root.create_entity", f, ifc_class=ifc_class, name=name, predefined_type=predefined)
        dx, dy, dz = (max_mm[i] - min_mm[i] for i in range(3))
        profile = f.create_entity("IfcRectangleProfileDef", ProfileType="AREA", XDim=dx, YDim=dy)
        rep = run("geometry.add_profile_representation", f, context=body, profile=profile, depth=dz / 1000.0)
        run("geometry.assign_representation", f, product=e, representation=rep)
        m = np.eye(4)
        m[0][3] = (min_mm[0] + max_mm[0]) / 2000.0
        m[1][3] = (min_mm[1] + max_mm[1]) / 2000.0
        m[2][3] = min_mm[2] / 1000.0
        run("geometry.edit_object_placement", f, product=e, matrix=m, is_si=True)
        run("spatial.assign_container", f, relating_structure=storey, products=[e])
        for pset, values in (props or {}).items():
            p = run("pset.add_pset", f, product=e, name=pset)
            run("pset.edit_pset", f, pset=p, properties=values)
        if material:
            mat = run("material.add_material", f, name=material[0], category=material[1])
            run("material.assign_material", f, products=[e], material=mat)
        return e
    return box


def make(path):
    f, body, storey = new_file("RCD fixture")
    box = box_maker(f, body, storey)

    box("IfcFooting", "F1", (-900, -900, -600), (900, 900, 0), predefined="PAD_FOOTING")
    box("IfcColumn", "C1", (-200, -200, 0), (200, 200, 6250), predefined="COLUMN",
        props={"RCD_ColumnDesign": {"BarDia": 20, "BarsAlongB": 3, "BarsAlongH": 3, "LinkDia": 8,
                                    "Cover": 40.0, "Fck": 32}})
    box("IfcBeam", "B1", (200, -150, 2400), (3800, 150, 3000), predefined="BEAM",
        props={"RCD_BeamDesign": {"BottomCount": 3, "BottomDia": 20, "TopCount": 2, "TopDia": 16,
                                  "LinkDia": 8, "LinkSpacing": 200.0}})
    s1 = box("IfcSlab", "S1", (-4000, -4000, 2750), (6000, 4000, 3000), predefined="FLOOR",
             props={"RCD_SlabDesign": {"B1Dia": 12, "B1Spacing": 150.0, "B2Dia": 10, "B2Spacing": 200.0}})
    riser = box("IfcOpeningElement", "R1", (4000, 1500, 2750), (4600, 2100, 3000), predefined="OPENING")
    run("feature.add_feature", f, feature=riser, element=s1)
    box("IfcSlab", "S2", (-4000, -4000, 6000), (6000, 4000, 6250), predefined="ROOF")
    box("IfcSlab", "GF", (-4000, -4000, 0), (6000, 4000, 200), predefined="BASESLAB")
    for i, (x, y) in enumerate([(-300, -300), (300, -300), (300, 300), (-300, 300)]):
        box("IfcMechanicalFastener", f"HD{i + 1}", (x - 12, y - 12, -400), (x + 12, y + 12, 0),
            predefined="ANCHORBOLT")
    box("IfcBuildingElementProxy", "SL1", (2950, -50, 2750), (3050, 50, 3000),
        props={"RCD_CastIn": {"Type": "Sleeve", "Description": "100 dia drainage sleeve"}})
    # Extra top steel over the column in S1: T1 add H16 @ 150, priority 1.
    box("IfcBuildingElementProxy", "ZT1", (-1000, -1000, 2900), (1000, 1000, 3000),
        props={"RCD_Zone": {"Layer": "T1", "Mode": "add", "Dia": 16, "Spacing": 150.0, "Priority": 1}})
    f.write(path)


def make_shapes(path):
    """Real (non-box) shapes: a round column C2 on a pad F2, a ramp slab RAMP rising 1 in 10
    along X (250 thick vertically), and an L-shaped wall WL (two 200 thick legs, 3000 high)."""
    f, body, storey = new_file("RCD shapes")

    def place(e, solid, props=None):
        rep = f.create_entity("IfcShapeRepresentation", ContextOfItems=body, RepresentationIdentifier="Body",
                              RepresentationType="SweptSolid", Items=[solid])
        e.Representation = f.create_entity("IfcProductDefinitionShape", Representations=[rep])
        run("geometry.edit_object_placement", f, product=e, matrix=np.eye(4), is_si=True)
        run("spatial.assign_container", f, relating_structure=storey, products=[e])
        for pset, values in (props or {}).items():
            p = run("pset.add_pset", f, product=e, name=pset)
            run("pset.edit_pset", f, pset=p, properties=values)

    def axis(origin, z=(0.0, 0.0, 1.0), x=(1.0, 0.0, 0.0)):
        return f.create_entity("IfcAxis2Placement3D", Location=f.create_entity("IfcCartesianPoint", origin),
                               Axis=f.create_entity("IfcDirection", z), RefDirection=f.create_entity("IfcDirection", x))

    def polygon(points):
        pts = [f.create_entity("IfcCartesianPoint", (float(x), float(y))) for x, y in points]
        return f.create_entity("IfcArbitraryClosedProfileDef", ProfileType="AREA",
                               OuterCurve=f.create_entity("IfcPolyline", pts + [pts[0]]))

    def extrude(profile, position, depth):
        return f.create_entity("IfcExtrudedAreaSolid", SweptArea=profile, Position=position,
                               ExtrudedDirection=f.create_entity("IfcDirection", (0.0, 0.0, 1.0)), Depth=depth)

    pad = run("root.create_entity", f, ifc_class="IfcFooting", name="F2", predefined_type="PAD_FOOTING")
    place(pad, extrude(f.create_entity("IfcRectangleProfileDef", ProfileType="AREA", XDim=1500.0, YDim=1500.0),
                       axis((0.0, 0.0, -600.0)), 600.0))
    col = run("root.create_entity", f, ifc_class="IfcColumn", name="C2", predefined_type="COLUMN")
    place(col, extrude(f.create_entity("IfcCircleProfileDef", ProfileType="AREA", Radius=250.0),
                       axis((0.0, 0.0, 0.0)), 3000.0),
          {"RCD_ColumnDesign": {"BarDia": 20, "BarCount": 8, "LinkDia": 8, "Cover": 40.0}})
    # Ramp: side profile in XZ (local x = world X, local y = world Z), extruded along world -Y.
    ramp = run("root.create_entity", f, ifc_class="IfcSlab", name="RAMP", predefined_type="FLOOR")
    place(ramp, extrude(polygon([(4000, 3000), (10000, 3600), (10000, 3850), (4000, 3250)]),
                        axis((0.0, 0.0, 0.0), z=(0.0, -1.0, 0.0)), 4000.0))
    # L wall in plan: leg along X (x 0..4000, y 6000..6200) and along Y (x 0..200, y 6000..9000).
    wall = run("root.create_entity", f, ifc_class="IfcWall", name="WL", predefined_type="SOLIDWALL")
    place(wall, extrude(polygon([(0, 6000), (4000, 6000), (4000, 6200), (200, 6200), (200, 9000), (0, 9000)]),
                        axis((0.0, 0.0, 0.0)), 3000.0))
    f.write(path)


def make_links(path):
    """Other disciplines for the main fixture: a services riser D1 rising through slab S1 at
    x 1000..1300, y 1000..1300 (no opening: it clashes), a steel beam SB1 on S1 (z 3000..3400,
    clear of it), holding-down bolt HD9 from the steel model, and a precast stair PC1."""
    f, body, storey = new_file("RCD links")
    box = box_maker(f, body, storey)
    box("IfcDuctSegment", "D1", (1000, 1000, 2000), (1300, 1300, 4000), predefined="RIGIDSEGMENT")
    box("IfcBeam", "SB1", (-4000, 3000, 3000), (6000, 3200, 3400), predefined="BEAM", material=("S355", "steel"))
    box("IfcMechanicalFastener", "HD9", (4988, 2988, 2600), (5012, 3012, 3000), predefined="ANCHORBOLT")
    box("IfcStair", "PC1", (-3800, -3800, 3000), (-2800, -2000, 6000),
        props={"Pset_PrecastConcreteElementGeneral": {"TypeDesignation": "Stair flight"}})
    f.write(path)


def make_piled(path):
    """Piled foundation and lift pit: pile cap PC1 (IfcFooting PILE_CAP, 2400 square x 1050) on
    pile P1 (IfcPile, 600 square, 15 m), ground beam GB1 (IfcBeam with ObjectType "Ground beam")
    from the cap to x = 8000, and a lift pit: base LPB (IfcFooting, no type) with four 250 walls,
    the south wall tagged RCD_System.Tag = LiftPitWall."""
    f, body, storey = new_file("RCD piled")
    box = box_maker(f, body, storey)
    box("IfcFooting", "PC1", (0, 0, -1050), (2400, 2400, 0), predefined="PILE_CAP")
    box("IfcPile", "P1", (900, 900, -16050), (1500, 1500, -1050))
    gb = box("IfcBeam", "GB1", (2400, 1050, -600), (8000, 1350, 0), predefined="BEAM")
    gb.ObjectType = "Ground beam 300x600"
    box("IfcFooting", "LPB", (20000, 0, -1400), (23000, 3000, -1000), predefined="NOTDEFINED")
    box("IfcWall", "LPS", (20000, 0, -1000), (23000, 250, 0), props={"RCD_System": {"Tag": "LiftPitWall"}})
    box("IfcWall", "LPN", (20000, 2750, -1000), (23000, 3000, 0))
    box("IfcWall", "LPW", (20000, 250, -1000), (20250, 2750, 0))
    box("IfcWall", "LPE", (22750, 250, -1000), (23000, 2750, 0))
    f.write(path)


if __name__ == "__main__":
    make(sys.argv[1] if len(sys.argv) > 1 else "fixture.ifc")
