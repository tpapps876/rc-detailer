"""Tests for the IFC importer. Run from this folder:

    python -m unittest test_ifc2rcd           # importer only
    RCD_BIN=../../build/rcd python -m unittest test_ifc2rcd   # + end-to-end through the engine
"""
import json
import os
import pathlib
import subprocess
import tempfile
import unittest

import ifcopenshell

import ifc2rcd
import make_fixture


class Ifc2RcdTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.ifc = os.path.join(cls.tmp.name, "fixture.ifc")
        make_fixture.make(cls.ifc)
        cls.warnings = []
        cls.model = ifc2rcd.convert(ifcopenshell.open(cls.ifc), "name", cls.warnings)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def element(self, eid):
        return next(e for e in self.model["elements"] if e["id"] == eid)

    def test_elements_and_kinds(self):
        kinds = {e["id"]: e["kind"] for e in self.model["elements"]}
        self.assertEqual(kinds, {"F1": "Pad", "C1": "Column", "B1": "Beam", "S1": "Slab", "S2": "Slab", "GF": "Slab"})

    def test_slabs_get_members(self):
        self.assertEqual(sorted(s["id"] for s in self.model["slabs"]), ["GF", "S1", "S2"])
        s1 = next(s for s in self.model["slabs"] if s["id"] == "S1")
        self.assertEqual(s1["design"]["b1"], {"dia": 12, "spacing": 150})

    def test_beam_and_design(self):
        (b,) = self.model["beams"]
        self.assertEqual(b["elementId"], "B1")
        self.assertEqual(b["design"]["bottom"], {"count": 3, "dia": 20})
        self.assertEqual(b["design"]["linkSpacing"], 200)

    def test_boxes_in_mm(self):
        self.assertEqual(self.element("C1")["box"], {"min": [-200, -200, 0], "max": [200, 200, 6250]})
        self.assertEqual(self.element("F1")["box"]["min"], [-900, -900, -600])

    def test_external_ids_are_globalids(self):
        for e in self.model["elements"]:
            self.assertEqual(len(e["externalId"]), 22)

    def test_column_and_design(self):
        (c,) = self.model["columns"]
        self.assertEqual((c["x"], c["y"], c["b"], c["h"], c["zBase"], c["zTop"]), (0, 0, 400, 400, 0, 6250))
        self.assertEqual(c["design"]["barsAlongB"], 3)
        self.assertFalse([w for w in self.warnings if "Column" in w or "Beam" in w])

    def test_openings(self):
        (o,) = self.model["openings"]
        self.assertEqual((o["id"], o["element"]), ("R1", "S1"))
        self.assertEqual(o["box"], {"min": [4000, 1500, 2750], "max": [4600, 2100, 3000]})

    def test_cast_ins(self):
        types = sorted(c["type"] for c in self.model["castIns"])
        self.assertEqual(types, ["HoldingDownBolt"] * 4 + ["Sleeve"])

    @unittest.skipUnless(os.environ.get("RCD_BIN"), "set RCD_BIN to the rcd executable for end-to-end tests")
    def test_zones(self):
        (z,) = self.model["zones"]
        self.assertEqual((z["id"], z["layer"], z["mode"], z["bar"], z["priority"]),
                         ("ZT1", "T1", "add", {"dia": 16, "spacing": 150.0}, 1))
        self.assertEqual(z["region"], {"min": [-1000, -1000, 2900], "max": [1000, 1000, 3000]})
        self.assertNotIn("ZT1", [c["id"] for c in self.model["castIns"]])

    def test_end_to_end_matches_builtin_example(self):
        rcd = os.environ["RCD_BIN"]
        d = pathlib.Path(self.tmp.name)
        subprocess.run([rcd, "--write-example", str(d / "example.json")], check=True, capture_output=True)
        ifc2rcd.main([self.ifc, "-o", str(d / "model.json"), "--ids", "name", "--recipe", str(d / "example.json")])
        subprocess.run([rcd, "--model", str(d / "model.json"), "--out", str(d / "from_ifc")], check=True, capture_output=True)
        # The IFC also designs its slabs, and slab designs shape the column head (bobs under
        # the roof slab top mat), so give the built-in example the same slab members.
        example = json.loads((d / "example.json").read_text())
        example["slabs"] = json.loads((d / "model.json").read_text())["slabs"]
        (d / "builtin.json").write_text(json.dumps(example))
        subprocess.run([rcd, "--model", str(d / "builtin.json"), "--out", str(d / "builtin")], check=True, capture_output=True)
        # Same column + same pours => identical column schedule (the IFC also has a beam).
        column_rows = lambda p: [r for r in p.read_text().splitlines() if ",C1," in r]
        self.assertEqual(column_rows(d / "from_ifc" / "schedule.csv"), column_rows(d / "builtin" / "schedule.csv"))
        self.assertTrue(any(",B1," in r for r in (d / "from_ifc" / "schedule.csv").read_text().splitlines()))
        result = json.loads((d / "from_ifc" / "result.json").read_text())
        bolts = [c for c in result["castIns"] if c["type"] == "HoldingDownBolt"]
        self.assertTrue(bolts and all(c["pour"] == "F1" for c in bolts))


class LinksTest(unittest.TestCase):
    """Services, steel and precast from a linked file become obstructions; its bolts cast-ins."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        d = pathlib.Path(cls.tmp.name)
        cls.ifc, cls.links = str(d / "fixture.ifc"), str(d / "links.ifc")
        make_fixture.make(cls.ifc)
        make_fixture.make_links(cls.links)
        cls.json = d / "model.json"
        ifc2rcd.main([cls.ifc, "-o", str(cls.json), "--ids", "name", "--links", cls.links])
        cls.model = json.loads(cls.json.read_text())

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def obstruction(self, name):
        return next(o for o in self.model["obstructions"] if o["description"] == name)

    def test_disciplines_and_source(self):
        found = {o["description"]: o["discipline"] for o in self.model["obstructions"]}
        self.assertEqual(found, {"D1": "MEP", "SB1": "Steel", "PC1": "Precast"})
        self.assertTrue(all(o["source"] == "links.ifc" for o in self.model["obstructions"]))
        self.assertEqual(self.obstruction("D1")["box"], {"min": [1000, 1000, 2000], "max": [1300, 1300, 4000]})
        self.assertNotIn("brep", self.obstruction("SB1"))  # a box stays a box

    def test_link_bolts_are_cast_ins_and_nothing_is_detailed(self):
        hd9 = next(c for c in self.model["castIns"] if c["id"] == "HD9")
        self.assertEqual((hd9["type"], hd9["description"]), ("HoldingDownBolt", "HD9 (links.ifc)"))
        self.assertFalse({"D1", "SB1", "PC1"} & {e["id"] for e in self.model["elements"]})

    @unittest.skipUnless(os.environ.get("RCD_BIN"), "set RCD_BIN to the rcd executable for end-to-end tests")
    def test_end_to_end_riser_clashes_beam_does_not(self):
        out = pathlib.Path(self.tmp.name) / "out"
        run = subprocess.run([os.environ["RCD_BIN"], "--model", str(self.json), "--out", str(out)],
                             capture_output=True, text=True)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        keys = {i.get("key", "") for i in json.loads((out / "result.json").read_text())["issues"]}
        guid = {o["description"]: o["id"] for o in self.model["obstructions"]}
        self.assertTrue(any(k.startswith(f"obstruction:{guid['D1']}|") for k in keys))
        self.assertFalse(any(k.startswith(f"obstruction:{guid['SB1']}|") for k in keys))


class RealShapesTest(unittest.TestCase):
    """Round column, ramp slab and L wall: non-box solids."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.ifc = os.path.join(cls.tmp.name, "shapes.ifc")
        make_fixture.make_shapes(cls.ifc)
        cls.warnings = []
        cls.model = ifc2rcd.convert(ifcopenshell.open(cls.ifc), "name", cls.warnings)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def element(self, eid):
        return next(e for e in self.model["elements"] if e["id"] == eid)

    def test_round_column_gets_a_diameter(self):
        (c,) = self.model["columns"]
        self.assertEqual((c["id"], c["diameter"], c["design"]["barCount"]), ("C2", 500, 8))
        self.assertNotIn("brep", self.element("C2"))  # the engine builds the cylinder

    def test_boxes_stay_boxes(self):
        self.assertNotIn("brep", self.element("F2"))

    def test_sloped_and_l_shapes_carry_their_solid(self):
        for eid in ("RAMP", "WL"):
            e = self.element(eid)
            self.assertIn("CASCADE Topology", e["brep"])
            self.assertEqual(e["brepScale"], 1000)
        self.assertEqual(self.element("RAMP")["box"], {"min": [4000, -4000, 3000], "max": [10000, 0, 3850]})
        self.assertFalse([w for w in self.warnings if "curved" in w])

    @unittest.skipUnless(os.environ.get("RCD_BIN"), "set RCD_BIN to the rcd executable for end-to-end tests")
    def test_end_to_end_real_shapes(self):
        d = pathlib.Path(self.tmp.name)
        ifc2rcd.main([self.ifc, "-o", str(d / "shapes.json"), "--ids", "name"])
        run = subprocess.run([os.environ["RCD_BIN"], "--model", str(d / "shapes.json"), "--out", str(d / "out")],
                             capture_output=True, text=True)
        if "needs Open CASCADE" in run.stderr:
            self.skipTest("rcd built without Open CASCADE")
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        result = json.loads((d / "out" / "result.json").read_text())
        pours = {p["id"]: p for p in result["pours"]}
        self.assertIn("pieces", pours["RAMP"])          # sloped faces
        self.assertEqual(len(pours["WL"]["boxes"]), 2)  # L wall: two legs
        members = {b["member"] for b in result["bars"]}
        self.assertTrue({"C2", "RAMP", "WL/1", "WL/2"} <= members)
        self.assertFalse([i for i in result["issues"] if i["severity"] in ("ERROR", "WARNING") and "EC2 9.6" not in i["message"]])
        hoops = [b for b in result["bars"] if b["member"] == "C2" and b["role"] == "link"]
        self.assertTrue(hoops and all(b["shape"]["code"] == "75" for b in hoops))


class PiledTest(unittest.TestCase):
    """Construction systems: what the engine needs to recognise piled foundations and lift pits."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.ifc = os.path.join(cls.tmp.name, "piled.ifc")
        make_fixture.make_piled(cls.ifc)
        cls.warnings = []
        cls.model = ifc2rcd.convert(ifcopenshell.open(cls.ifc), "name", cls.warnings)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def element(self, eid):
        return next(e for e in self.model["elements"] if e["id"] == eid)

    def test_piles_and_predefined_types(self):
        self.assertEqual(self.element("P1")["kind"], "Foundation")
        self.assertEqual(self.element("P1")["predefinedType"], "PILE")
        self.assertEqual(self.element("PC1")["predefinedType"], "PILE_CAP")
        self.assertNotIn("predefinedType", self.element("LPB"))  # NOTDEFINED is left out

    def test_type_names_and_tags(self):
        self.assertEqual(self.element("GB1")["typeName"], "Ground beam 300x600")
        self.assertEqual(self.element("LPS")["systemTag"], "LiftPitWall")
        self.assertNotIn("systemTag", self.element("LPN"))

    def test_members_without_design_are_design_default(self):
        self.assertTrue(all(w["designDefault"] for w in self.model["walls"]))
        self.assertTrue(self.model["beams"][0]["designDefault"])

    @unittest.skipUnless(os.environ.get("RCD_BIN"), "set RCD_BIN to the rcd executable for end-to-end tests")
    def test_end_to_end_systems(self):
        d = pathlib.Path(self.tmp.name)
        ifc2rcd.main([self.ifc, "-o", str(d / "piled.json"), "--ids", "name"])
        run = subprocess.run([os.environ["RCD_BIN"], "--model", str(d / "piled.json"), "--out", str(d / "out")],
                             capture_output=True, text=True)
        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
        result = json.loads((d / "out" / "result.json").read_text())
        by = {s["element"]: (s["role"], s["recognisedBy"]) for s in result["systems"]}
        self.assertEqual(by["PC1"][0], "PileCap")
        self.assertEqual(by["P1"], ("Pile", "HostData"))
        self.assertEqual(by["GB1"], ("GroundBeam", "Mapping"))
        self.assertEqual(by["LPS"], ("LiftPitWall", "Tag"))
        self.assertEqual(by["LPN"], ("LiftPitWall", "Geometry"))
        self.assertEqual(by["LPB"], ("LiftPitBase", "Geometry"))
        members = {b["member"] for b in result["bars"]}
        self.assertTrue({"PC1", "P1", "GB1", "LPB", "LPS"} <= members)


if __name__ == "__main__":
    unittest.main()
