"""IFC -> rcd.model/1 JSON importer (IfcOpenShell).

    python ifc2rcd.py model.ifc -o model.json [--recipe saved.json] [--ids guid|name] [--links services.ifc steel.ifc ...]

* Concrete elements (footings, columns, walls, beams, slabs) -> `elements` (world AABB, mm).
  Elements that are not boxes also carry their real solid as `brep` (Open CASCADE text, metres,
  `brepScale` 1000): rcd built with Open CASCADE turns it into convex pieces (sloped slabs, L walls,
  raking faces). Round columns are recognised from their geometry and get a `diameter` instead.
* Columns -> `columns`, design from the `RCD_ColumnDesign` property set if present.
* Piles (IfcPile) -> Foundation elements with predefinedType PILE. Every element carries what the
  engine needs to recognise construction systems: `typeName` (its type's name, else ObjectType),
  `predefinedType` (PILE_CAP, FOOTING_BEAM, ...) and `systemTag` (`RCD_System.Tag`). Beams, slabs and
  walls without an RCD design property set are sent with `designDefault` so a recognised system's
  design replaces the defaults.
* Cast-ins (anchor bolts, anchor plates, base plates, anything with `RCD_CastIn.Type`) -> `castIns`.
* Openings (IfcOpeningElement voiding a concrete element) -> `openings`.
* Detailing zones: anything with an `RCD_Zone` property set (Layer B1/B2/T1/T2, Mode replace/add,
  Dia, Spacing, Priority) -> `zones` over its box (the engine finds the slab it overlaps).
* Other disciplines' elements -> `obstructions` (bars are kept clear of them): services
  (IfcDistributionElement: ducts, pipes, trays, fittings) as MEP, steel beams / columns / members /
  plates as Steel, precast concrete (`Pset_PrecastConcreteElementGeneral` or a precast material) as
  Precast; `RCD_Obstruction.Discipline` overrides. Precast elements are never detailed.
* `--links` reads other disciplines' IFC files (services, steelwork, precast): their obstructions,
  plus their cast-ins (e.g. holding-down bolts from the steel model), each tagged with its file as `source`.
* `--recipe` merges the user's pour recipe, detail groups, junction overrides, drawing styles and standard from a saved
  rcd.model/1 file, so pours are re-applied to the fresh geometry (same as the Revit add-in).

Curved solids other than round columns fall back to their bounding box (rcd warns).
"""
from __future__ import annotations

import argparse
import json
import math
import multiprocessing
import os
import sys

import ifcopenshell
import ifcopenshell.geom
import ifcopenshell.ifcopenshell_wrapper
import ifcopenshell.util.element as uel

SCHEMA = "rcd.model/1"

CAST_IN_TYPES = {"BasePlate", "HoldingDownBolt", "Anchor", "Sleeve", "Duct", "Other"}
DISCIPLINES = {"MEP", "Steel", "Precast", "Other"}
STEEL_CLASSES = ("IfcBeam", "IfcColumn", "IfcMember", "IfcPlate")


def element_kind(e) -> str | None:
    """rcd element kind for a concrete element, or None if not one."""
    pt = (uel.get_predefined_type(e) or "").upper()
    if e.is_a("IfcFooting"):
        return "Pad" if pt == "PAD_FOOTING" else "Foundation"
    if e.is_a("IfcPile"):
        return "Foundation"
    if e.is_a("IfcColumn"):
        return "Column"
    if e.is_a("IfcWall"):
        return "Wall"
    if e.is_a("IfcBeam"):
        return "Beam"
    if e.is_a("IfcSlab"):
        return "Slab"
    return None


def system_fields(e, psets) -> dict:
    """typeName, predefinedType and systemTag for recognising construction systems (left out when empty)."""
    t = uel.get_type(e)
    type_name = (t.Name if t is not None and t.Name else None) or getattr(e, "ObjectType", None) or ""
    predefined = (uel.get_predefined_type(e) or "").upper()
    if e.is_a("IfcPile"):
        predefined = "PILE"
    if predefined in ("NOTDEFINED", "USERDEFINED"):
        predefined = ""
    tag = str(psets.get("RCD_System", {}).get("Tag", "") or "").strip()
    fields = {"typeName": type_name, "predefinedType": predefined, "systemTag": tag}
    return {k: v for k, v in fields.items() if v}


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


def material_text(e) -> str:
    return " ".join(((m.Name or "") + " " + (getattr(m, "Category", None) or "")).lower()
                    for m in uel.get_materials(e))


def obstruction_discipline(e, psets) -> str | None:
    """Discipline of another trade's element the bars must keep clear of, or None."""
    tagged = psets.get("RCD_Obstruction", {}).get("Discipline")
    if tagged:
        return tagged if tagged in DISCIPLINES else "Other"
    if e.is_a("IfcDistributionElement"):
        return "MEP"
    mats = material_text(e)
    if "Pset_PrecastConcreteElementGeneral" in psets or "precast" in mats:
        return "Precast"
    if any(e.is_a(c) for c in STEEL_CLASSES) and "steel" in mats:
        return "Steel"
    return None


def is_concrete(e) -> bool:
    """True if the element has a concrete material, or no material at all."""
    return not uel.get_materials(e) or "concrete" in material_text(e)


class Geometry:
    """World-space bounds (mm) of a product, whether it is exactly its box, and the radius (mm)
    when it is a vertical cylinder (a round column)."""

    def __init__(self, verts):
        xs, ys, zs = verts[0::3], verts[1::3], verts[2::3]
        self.min = [min(xs) * 1000, min(ys) * 1000, min(zs) * 1000]
        self.max = [max(xs) * 1000, max(ys) * 1000, max(zs) * 1000]
        tol = 1e-6  # m
        self.is_box = all(
            any(abs(v - e) <= tol for e in (lo / 1000, hi / 1000))
            for axis, lo, hi in zip((xs, ys, zs), self.min, self.max) for v in axis)
        cx, cy = (self.min[0] + self.max[0]) / 2000, (self.min[1] + self.max[1]) / 2000
        radii = [((x - cx) ** 2 + (y - cy) ** 2) ** 0.5 for x, y in zip(xs, ys)]
        angles = {round(math.atan2(y - cy, x - cx), 3) for x, y in zip(xs, ys)}
        self.radius = None
        if not self.is_box and len(angles) >= 12 and max(radii) - min(radii) <= 1e-3:
            self.radius = round(sum(radii) / len(radii) * 1000, 1)


def geometries(f, products) -> dict[int, Geometry]:
    """Geometry per product id."""
    settings = ifcopenshell.geom.settings()
    settings.set("use-world-coords", True)
    out = {}
    if not products:
        return out
    it = ifcopenshell.geom.iterator(settings, f, max(1, multiprocessing.cpu_count()), include=products)
    if it.initialize():
        while True:
            shape = it.get()
            out[shape.id] = Geometry(shape.geometry.verts)
            if not it.next():
                break
    return out


def breps(f, products) -> dict[int, str]:
    """Open CASCADE .brep text (world coordinates, metres) per product id."""
    settings = ifcopenshell.geom.settings()
    settings.set("use-world-coords", True)
    settings.set("iterator-output", ifcopenshell.ifcopenshell_wrapper.SERIALIZED)
    out = {}
    if not products:
        return out
    it = ifcopenshell.geom.iterator(settings, f, 1, include=products, geometry_library="opencascade")
    if it.initialize():
        while True:
            shape = it.get()
            out[shape.id] = shape.geometry.brep_data
            if not it.next():
                break
    return out


def rounded(p):
    return [round(c, 1) for c in p]


def convert(f, ids: str = "guid", warnings: list[str] | None = None) -> dict:
    warnings = warnings if warnings is not None else []
    model = {"schema": SCHEMA, "units": "mm", "elements": [], "pourRecipe": [], "columns": [], "beams": [], "slabs": [], "walls": [],
             "detailGroups": [], "castIns": [], "obstructions": [], "zones": [], "openings": []}

    candidates = []
    for e in f.by_type("IfcElement"):
        psets = uel.get_psets(e)
        kind = element_kind(e)
        cast = cast_in_type(e, psets) if kind is None else None
        if not cast and obstruction_discipline(e, psets):
            continue  # another trade's: see add_foreign
        if kind and not is_concrete(e):
            continue
        if kind or cast:
            candidates.append((e, kind, cast, psets))
    openings = [o for o in f.by_type("IfcOpeningElement") if o.VoidsElements]

    geom = geometries(f, [c[0] for c in candidates] + openings)
    solids = breps(f, [c[0] for c in candidates
                       if c[1] and c[0].id() in geom and not geom[c[0].id()].is_box and geom[c[0].id()].radius is None])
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
        if e.id() not in geom:
            warnings.append(f"{e.is_a()} {e.GlobalId} has no geometry, skipped")
            continue
        g = geom[e.id()]
        mn, mx = g.min, g.max
        box = {"min": rounded(mn), "max": rounded(mx)}
        if cast:
            model["castIns"].append(cast_in(e, cast, box, psets))
            continue
        eid = ident(e)
        if eid in used:
            eid = e.GlobalId
        used.add(eid)
        element = {"id": eid, "kind": kind, "box": box, "externalId": e.GlobalId, **system_fields(e, psets)}
        if e.id() in solids:
            element["brep"] = solids[e.id()]
            element["brepScale"] = 1000
        elif not g.is_box and not (kind == "Column" and g.radius):
            warnings.append(f"{e.is_a()} {eid}: curved shape, using its bounding box")
        model["elements"].append(element)
        element_ids[e.id()] = eid
        if kind == "Column":
            model["columns"].append(column(eid, mn, mx, psets, warnings, g.radius))
        elif kind == "Beam":
            model["beams"].append(beam(eid, psets, warnings))
        elif kind == "Slab":
            model["slabs"].append(mats(eid, psets.get("RCD_SlabDesign"), SLAB_FIELDS, "Slab", warnings))
        elif kind == "Wall":
            model["walls"].append(mats(eid, psets.get("RCD_WallDesign"), WALL_FIELDS, "Wall", warnings))

    add_foreign(f, model, "", warnings, cast_ins=False)
    add_zones(f, model, warnings)

    # Openings, by the element they void.
    for o in openings:
        host = o.VoidsElements[0].RelatingBuildingElement
        if host.id() not in element_ids:
            continue
        if o.id() not in geom:
            warnings.append(f"Opening {o.GlobalId} has no geometry, skipped")
            continue
        mn, mx = geom[o.id()].min, geom[o.id()].max
        model["openings"].append({"id": o.Name or o.GlobalId, "element": element_ids[host.id()],
                                  "box": {"min": rounded(mn), "max": rounded(mx)}, "externalId": o.GlobalId})
    return model


def add_zones(f, model, warnings) -> None:
    """Products with an RCD_Zone property set become detailing zones over their box."""
    tagged = [(e, z) for e in f.by_type("IfcProduct") for z in [uel.get_psets(e).get("RCD_Zone")] if z]
    geom = geometries(f, [e for e, _ in tagged])
    for e, z in tagged:
        if e.id() not in geom:
            warnings.append(f"Zone {e.Name or e.GlobalId} has no geometry, skipped")
            continue
        layer = str(z.get("Layer", "")).upper()
        mode = str(z.get("Mode", "replace")).lower()
        if layer not in ("B1", "B2", "T1", "T2") or mode not in ("replace", "add"):
            warnings.append(f"Zone {e.Name or e.GlobalId}: Layer must be B1/B2/T1/T2 and Mode replace/add, skipped")
            continue
        g = geom[e.id()]
        model["zones"].append({"id": e.Name or e.GlobalId, "name": e.Name or "", "layer": layer, "mode": mode,
                               "bar": {"dia": int(z.get("Dia", 12)), "spacing": float(z.get("Spacing", 200))},
                               "region": {"min": rounded(g.min), "max": rounded(g.max)},
                               "priority": int(z.get("Priority", 0)), "externalId": e.GlobalId})


def cast_in(e, cast, box, psets, source="") -> dict:
    item = {"id": e.Name or e.GlobalId, "type": cast, "box": box,
            "description": psets.get("RCD_CastIn", {}).get("Description", e.Name or ""), "externalId": e.GlobalId}
    if source:
        item["description"] = f"{item['description']} ({source})".strip()
    return item


def add_foreign(f, model, source, warnings, cast_ins=True) -> None:
    """Other trades' elements in `f` as obstructions (and, for a linked file, its cast-ins).
    Box-shaped ones are sent as boxes, others also with their solid as `brep`."""
    found = []
    for e in f.by_type("IfcElement"):
        psets = uel.get_psets(e)
        cast = cast_in_type(e, psets)
        disc = None if cast else obstruction_discipline(e, psets)
        if (cast and cast_ins) or disc:
            found.append((e, cast, disc, psets))
    geom = geometries(f, [x[0] for x in found])
    solids = breps(f, [x[0] for x in found if x[2] and x[0].id() in geom and not geom[x[0].id()].is_box])
    for e, cast, disc, psets in found:
        if e.id() not in geom:
            warnings.append(f"{e.is_a()} {e.GlobalId} has no geometry, skipped")
            continue
        box = {"min": rounded(geom[e.id()].min), "max": rounded(geom[e.id()].max)}
        if cast:
            model["castIns"].append(cast_in(e, cast, box, psets, source))
            continue
        ob = {"id": e.GlobalId, "discipline": disc, "box": box, "description": e.Name or e.is_a(),
              "externalId": e.GlobalId, "source": source}
        if e.id() in solids:
            ob["brep"] = solids[e.id()]
            ob["brepScale"] = 1000
        model["obstructions"].append(ob)


def column(eid, mn, mx, psets, warnings, radius=None) -> dict:
    d = psets.get("RCD_ColumnDesign")
    design = {}
    if d:
        for src, dst in [("BarDia", "barDia"), ("BarsAlongB", "barsAlongB"), ("BarsAlongH", "barsAlongH"),
                         ("BarCount", "barCount"),
                         ("LinkDia", "linkDia"), ("Cover", "cover"), ("Fck", "fck"), ("Fyk", "fyk")]:
            if src in d:
                design[dst] = d[src]
    else:
        warnings.append(f"Column {eid}: no RCD_ColumnDesign property set, using defaults")
    return {"id": eid, "elementId": eid, "x": round((mn[0] + mx[0]) / 2, 1) + 0.0, "y": round((mn[1] + mx[1]) / 2, 1) + 0.0,
            "b": round(mx[0] - mn[0], 1), "h": round(mx[1] - mn[1], 1), "zBase": round(mn[2], 1),
            "zTop": round(mx[2], 1), "design": design, **({"diameter": round(2 * radius, 1)} if radius else {})}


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
    return {"id": eid, "elementId": eid, "design": design, "designDefault": not d}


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
    return {"id": eid, "elementId": eid, "design": design, "designDefault": not pset}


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
    ap.add_argument("--links", nargs="*", default=[],
                    help="other disciplines' IFC files (services, steel, precast) to keep bars clear of")
    a = ap.parse_args(argv)

    warnings: list[str] = []
    model = convert(ifcopenshell.open(a.ifc), a.ids, warnings)
    for link in a.links:
        add_foreign(ifcopenshell.open(link), model, os.path.basename(link), warnings)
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
          f"{len(model['castIns'])} cast-ins, {len(model['obstructions'])} obstructions, "
          f"{len(model['openings'])} openings", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
