using System.Collections.Generic;
using Autodesk.Revit.DB;
using RcDetailer.Revit.Exchange;

namespace RcDetailer.Revit.RevitIO
{
    /// <summary>
    /// Revit → engine: concrete elements and column members.
    /// Element ids are Revit UniqueIds so the stored pour recipe stays valid across sessions.
    /// Elements that are not boxes also send their real shape as convex pieces (ShapeExporter);
    /// round columns send a diameter.
    /// </summary>
    internal static class ConcreteExporter
    {
        private static readonly (BuiltInCategory Category, string Kind)[] Categories =
        {
            (BuiltInCategory.OST_StructuralFoundation, "Foundation"),
            (BuiltInCategory.OST_StructuralColumns, "Column"),
            (BuiltInCategory.OST_Walls, "Wall"),
            (BuiltInCategory.OST_StructuralFraming, "Beam"),
            (BuiltInCategory.OST_Floors, "Slab"),
        };

        // Instance parameters read for column design (shared parameters, optional).
        public const string ParamBarDia = "RCD Bar Dia";
        public const string ParamBarsAlongB = "RCD Bars Along B";
        public const string ParamBarsAlongH = "RCD Bars Along H";
        public const string ParamBarCount = "RCD Bar Count";  // round columns
        public const string ParamLinkDia = "RCD Link Dia";
        public const string ParamCover = "RCD Cover";
        public const string ParamFck = "RCD fck";
        public const string ParamBottomCount = "RCD Bottom Count";
        public const string ParamBottomDia = "RCD Bottom Dia";
        public const string ParamTopCount = "RCD Top Count";
        public const string ParamTopDia = "RCD Top Dia";
        public const string ParamLinkSpacing = "RCD Link Spacing";

        // The user's construction-system tag (text, instance or type): PileCap, Pile, GroundBeam,
        // LiftPitWall, LiftPitBase, or None so the engine leaves the element out of any system.
        public const string ParamSystem = "RCD System";

        // Generic models / specialty equipment with this text parameter are exported as cast-ins.
        // Value: BasePlate, HoldingDownBolt, Anchor, Sleeve, Duct or Other.
        public const string ParamCastIn = "RCD Cast In";

        private static readonly (BuiltInCategory Category, string Type)[] CastInCategories =
        {
            (BuiltInCategory.OST_StructConnectionPlates, "BasePlate"),
            (BuiltInCategory.OST_StructConnectionAnchors, "HoldingDownBolt"),
            (BuiltInCategory.OST_GenericModel, ""),
            (BuiltInCategory.OST_SpecialityEquipment, ""),
        };

        public static ModelDto Export(Document doc, List<string> warnings)
        {
            var model = new ModelDto();
            foreach (var (category, kind) in Categories)
            {
                var collector = new FilteredElementCollector(doc).OfCategory(category).WhereElementIsNotElementType();
                foreach (var e in collector)
                {
                    var bb = e.get_BoundingBox(null);
                    if (bb == null) continue;
                    var dto = new ElementDto
                    {
                        Id = e.UniqueId,
                        Kind = kind,
                        ExternalId = e.UniqueId,
                        Box = new BoxDto { Min = Units.ToMm(bb.Min), Max = Units.ToMm(bb.Max) },
                        TypeName = TypeNameOf(doc, e),
                        SystemTag = SystemTagOf(doc, e),
                    };
                    var shape = ShapeExporter.Of(e, dto.Box, $"{kind} {e.Name}", warnings);
                    if (shape.Diameter == null) dto.Pieces = shape.Pieces;
                    model.Elements.Add(dto);
                    if (kind == "Column")
                    {
                        var column = ToColumn(e, dto, warnings);
                        if (shape.Diameter is { } dia)
                        {
                            column.Diameter = dia;
                            column.B = column.H = dia;
                        }
                        model.Columns.Add(column);
                    }
                    if (kind == "Beam") model.Beams.Add(ToBeam(e, dto, warnings));
                    if (kind == "Slab") model.Slabs.Add(ToSlab(e, dto, warnings));
                    if (kind == "Wall") model.Walls.Add(ToWall(e, dto, warnings));
                }
            }
            ExportCastIns(doc, model);
            ObstructionExporter.Export(doc, model, warnings);
            ExportZones(doc, model, warnings);
            return model;
        }

        private static void ExportCastIns(Document doc, ModelDto model)
        {
            foreach (var (category, defaultType) in CastInCategories)
            {
                var collector = new FilteredElementCollector(doc).OfCategory(category).WhereElementIsNotElementType();
                foreach (var e in collector)
                {
                    var tagged = e.LookupParameter(ParamCastIn)?.AsString();
                    var type = string.IsNullOrWhiteSpace(tagged) ? defaultType : tagged!;
                    if (string.IsNullOrEmpty(type)) continue;  // untagged generic model: not a cast-in
                    var bb = e.get_BoundingBox(null);
                    if (bb == null) continue;
                    model.CastIns.Add(new CastInDto
                    {
                        Id = e.UniqueId,
                        Type = type,
                        Description = e.Name,
                        ExternalId = e.UniqueId,
                        Box = new BoxDto { Min = Units.ToMm(bb.Min), Max = Units.ToMm(bb.Max) },
                    });
                }
            }
        }

        // Generic models with "RCD Zone Layer" (B1, B2, T1, T2) are detailing zones over their box:
        // "RCD Zone Mode" (replace / add), "RCD Zone Dia", "RCD Zone Spacing", "RCD Zone Priority".
        public const string ParamZoneLayer = "RCD Zone Layer";

        private static void ExportZones(Document doc, ModelDto model, List<string> warnings)
        {
            var collector = new FilteredElementCollector(doc).OfCategory(BuiltInCategory.OST_GenericModel)
                .WhereElementIsNotElementType();
            foreach (var e in collector)
            {
                var layer = e.LookupParameter(ParamZoneLayer)?.AsString();
                if (string.IsNullOrWhiteSpace(layer)) continue;
                var bb = e.get_BoundingBox(null);
                if (bb == null) continue;
                var found = false;
                var zone = new ZoneDto
                {
                    Id = e.UniqueId,
                    Name = e.Name,
                    Layer = layer!.Trim().ToUpperInvariant(),
                    Mode = (e.LookupParameter("RCD Zone Mode")?.AsString() ?? "replace").Trim().ToLowerInvariant(),
                    Region = new BoxDto { Min = Units.ToMm(bb.Min), Max = Units.ToMm(bb.Max) },
                    ExternalId = e.UniqueId,
                };
                zone.Bar.Dia = ReadInt(e, "RCD Zone Dia", 12, ref found);
                zone.Bar.Spacing = ReadInt(e, "RCD Zone Spacing", 200, ref found);
                if (!found) warnings.Add($"Zone {e.Name}: no RCD Zone Dia / Spacing, using H12 @ 200");
                var priority = e.LookupParameter("RCD Zone Priority");
                if (priority != null && priority.HasValue)
                    zone.Priority = priority.StorageType switch
                    {
                        StorageType.Integer => priority.AsInteger(),
                        StorageType.Double => (int)System.Math.Round(priority.AsDouble()),
                        _ => int.TryParse(priority.AsString(), out var n) ? n : 0,
                    };
                if (zone.Mode != "replace" && zone.Mode != "add")
                {
                    warnings.Add($"Zone {e.Name}: RCD Zone Mode '{zone.Mode}' is not replace or add; using replace");
                    zone.Mode = "replace";
                }
                model.Zones.Add(zone);
            }
        }

        private static ColumnDto ToColumn(Element e, ElementDto el, List<string> warnings)
        {
            var min = el.Box.Min;
            var max = el.Box.Max;
            var column = new ColumnDto
            {
                Id = MemberId(e, "C"),
                ElementId = el.Id,
                X = (min[0] + max[0]) / 2,
                Y = (min[1] + max[1]) / 2,
                B = max[0] - min[0],
                H = max[1] - min[1],
                ZBase = min[2],
                ZTop = max[2],
            };
            var d = column.Design;
            var found = false;
            d.BarDia = ReadInt(e, ParamBarDia, d.BarDia, ref found);
            d.BarsAlongB = ReadInt(e, ParamBarsAlongB, d.BarsAlongB, ref found);
            d.BarsAlongH = ReadInt(e, ParamBarsAlongH, d.BarsAlongH, ref found);
            d.BarCount = ReadInt(e, ParamBarCount, d.BarCount, ref found);
            d.LinkDia = ReadInt(e, ParamLinkDia, d.LinkDia, ref found);
            d.Cover = ReadInt(e, ParamCover, (int)d.Cover, ref found);
            d.Fck = ReadInt(e, ParamFck, d.Fck, ref found);
            if (!found) warnings.Add($"Column {column.Id}: no RCD design parameters, using defaults (4H20, H8 links)");
            return column;
        }

        /// <summary>"Family: Type" (the type name alone for system families such as walls and floors).</summary>
        private static string? TypeNameOf(Document doc, Element e)
        {
            if (doc.GetElement(e.GetTypeId()) is not ElementType type) return null;
            return string.IsNullOrEmpty(type.FamilyName) ? type.Name : $"{type.FamilyName}: {type.Name}";
        }

        /// <summary>The RCD System tag on the instance, else on its type; null when blank.</summary>
        private static string? SystemTagOf(Document doc, Element e)
        {
            var tag = e.LookupParameter(ParamSystem)?.AsString();
            if (string.IsNullOrWhiteSpace(tag)) tag = doc.GetElement(e.GetTypeId())?.LookupParameter(ParamSystem)?.AsString();
            return string.IsNullOrWhiteSpace(tag) ? null : tag!.Trim();
        }

        private static BeamDto ToBeam(Element e, ElementDto el, List<string> warnings)
        {
            var beam = new BeamDto { Id = MemberId(e, "B"), ElementId = el.Id };
            var d = beam.Design;
            var found = false;
            d.Bottom.Count = ReadInt(e, ParamBottomCount, d.Bottom.Count, ref found);
            d.Bottom.Dia = ReadInt(e, ParamBottomDia, d.Bottom.Dia, ref found);
            d.Top.Count = ReadInt(e, ParamTopCount, d.Top.Count, ref found);
            d.Top.Dia = ReadInt(e, ParamTopDia, d.Top.Dia, ref found);
            d.LinkDia = ReadInt(e, ParamLinkDia, d.LinkDia, ref found);
            d.LinkSpacing = ReadInt(e, ParamLinkSpacing, (int)d.LinkSpacing, ref found);
            d.Cover = ReadInt(e, ParamCover, (int)d.Cover, ref found);
            d.Fck = ReadInt(e, ParamFck, d.Fck, ref found);
            beam.DesignDefault = !found;
            if (!found && el.SystemTag == null) warnings.Add($"Beam {beam.Id}: no RCD design parameters, using defaults (3H20 B, 2H16 T, H8@200) unless it is part of a construction system");
            return beam;
        }

        /// <summary>Engine member id: the element's Mark, else prefix + element id (C, B, S, W).</summary>
        public static string MemberId(Element e, string prefix)
        {
            var mark = e.get_Parameter(BuiltInParameter.ALL_MODEL_MARK)?.AsString();
            return string.IsNullOrWhiteSpace(mark) ? $"{prefix}{e.Id.Value}" : mark!;
        }

        private static void ReadMat(Element e, string layer, BarMatDto mat, ref bool found)
        {
            mat.Dia = ReadInt(e, $"RCD {layer} Dia", mat.Dia, ref found);
            mat.Spacing = ReadInt(e, $"RCD {layer} Spacing", (int)mat.Spacing, ref found);
        }

        /// <summary>Parameters: RCD B1/B2/T1/T2 Dia and Spacing, RCD Cover, RCD fck.</summary>
        private static SlabDto ToSlab(Element e, ElementDto el, List<string> warnings)
        {
            var slab = new SlabDto { Id = MemberId(e, "S"), ElementId = el.Id };
            var d = slab.Design;
            var found = false;
            ReadMat(e, "B1", d.B1, ref found);
            ReadMat(e, "B2", d.B2, ref found);
            ReadMat(e, "T1", d.T1, ref found);
            ReadMat(e, "T2", d.T2, ref found);
            d.CoverBottom = d.CoverTop = ReadInt(e, ParamCover, (int)d.CoverBottom, ref found);
            d.Fck = ReadInt(e, ParamFck, d.Fck, ref found);
            slab.DesignDefault = !found;
            if (!found && el.SystemTag == null) warnings.Add($"Slab {slab.Id}: no RCD design parameters, using defaults (H12@200 B&T) unless it is part of a construction system");
            return slab;
        }

        /// <summary>Parameters: RCD Vertical/Horizontal Dia and Spacing, RCD Cover, RCD fck.</summary>
        private static WallDto ToWall(Element e, ElementDto el, List<string> warnings)
        {
            var wall = new WallDto { Id = MemberId(e, "W"), ElementId = el.Id };
            var d = wall.Design;
            var found = false;
            ReadMat(e, "Vertical", d.Vertical, ref found);
            ReadMat(e, "Horizontal", d.Horizontal, ref found);
            d.Cover = ReadInt(e, ParamCover, (int)d.Cover, ref found);
            d.Fck = ReadInt(e, ParamFck, d.Fck, ref found);
            wall.DesignDefault = !found;
            if (!found && el.SystemTag == null) warnings.Add($"Wall {wall.Id}: no RCD design parameters, using defaults (H12@200 V, H10@200 H) unless it is part of a construction system");
            return wall;
        }

        private static int ReadInt(Element e, string name, int fallback, ref bool found)
        {
            var p = e.LookupParameter(name);
            if (p == null || !p.HasValue) return fallback;
            found = true;
            return p.StorageType == StorageType.Integer ? p.AsInteger() : (int)System.Math.Round(Units.ToMm(p.AsDouble()));
        }
    }
}
