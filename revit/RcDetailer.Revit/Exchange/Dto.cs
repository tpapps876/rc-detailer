using System.Collections.Generic;
using System.Linq;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;

namespace RcDetailer.Revit.Exchange
{
    // C# mirror of docs/exchange-format.md (rcd.model/1, rcd.result/1, rcd.log/1). Units: mm.

    public sealed class BoxDto
    {
        [JsonPropertyName("min")] public double[] Min { get; set; } = new double[3];
        [JsonPropertyName("max")] public double[] Max { get; set; } = new double[3];
    }

    /// <summary>A plane dot(normal, p) = offset; material on the -ve side.</summary>
    public sealed class PlaneDto
    {
        [JsonPropertyName("normal")] public double[] Normal { get; set; } = { 0, 0, 1 };
        [JsonPropertyName("offset")] public double Offset { get; set; }
    }

    /// <summary>A convex piece of concrete: a box clipped by planes (sloped faces, raking joints).</summary>
    public sealed class PieceDto
    {
        [JsonPropertyName("box")] public BoxDto Box { get; set; } = new();
        [JsonPropertyName("cuts")]
        [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
        public List<PlaneDto>? Cuts { get; set; }
    }

    public sealed class ElementDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        [JsonPropertyName("kind")] public string Kind { get; set; } = "";
        [JsonPropertyName("box")] public BoxDto Box { get; set; } = new();
        [JsonPropertyName("externalId")] public string ExternalId { get; set; } = "";
        /// <summary>Real shape as convex pieces; null = the box.</summary>
        [JsonPropertyName("pieces")]
        [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
        public List<PieceDto>? Pieces { get; set; }
        /// <summary>"Family: Type", for recognising construction systems by type name.</summary>
        [JsonPropertyName("typeName")]
        [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
        public string? TypeName { get; set; }
        /// <summary>IFC PredefinedType (not sent from Revit).</summary>
        [JsonPropertyName("predefinedType")]
        [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
        public string? PredefinedType { get; set; }
        /// <summary>The user's "RCD System" tag: a role (PileCap, Pile, GroundBeam, LiftPitWall,
        /// LiftPitBase) or None to opt out.</summary>
        [JsonPropertyName("systemTag")]
        [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
        public string? SystemTag { get; set; }
    }

    public sealed class ColumnDesignDto
    {
        [JsonPropertyName("barDia")] public int BarDia { get; set; } = 20;
        [JsonPropertyName("barsAlongB")] public int BarsAlongB { get; set; } = 2;
        [JsonPropertyName("barsAlongH")] public int BarsAlongH { get; set; } = 2;
        /// <summary>Round columns: bars round the circle.</summary>
        [JsonPropertyName("barCount")] public int BarCount { get; set; } = 6;
        [JsonPropertyName("linkDia")] public int LinkDia { get; set; } = 8;
        [JsonPropertyName("cover")] public double Cover { get; set; } = 40;
        [JsonPropertyName("fck")] public int Fck { get; set; } = 32;
        [JsonPropertyName("fyk")] public int Fyk { get; set; } = 500;
    }

    public sealed class ColumnDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        [JsonPropertyName("elementId")] public string ElementId { get; set; } = "";
        [JsonPropertyName("x")] public double X { get; set; }
        [JsonPropertyName("y")] public double Y { get; set; }
        [JsonPropertyName("b")] public double B { get; set; }
        [JsonPropertyName("h")] public double H { get; set; }
        [JsonPropertyName("zBase")] public double ZBase { get; set; }
        [JsonPropertyName("zTop")] public double ZTop { get; set; }
        /// <summary>Circular section diameter; 0 = rectangular b x h.</summary>
        [JsonPropertyName("diameter")]
        [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingDefault)]
        public double Diameter { get; set; }
        [JsonPropertyName("design")] public ColumnDesignDto Design { get; set; } = new();
    }

    public sealed class BarLayerDto
    {
        [JsonPropertyName("count")] public int Count { get; set; }
        [JsonPropertyName("dia")] public int Dia { get; set; }
    }

    public sealed class BeamDesignDto
    {
        [JsonPropertyName("bottom")] public BarLayerDto Bottom { get; set; } = new() { Count = 3, Dia = 20 };
        [JsonPropertyName("top")] public BarLayerDto Top { get; set; } = new() { Count = 2, Dia = 16 };
        [JsonPropertyName("linkDia")] public int LinkDia { get; set; } = 8;
        [JsonPropertyName("linkSpacing")] public double LinkSpacing { get; set; } = 200;
        [JsonPropertyName("cover")] public double Cover { get; set; } = 30;
        [JsonPropertyName("fck")] public int Fck { get; set; } = 32;
        [JsonPropertyName("fyk")] public int Fyk { get; set; } = 500;
    }

    public sealed class BeamDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        [JsonPropertyName("elementId")] public string ElementId { get; set; } = "";
        /// <summary>No RCD design parameters: a recognised construction system's design replaces the defaults.</summary>
        [JsonPropertyName("designDefault")] public bool DesignDefault { get; set; }
        [JsonPropertyName("design")] public BeamDesignDto Design { get; set; } = new();
    }

    public sealed class BarMatDto
    {
        [JsonPropertyName("dia")] public int Dia { get; set; }
        [JsonPropertyName("spacing")] public double Spacing { get; set; }
    }

    public sealed class SlabDesignDto
    {
        [JsonPropertyName("b1")] public BarMatDto B1 { get; set; } = new() { Dia = 12, Spacing = 200 };
        [JsonPropertyName("b2")] public BarMatDto B2 { get; set; } = new() { Dia = 12, Spacing = 200 };
        [JsonPropertyName("t1")] public BarMatDto T1 { get; set; } = new() { Dia = 12, Spacing = 200 };
        [JsonPropertyName("t2")] public BarMatDto T2 { get; set; } = new() { Dia = 12, Spacing = 200 };
        [JsonPropertyName("coverBottom")] public double CoverBottom { get; set; } = 25;
        [JsonPropertyName("coverTop")] public double CoverTop { get; set; } = 25;
        [JsonPropertyName("freeEdgeUBars")] public bool FreeEdgeUBars { get; set; } = true;
        [JsonPropertyName("fck")] public int Fck { get; set; } = 32;
        [JsonPropertyName("fyk")] public int Fyk { get; set; } = 500;
    }

    public sealed class SlabDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        [JsonPropertyName("elementId")] public string ElementId { get; set; } = "";
        /// <summary>No RCD design parameters: a recognised construction system's design replaces the defaults.</summary>
        [JsonPropertyName("designDefault")] public bool DesignDefault { get; set; }
        [JsonPropertyName("design")] public SlabDesignDto Design { get; set; } = new();
    }

    public sealed class WallDesignDto
    {
        [JsonPropertyName("vertical")] public BarMatDto Vertical { get; set; } = new() { Dia = 12, Spacing = 200 };
        [JsonPropertyName("horizontal")] public BarMatDto Horizontal { get; set; } = new() { Dia = 10, Spacing = 200 };
        [JsonPropertyName("cover")] public double Cover { get; set; } = 30;
        [JsonPropertyName("fck")] public int Fck { get; set; } = 32;
        [JsonPropertyName("fyk")] public int Fyk { get; set; } = 500;
    }

    public sealed class WallDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        [JsonPropertyName("elementId")] public string ElementId { get; set; } = "";
        /// <summary>No RCD design parameters: a recognised construction system's design replaces the defaults.</summary>
        [JsonPropertyName("designDefault")] public bool DesignDefault { get; set; }
        [JsonPropertyName("design")] public WallDesignDto Design { get; set; } = new();
    }

    public sealed class DetailGroupDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        [JsonPropertyName("name")] public string Name { get; set; } = "";
        [JsonPropertyName("members")] public List<string> Members { get; set; } = new();
    }

    /// <summary>User override at a beam/beam or wall/wall junction: which member is primary
    /// (the primary beam, or the through wall).</summary>
    public sealed class JunctionDto
    {
        [JsonPropertyName("members")] public List<string> Members { get; set; } = new();
        [JsonPropertyName("primary")] public string Primary { get; set; } = "";
    }

    /// <summary>Edits the user's junction overrides (pure; no Revit API).</summary>
    public static class Junctions
    {
        /// <summary>Makes <paramref name="primary"/> the primary member where it meets <paramref name="other"/>,
        /// replacing any earlier choice for the pair.</summary>
        public static void SetPrimary(List<JunctionDto> overrides, string primary, string other)
        {
            overrides.RemoveAll(o => o.Members.Count == 2 && o.Members.Contains(primary) && o.Members.Contains(other));
            overrides.Add(new JunctionDto { Members = new List<string> { primary, other }, Primary = primary });
        }

        /// <summary>Removes the choice for the pair, so the automatic rule applies again.</summary>
        public static bool Clear(List<JunctionDto> overrides, string a, string b) =>
            overrides.RemoveAll(o => o.Members.Count == 2 && o.Members.Contains(a) && o.Members.Contains(b)) > 0;
    }

    /// <summary>The engineer's edit to a generated bar, read back from Revit and replayed on every run.</summary>
    public sealed class BarOverrideDto
    {
        [JsonPropertyName("bar")] public string Bar { get; set; } = "";
        /// <summary>remove, move or diameter.</summary>
        [JsonPropertyName("edit")] public string Edit { get; set; } = "move";
        /// <summary>Move: translation of the whole bar (mm).</summary>
        [JsonPropertyName("offset")]
        [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
        public double[]? Offset { get; set; }
        /// <summary>Diameter: the new size (mm).</summary>
        [JsonPropertyName("dia")]
        [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
        public int? Dia { get; set; }
        [JsonPropertyName("note")] public string Note { get; set; } = "";
    }

    /// <summary>Edits the saved bar overrides (pure; no Revit API).</summary>
    public static class BarOverrides
    {
        /// <summary>Adds edits found this run to the saved ones. Each found move is measured from where the
        /// engine last put the bar (saved offset included), so it adds to the saved offset; a size or a
        /// removal replaces any earlier edit of that kind. A removal drops the bar's other edits.</summary>
        public static void Merge(List<BarOverrideDto> saved, IEnumerable<BarOverrideDto> found)
        {
            foreach (var f in found)
            {
                if (f.Edit == "remove") saved.RemoveAll(o => o.Bar == f.Bar);
                var same = saved.FirstOrDefault(o => o.Bar == f.Bar && o.Edit == f.Edit);
                if (same == null)
                {
                    saved.Add(f);
                    continue;
                }
                if (f.Edit == "move" && f.Offset != null)
                {
                    var o = same.Offset ?? new double[] { 0, 0, 0 };
                    same.Offset = new[] { o[0] + f.Offset[0], o[1] + f.Offset[1], o[2] + f.Offset[2] };
                }
                else if (f.Edit == "diameter") same.Dia = f.Dia;
                same.Note = f.Note;
            }
        }

        /// <summary>Removes every edit of the given bars, so the engine details them afresh.</summary>
        public static int Clear(List<BarOverrideDto> saved, ICollection<string> barIds) =>
            saved.RemoveAll(o => barIds.Contains(o.Bar));
    }

    public sealed class OpeningDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        // The wall or slab element the opening passes through.
        [JsonPropertyName("element")] public string Element { get; set; } = "";
        [JsonPropertyName("box")] public BoxDto Box { get; set; } = new();
        [JsonPropertyName("externalId")] public string ExternalId { get; set; } = "";
    }

    public sealed class CastInDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        [JsonPropertyName("type")] public string Type { get; set; } = "Other";
        [JsonPropertyName("box")] public BoxDto Box { get; set; } = new();
        [JsonPropertyName("description")] public string Description { get; set; } = "";
        [JsonPropertyName("externalId")] public string ExternalId { get; set; } = "";
        // In the model: optional user override. In the result: the pour it is cast in.
        [JsonPropertyName("pour")] public string? Pour { get; set; }
    }

    /// <summary>A user detailing zone: a slab layer detailed differently over a region (strip or added bars).</summary>
    public sealed class ZoneDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        [JsonPropertyName("name")] public string Name { get; set; } = "";
        /// <summary>Slab member id; empty = every slab the region overlaps.</summary>
        [JsonPropertyName("member")] public string Member { get; set; } = "";
        [JsonPropertyName("layer")] public string Layer { get; set; } = "B1";
        [JsonPropertyName("mode")] public string Mode { get; set; } = "replace";
        [JsonPropertyName("bar")] public BarMatDto Bar { get; set; } = new();
        [JsonPropertyName("region")] public BoxDto Region { get; set; } = new();
        [JsonPropertyName("priority")] public int Priority { get; set; }
        [JsonPropertyName("externalId")] public string ExternalId { get; set; } = "";
    }

    /// <summary>Another discipline's element (MEP, steel, precast) the bars must keep clear of.</summary>
    public sealed class ObstructionDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        [JsonPropertyName("discipline")] public string Discipline { get; set; } = "Other";
        [JsonPropertyName("box")] public BoxDto Box { get; set; } = new();
        [JsonPropertyName("description")] public string Description { get; set; } = "";
        [JsonPropertyName("externalId")] public string ExternalId { get; set; } = "";
        [JsonPropertyName("source")] public string Source { get; set; } = "";
        /// <summary>Real shape as convex pieces; null = the box.</summary>
        [JsonPropertyName("pieces")]
        [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
        public List<PieceDto>? Pieces { get; set; }
    }

    public sealed class ModelDto
    {
        [JsonPropertyName("schema")] public string Schema { get; set; } = "rcd.model/1";
        [JsonPropertyName("units")] public string Units { get; set; } = "mm";
        [JsonPropertyName("elements")] public List<ElementDto> Elements { get; set; } = new();
        // Kept as raw JSON: the add-in stores and replays the user's recipe without interpreting it.
        [JsonPropertyName("pourRecipe")] public JsonArray PourRecipe { get; set; } = new();
        [JsonPropertyName("columns")] public List<ColumnDto> Columns { get; set; } = new();
        [JsonPropertyName("beams")] public List<BeamDto> Beams { get; set; } = new();
        [JsonPropertyName("slabs")] public List<SlabDto> Slabs { get; set; } = new();
        [JsonPropertyName("walls")] public List<WallDto> Walls { get; set; } = new();
        // Pile caps and piles are added by the engine from recognised construction systems; kept raw.
        [JsonPropertyName("pileCaps")] public JsonArray PileCaps { get; set; } = new();
        [JsonPropertyName("piles")] public JsonArray Piles { get; set; } = new();
        // The company's type-name table (pattern -> system or role), checked before the shipped one.
        [JsonPropertyName("systemMappings")] public List<TypeMappingDto> SystemMappings { get; set; } = new();
        [JsonPropertyName("detailGroups")] public List<DetailGroupDto> DetailGroups { get; set; } = new();
        [JsonPropertyName("castIns")] public List<CastInDto> CastIns { get; set; } = new();
        [JsonPropertyName("obstructions")] public List<ObstructionDto> Obstructions { get; set; } = new();
        [JsonPropertyName("zones")] public List<ZoneDto> Zones { get; set; } = new();
        [JsonPropertyName("openings")] public List<OpeningDto> Openings { get; set; } = new();
        [JsonPropertyName("junctions")] public List<JunctionDto> Junctions { get; set; } = new();
        [JsonPropertyName("barOverrides")] public List<BarOverrideDto> BarOverrides { get; set; } = new();
        [JsonPropertyName("standard")] public JsonObject? Standard { get; set; }
        // Drawing styles (project/sheets/views/members). Kept raw: the add-in stores and passes it through.
        [JsonPropertyName("presentation")] public JsonObject? Presentation { get; set; }
        // Tolerances and approved findings: passed through, kept with the recipe.
        [JsonPropertyName("clashRules")] public JsonObject? ClashRules { get; set; }
        // Sheets of views (kept raw, like presentation).
        [JsonPropertyName("drawings")] public JsonObject? Drawings { get; set; }
    }

    public sealed class ExportHostDto
    {
        [JsonPropertyName("elementId")] public string ElementId { get; set; } = "";
        [JsonPropertyName("externalId")] public string ExternalId { get; set; } = "";
    }

    public sealed class ShapeDto
    {
        [JsonPropertyName("code")] public string Code { get; set; } = "";
        [JsonPropertyName("A")] public double A { get; set; }
        [JsonPropertyName("B")] public double B { get; set; }
        [JsonPropertyName("C")] public double C { get; set; }
        [JsonPropertyName("D")] public double D { get; set; }
        [JsonPropertyName("E")] public double E { get; set; }
    }

    public sealed class BarRangeDto
    {
        [JsonPropertyName("count")] public int Count { get; set; }
        [JsonPropertyName("from")] public double[] From { get; set; } = { 0, 0, 0 };
        [JsonPropertyName("to")] public double[] To { get; set; } = { 0, 0, 0 };
    }

    public sealed class BarDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        [JsonPropertyName("mark")] public string Mark { get; set; } = "";
        [JsonPropertyName("member")] public string Member { get; set; } = "";
        [JsonPropertyName("role")] public string Role { get; set; } = "";
        [JsonPropertyName("dia")] public int Dia { get; set; }
        [JsonPropertyName("count")] public int Count { get; set; } = 1;
        [JsonPropertyName("shape")] public ShapeDto Shape { get; set; } = new();
        [JsonPropertyName("length")] public double Length { get; set; }
        [JsonPropertyName("path")] public List<double[]> Path { get; set; } = new();
        [JsonPropertyName("hostPour")] public string HostPour { get; set; } = "";
        [JsonPropertyName("pours")] public List<string> Pours { get; set; } = new();
        [JsonPropertyName("exportHost")] public ExportHostDto ExportHost { get; set; } = new();
        // True for the representative bar of its Typical set (member, mark, pour).
        [JsonPropertyName("typical")] public bool Typical { get; set; }
        // On a representative whose set has 2+ bars: how many and where the range line runs.
        [JsonPropertyName("range")]
        [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
        public BarRangeDto? Range { get; set; }
        // True when the engineer moved or resized it (a bar override): the engine left it in place.
        [JsonPropertyName("edited")] public bool Edited { get; set; }
        // Changes only when what the rebar is built from changes: equal = keep the rebar.
        [JsonPropertyName("signature")] public string Signature { get; set; } = "";
    }

    /// <summary>A plane where pours meet inside an element, over `extent` (flat on the plane).</summary>
    public sealed class CutDto
    {
        /// <summary>X, Y, Z, or "tilted" (a raking joint: see Plane).</summary>
        [JsonPropertyName("axis")] public string Axis { get; set; } = "Z";
        [JsonPropertyName("at")] public double At { get; set; }
        [JsonPropertyName("plane")] public PlaneDto? Plane { get; set; }
        [JsonPropertyName("extent")] public BoxDto Extent { get; set; } = new();
    }

    /// <summary>An element the pours cut: where to divide it into Revit parts.</summary>
    public sealed class PartCutsDto
    {
        [JsonPropertyName("element")] public string Element { get; set; } = "";
        [JsonPropertyName("externalId")] public string ExternalId { get; set; } = "";
        [JsonPropertyName("box")] public BoxDto Box { get; set; } = new();
        [JsonPropertyName("cuts")] public List<CutDto> Cuts { get; set; } = new();
        // Changes when the cuts change: parts made for another signature are re-divided.
        [JsonPropertyName("signature")] public string Signature { get; set; } = "";
    }

    /// <summary>A view as resolved by the engine: what it frames, how it looks, its style.</summary>
    public sealed class ResultViewDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        [JsonPropertyName("kind")] public string Kind { get; set; } = "";
        [JsonPropertyName("target")] public string Target { get; set; } = "";
        [JsonPropertyName("style")] public string Style { get; set; } = "AllBars";
        // Axis the view looks along: "X" or "Y" (sections), "Z" (looking down: plans).
        [JsonPropertyName("lookAlong")] public string LookAlong { get; set; } = "Y";
        // Viewer on the high-coordinate side of the look axis (far-face wall elevations).
        [JsonPropertyName("fromHigh")] public bool FromHigh { get; set; }
        [JsonPropertyName("box")] public BoxDto Box { get; set; } = new();
        /// <summary>Paper sheets: where the view goes, mm from the sheet's top left.</summary>
        [JsonPropertyName("place")] public PlaceDto? Place { get; set; }
    }

    public sealed class PlaceDto
    {
        [JsonPropertyName("x")] public double X { get; set; }
        [JsonPropertyName("y")] public double Y { get; set; }
        [JsonPropertyName("width")] public double Width { get; set; }
        [JsonPropertyName("height")] public double Height { get; set; }
    }

    public sealed class TitleBlockDto
    {
        [JsonPropertyName("company")] public string Company { get; set; } = "";
        [JsonPropertyName("project")] public string Project { get; set; } = "";
        [JsonPropertyName("drawnBy")] public string DrawnBy { get; set; } = "";
        [JsonPropertyName("checkedBy")] public string CheckedBy { get; set; } = "";
        [JsonPropertyName("date")] public string Date { get; set; } = "";
        [JsonPropertyName("revision")] public string Revision { get; set; } = "";
        [JsonPropertyName("status")] public string Status { get; set; } = "";
    }

    public sealed class ResultSheetDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        [JsonPropertyName("title")] public string Title { get; set; } = "";
        [JsonPropertyName("style")] public string Style { get; set; } = "AllBars";
        [JsonPropertyName("views")] public List<ResultViewDto> Views { get; set; } = new();
        // Paper sheets only (null otherwise): A0..A4, its size in mm, the 1:scale of its views.
        [JsonPropertyName("size")] public string? Size { get; set; }
        [JsonPropertyName("paper")] public double[]? Paper { get; set; }
        [JsonPropertyName("scale")] public int? Scale { get; set; }
        [JsonPropertyName("revision")] public string? Revision { get; set; }
    }

    public sealed class ResultDrawingsDto
    {
        [JsonPropertyName("sheets")] public List<ResultSheetDto> Sheets { get; set; } = new();
        [JsonPropertyName("titleBlock")] public TitleBlockDto TitleBlock { get; set; } = new();
    }

    public sealed class PourDto
    {
        [JsonPropertyName("id")] public string Id { get; set; } = "";
        [JsonPropertyName("name")] public string Name { get; set; } = "";
        [JsonPropertyName("sequence")] public int Sequence { get; set; }
        [JsonPropertyName("kind")] public string Kind { get; set; } = "";
        [JsonPropertyName("sourceElements")] public List<string> SourceElements { get; set; } = new();
        /// <summary>Bounds of each piece.</summary>
        [JsonPropertyName("boxes")] public List<BoxDto> Boxes { get; set; } = new();
        /// <summary>The pieces, when any has a sloped face; null when every piece is its box.</summary>
        [JsonPropertyName("pieces")] public List<PieceDto>? Pieces { get; set; }
        [JsonPropertyName("interactions")] public List<PourInteractionDto> Interactions { get; set; } = new();
    }

    public sealed class PourInteractionDto
    {
        [JsonPropertyName("pour")] public string Pour { get; set; } = "";
        [JsonPropertyName("touches")] public bool Touches { get; set; }
        [JsonPropertyName("barsOut")] public int BarsOut { get; set; }
        [JsonPropertyName("barsIn")] public int BarsIn { get; set; }
    }

    public sealed class IssueDto
    {
        [JsonPropertyName("severity")] public string Severity { get; set; } = "";
        [JsonPropertyName("member")] public string Member { get; set; } = "";
        [JsonPropertyName("message")] public string Message { get; set; } = "";
        // Clash / cover findings: the bars involved and the worst location (mm).
        [JsonPropertyName("bars")] public List<string> Bars { get; set; } = new();
        [JsonPropertyName("at")] public double[]? At { get; set; }
        // Stable id of the finding, for approvals (clashRules.approved).
        [JsonPropertyName("key")] public string? Key { get; set; }
        // "new" / "active" against the last run, "resolved" for findings gone since; null otherwise.
        [JsonPropertyName("status")] public string? Status { get; set; }
    }

    public sealed class TypeMappingDto
    {
        [JsonPropertyName("pattern")] public string Pattern { get; set; } = "";
        [JsonPropertyName("target")] public string Target { get; set; } = "";
    }

    /// <summary>An element the engine recognised as part of a construction system.</summary>
    public sealed class SystemMatchDto
    {
        [JsonPropertyName("element")] public string Element { get; set; } = "";
        [JsonPropertyName("externalId")] public string ExternalId { get; set; } = "";
        [JsonPropertyName("system")] public string System { get; set; } = "";
        [JsonPropertyName("role")] public string Role { get; set; } = "";
        /// <summary>Tag, Mapping, HostData or Geometry.</summary>
        [JsonPropertyName("recognisedBy")] public string RecognisedBy { get; set; } = "";
        [JsonPropertyName("why")] public string Why { get; set; } = "";
        [JsonPropertyName("instance")] public string? Instance { get; set; }
    }

    /// <summary>Summary lines for the construction systems in a result (pure; no Revit API).</summary>
    public static class Systems
    {
        /// <summary>One line per system: "PiledFoundation: 2 PileCap, 4 Pile, 3 GroundBeam (by geometry 7, tag 2)".
        /// Lift pits are counted by instance.</summary>
        public static List<string> Describe(IReadOnlyList<SystemMatchDto> matches)
        {
            var lines = new List<string>();
            foreach (var system in matches.Select(m => m.System).Distinct())
            {
                var of = matches.Where(m => m.System == system).ToList();
                var roles = string.Join(", ", of.GroupBy(m => m.Role).Select(g => $"{g.Count()} {g.Key}"));
                var by = string.Join(", ", of.GroupBy(m => m.RecognisedBy).Select(g => $"{g.Key.ToLowerInvariant()} {g.Count()}"));
                var instances = of.Where(m => !string.IsNullOrEmpty(m.Instance)).Select(m => m.Instance).Distinct().Count();
                var count = instances > 0 ? $" x{instances}" : "";
                lines.Add($"{system}{count}: {roles} (by {by})");
            }
            return lines;
        }
    }

    public sealed class ResultDto
    {
        [JsonPropertyName("schema")] public string Schema { get; set; } = "";
        [JsonPropertyName("pours")] public List<PourDto> Pours { get; set; } = new();
        [JsonPropertyName("bars")] public List<BarDto> Bars { get; set; } = new();
        [JsonPropertyName("castIns")] public List<CastInDto> CastIns { get; set; } = new();
        [JsonPropertyName("issues")] public List<IssueDto> Issues { get; set; } = new();
        [JsonPropertyName("drawings")] public ResultDrawingsDto Drawings { get; set; } = new();
        // Member id -> style, overriding the view's style for that member's bars.
        [JsonPropertyName("memberStyles")] public Dictionary<string, string> MemberStyles { get; set; } = new();
        // Keys of the open clash / cover findings: stored as clashRules.previousKeys for the next run.
        [JsonPropertyName("openFindingKeys")] public List<string> OpenFindingKeys { get; set; } = new();
        [JsonPropertyName("partCuts")] public List<PartCutsDto> PartCuts { get; set; } = new();
        [JsonPropertyName("systems")] public List<SystemMatchDto> Systems { get; set; } = new();
    }

    /// <summary>One record of the engine's log (rcd.log/1).</summary>
    public sealed class LogRecordDto
    {
        [JsonPropertyName("level")] public string Level { get; set; } = "INFO";
        [JsonPropertyName("stage")] public string Stage { get; set; } = "";
        [JsonPropertyName("message")] public string Message { get; set; } = "";
        [JsonPropertyName("ms")] public double? Ms { get; set; }
    }

    /// <summary>The engine's log of one run: stages, counts, timings, and the stage that failed.</summary>
    public sealed class LogDto
    {
        [JsonPropertyName("schema")] public string Schema { get; set; } = "";
        [JsonPropertyName("records")] public List<LogRecordDto> Records { get; set; } = new();
    }

    /// <summary>A proposed pour recipe (rcd.recipe/1, from rcd_propose_pours).</summary>
    public sealed class RecipeDto
    {
        [JsonPropertyName("schema")] public string Schema { get; set; } = "";
        [JsonPropertyName("pourRecipe")] public JsonArray PourRecipe { get; set; } = new();
    }

    public static class Json
    {
        public static readonly JsonSerializerOptions Options = new()
        {
            WriteIndented = true,
            DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull,
        };

        public static string Write(ModelDto model) => JsonSerializer.Serialize(model, Options);

        public static ResultDto ReadResult(string json) =>
            JsonSerializer.Deserialize<ResultDto>(json, Options) ?? new ResultDto();

        public static ModelDto? ReadModel(string json) => JsonSerializer.Deserialize<ModelDto>(json, Options);

        public static RecipeDto ReadRecipe(string json) =>
            JsonSerializer.Deserialize<RecipeDto>(json, Options) ?? new RecipeDto();

        public static LogDto ReadLog(string json) =>
            JsonSerializer.Deserialize<LogDto>(json, Options) ?? new LogDto();
    }
}
