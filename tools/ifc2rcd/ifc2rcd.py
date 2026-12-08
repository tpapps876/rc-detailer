"""IFC -> rcd.model/1 JSON importer (IfcOpenShell).

    python ifc2rcd.py model.ifc -o model.json [--recipe saved.json] [--ids guid|name]

* Concrete elements (footings, columns, walls, beams, slabs) -> `elements` (world AABB, mm).
* Columns -> `columns`, design from the `RCD_ColumnDesign` property set if present.
* Cast-ins (anchor bolts, anchor plates, base plates, anything with `RCD_CastIn.Type`) -> `castIns`.
* Openings (IfcOpeningElement voiding a concrete element) -> `openings`.
* `--recipe` merges the user's pour recipe, detail groups, junction overrides, drawing styles and standard from a saved
  rcd.model/1 file, so pours are re-applied to the fresh geometry (same as the Revit add-in).

Prototype limits: bounding boxes only, rectangular columns. A C++ importer replaces this
when the Open CASCADE kernel lands (see ARCHITECTURE.md).
"""
from __future__ import annotations

import argparse
import json
import multiprocessing
import sys

import ifcopenshell
import ifcopenshell.geom
import ifcopenshell.util.element as uel

SCHEMA = "rcd.model/1"

CAST_IN_TYPES = {"BasePlate", "HoldingDownBolt", "Anchor", "Sleeve", "Duct", "Other"}


def element_kind(e) -> str | None:
    """rcd element kind for a concrete element, or None if not one."""
    pt = (uel.get_predefined_type(e) or "").upper()
    if e.is_a("IfcFooting"):
        return "Pad" if pt == "PAD_FOOTING" else "Foundation"
    if e.is_a("IfcColumn"):
        return "Column"
    if e.is_a("IfcWall"):
        return "Wall"
    if e.is_a("IfcBeam"):
        return "Beam"
    if e.is_a("IfcSlab"):
        return "Slab"
    return None


def cast_in_type(e, psets) -> str | None:
    tagged = psets.get("RCD_CastIn", {}).get("Type")
    if tagged:
        return tagged if tagged in CAST_IN_TYPES else "Other"
    pt = (uel.get_predefined_type(e) or "").upper()
    if e.is_a("IfcMechanicalFastener"):
        return "HoldingDownBolt" if pt == "ANCHORBOLT" else "Anchor"
    if e.is_a("IfcDiscreteAccessory") and pt == "ANCHORPLATE":
        return "Anchor"
    if e.is_a("IfcPlate") and "base" in (e.Name or "").lower():
        return "BasePlate"
    return None


def is_concrete(e) -> bool:
    """True if the element has a concrete material, or no material at all."""
    mats = uel.get_materials(e)
    if not mats:
        return True
    return any("concrete" in ((m.Name or "") + " " + (getattr(m, "Category", None) or "")).lower() for m in mats)


def bounding_boxes(f, products) -> dict[int, tuple[list[float], list[float]]]:
    """World-space AABB in mm per product id."""
    settings = ifcopenshell.geom.settings()
    settings.set("use-world-coords", True)
    boxes = {}
    if not products:
        return boxes
    it = ifcopenshell.geom.iterator(settings, f, max(1, multiprocessing.cpu_count()), include=products)
    if it.initialize():
        while True:
            shape = it.get()
            v = shape.geometry.verts
            xs, ys, zs = v[0::3], v[1::3], v[2::3]
            boxes[shape.id] = ([min(xs) * 1000, min(ys) * 1000, min(zs) * 1000],
                               [max(xs) * 1000, max(ys) * 1000, max(zs) * 1000])
            if not it.next():
                break
    return boxes


def rounded(p):
    return [round(c, 1) for c in p]


def convert(f, ids: str = "guid", warnings: list[str] | None = None) -> dict:
    warnings = warnings if warnings is not None else []
    model = {"schema": SCHEMA, "units": "mm", "elements": [], "pourRecipe": [], "columns": [], "beams": [], "slabs": [], "walls": [],
             "detailGroups": [], "castIns": [], "openings": []}

    candidates = []
    for e in f.by_type("IfcElement"):
        psets = uel.get_psets(e)
        kind = element_kind(e)
        cast = cast_in_type(e, psets) if kind is None else None
        if kind and not is_concrete(e):
            continue
        if kind or cast:
            candidates.append((e, kind, cast, psets))
    openings = [o for o in f.by_type("IfcOpeningElement") if o.VoidsElements]

    boxes = bounding_boxes(f, [c[0] for c in candidates] + openings)
    element_ids: dict[int, str] = {}  # IFC entity id -> rcd element id
    names = [c[0].Name for c in candidates if c[1]]
    used: set[str] = set()

    def ident(e) -> str:
        if ids == "name" and e.Name and names.count(e.Name) == 1:
            return e.Name
        if ids == "name":
            warnings.append(f"{e.is_a()} '{e.Name}' has no unique name, using GlobalId")
        return e.GlobalId

    for e, kind, cast, psets in candidates:
        if e.id() not in boxes:
            warnings.append(f"{e.is_a()} {e.GlobalId} has no geometry, skipped")
            continue
        mn, mx = boxes[e.id()]
        box = {"min": rounded(mn), "max": rounded(mx)}
        if cast:
            model["castIns"].append({"id": e.Name or e.GlobalId, "type": cast, "box": box,
                                     "description": psets.get("RCD_CastIn", {}).get("Description", e.Name or ""),
                                     "externalId": e.GlobalId})
            continue
        eid = ident(e)
        if eid in used:
            eid = e.GlobalId
        used.add(eid)
        model["elements"].append({"id": eid, "kind": kind, "box": box, "externalId": e.GlobalId})
        element_ids[e.id()] = eid
        if kind == "Column":
            model["columns"].append(column(eid, mn, mx, psets, warnings))
        elif kind == "Beam":
            model["beams"].append(beam(eid, psets, warnings))
        elif kind == "Slab":
            model["slabs"].append(mats(eid, psets.get("RCD_SlabDesign"), SLAB_FIELDS, "Slab", warnings))
        elif kind == "Wall":
            model["walls"].append(mats(eid, psets.get("RCD_WallDesign"), WALL_FIELDS, "Wall", warnings))

    # Openings, by the element they void.
    for o in openings:
        host = o.VoidsElements[0].RelatingBuildingElement
        if host.id() not in element_ids:
            continue
        if o.id() not in boxes:
            warnings.append(f"Opening {o.GlobalId} has no geometry, skipped")
            continue
        mn, mx = boxes[o.id()]
        model["openings"].append({"id": o.Name or o.GlobalId, "element": element_ids[host.id()],
                                  "box": {"min": rounded(mn), "max": rounded(mx)}, "externalId": o.GlobalId})
    return model


def column(eid, mn, mx, psets, warnings) -> dict:
    d = psets.get("RCD_ColumnDesign")
    design = {}
    if d:
        for src, dst in [("BarDia", "barDia"), ("BarsAlongB", "barsAlongB"), ("BarsAlongH", "barsAlongH"),
                         ("LinkDia", "linkDia"), ("Cover", "cover"), ("Fck", "fck"), ("Fyk", "fyk")]:
            if src in d:
                design[dst] = d[src]
    else:
        warnings.append(f"Column {eid}: no RCD_ColumnDesign property set, using defaults")
    return {"id": eid, "elementId": eid, "x": round((mn[0] + mx[0]) / 2, 1), "y": round((mn[1] + mx[1]) / 2, 1),
            "b": round(mx[0] - mn[0], 1), "h": round(mx[1] - mn[1], 1), "zBase": round(mn[2], 1),
            "zTop": round(mx[2], 1), "design": design}


def beam(eid, psets, warnings) -> dict:
    """Beam member; geometry comes from its element. Design from RCD_BeamDesign."""
    d = psets.get("RCD_BeamDesign")
    design = {}
    if d:
        if "BottomCount" in d or "BottomDia" in d:
            design["bottom"] = {k: d[s] for k, s in (("count", "BottomCount"), ("dia", "BottomDia")) if s in d}
        if "TopCount" in d or "TopDia" in d:
            design["top"] = {k: d[s] for k, s in (("count", "TopCount"), ("dia", "TopDia")) if s in d}
        for src, dst in [("LinkDia", "linkDia"), ("LinkSpacing", "linkSpacing"), ("Cover", "cover"),
                         ("Fck", "fck"), ("Fyk", "fyk")]:
            if src in d:
                design[dst] = d[src]
    else:
        warnings.append(f"Beam {eid}: no RCD_BeamDesign property set, using defaults")
    return {"id": eid, "elementId": eid, "design": design}


# property -> (design key, sub key or None)
SLAB_FIELDS = {"B1Dia": ("b1", "dia"), "B1Spacing": ("b1", "spacing"), "B2Dia": ("b2", "dia"),
               "B2Spacing": ("b2", "spacing"), "T1Dia": ("t1", "dia"), "T1Spacing": ("t1", "spacing"),
               "T2Dia": ("t2", "dia"), "T2Spacing": ("t2", "spacing"), "CoverBottom": ("coverBottom", None),
               "CoverTop": ("coverTop", None), "Fck": ("fck", None), "Fyk": ("fyk", None)}
WALL_FIELDS = {"VerticalDia": ("vertical", "dia"), "VerticalSpacing": ("vertical", "spacing"),
               "HorizontalDia": ("horizontal", "dia"), "HorizontalSpacing": ("horizontal", "spacing"),
               "Cover": ("cover", None), "Fck": ("fck", None), "Fyk": ("fyk", None)}


def mats(eid, pset, fields, label, warnings) -> dict:
    """Slab / wall member; design from its RCD_*Design property set (mat bars as dia + spacing)."""
    design: dict = {}
    if pset:
        for prop, (key, sub) in fields.items():
            if prop not in pset:
                continue
            if sub:
                design.setdefault(key, {})[sub] = pset[prop]
            else:
                design[key] = pset[prop]
    else:
        warnings.append(f"{label} {eid}: no RCD_{label}Design property set, using defaults")
    return {"id": eid, "elementId": eid, "design": design}


def merge_recipe(model: dict, saved: dict) -> None:
    if saved.get("schema") != SCHEMA:
        raise ValueError(f"--recipe file is not {SCHEMA}")
    for key in ("pourRecipe", "detailGroups", "standard", "junctions", "presentation", "drawings", "clashRules"):
        if saved.get(key) is not None:
            model[key] = saved[key]
    # Member designs saved by the user win over IFC property sets.
    for key in ("columns", "beams", "slabs", "walls"):
        saved_members = {c["id"]: c for c in saved.get(key, [])}
        for c in model[key]:
            if c["id"] in saved_members and saved_members[c["id"]].get("design"):
                c["design"] = saved_members[c["id"]]["design"]


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("ifc")
    ap.add_argument("-o", "--out", default="-")
    ap.add_argument("--recipe", help="rcd.model/1 file with the pour recipe, groups and standard to apply")
    ap.add_argument("--ids", choices=["guid", "name"], default="guid",
                    help="element ids: IFC GlobalId (stable) or element Name (readable, must be unique)")
    a = ap.parse_args(argv)

    warnings: list[str] = []
    model = convert(ifcopenshell.open(a.ifc), a.ids, warnings)
    if a.recipe:
        with open(a.recipe, encoding="utf-8") as fh:
            merge_recipe(model, json.load(fh))
    text = json.dumps(model, indent=2)
    if a.out == "-":
        print(text)
    else:
        with open(a.out, "w", encoding="utf-8") as fh:
            fh.write(text)
    for w in warnings:
        print(f"[WARNING] {w}", file=sys.stderr)
    print(f"{len(model['elements'])} elements, {len(model['columns'])} columns, "
          f"{len(model['castIns'])} cast-ins, {len(model['openings'])} openings", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
