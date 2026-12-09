using System;
using System.Collections.Generic;
using System.Linq;
using Autodesk.Revit.DB;
using Autodesk.Revit.DB.Structure;
using RcDetailer.Revit.Exchange;

namespace RcDetailer.Revit.RevitIO
{
    /// <summary>
    /// Engine drawing set → Revit sheets, section views and plan views. The engine decides what each view
    /// frames, which way it looks and its style; this class only maps them:
    ///  * AllBars: fine detail level, every bar.
    ///  * SingleLine: coarse detail level (Revit draws rebar as single lines).
    ///  * Typical: fine, bars that are not their set's representative are hidden.
    ///  * BarRange: every bar hidden; each set's range drawn as a detail line with an "n x mark"
    ///    note (from the result's `range`), replaced on every run.
    ///  * SectionOnly: bars shown in Section views only (Revit draws them cut or beyond the cut),
    ///    hidden in every other view.
    ///  * Pour views: bars not hosted by the pour are halftone (context).
    /// Views looking along X/Y become sections (cut plane at the region's near face); views
    /// looking along Z (slab plans, column sections) become structural plans whose view range is
    /// the region's height, on the nearest level at or below the cut.
    /// Sheets and views are found again by name ("RCD-&lt;sheet&gt;", "RCD &lt;view&gt;"), so a re-run updates them.
    /// </summary>
    internal sealed class SheetWriter
    {
        private readonly Document _doc;

        public int SheetsCreated { get; private set; }
        public int ViewsCreated { get; private set; }
        public List<string> Warnings { get; } = new();

        public SheetWriter(Document doc) => _doc = doc;

        /// <summary>Call inside a transaction.</summary>
        public void Write(ResultDto result)
        {
            var bars = result.Bars.ToDictionary(b => b.Id);
            var rebar = new FilteredElementCollector(_doc).OfClass(typeof(Rebar)).Cast<Rebar>()
                .Select(r => (Rebar: r, BarId: ProjectStore.BarIdOf(r)))
                .Where(x => x.BarId != null && bars.ContainsKey(x.BarId))
                .ToList();
            if (rebar.Count == 0) Warnings.Add("No RC Detailer rebar found: run 'Detail rebar' first.");

            var viewTypes = new FilteredElementCollector(_doc).OfClass(typeof(ViewFamilyType)).Cast<ViewFamilyType>().ToList();
            var sectionType = viewTypes.FirstOrDefault(t => t.ViewFamily == ViewFamily.Section)
                ?? throw new InvalidOperationException("No section view type in this project.");
            var planType = viewTypes.FirstOrDefault(t => t.ViewFamily == ViewFamily.StructuralPlan)
                ?? viewTypes.FirstOrDefault(t => t.ViewFamily == ViewFamily.FloorPlan);
            var titleBlocks = new FilteredElementCollector(_doc).OfCategory(BuiltInCategory.OST_TitleBlocks)
                .WhereElementIsElementType().Cast<ElementType>().ToList();

            foreach (var sheetDto in result.Drawings.Sheets)
            {
                var titleBlock = TitleBlockFor(titleBlocks, sheetDto.Size);
                var sheet = FindSheet(sheetDto.Id) ?? CreateSheet(sheetDto, titleBlock);
                sheet.Name = sheetDto.Title;
                UseTitleBlock(sheet, titleBlock);
                FillTitleBlock(sheet, result.Drawings.TitleBlock);
                var slot = 0;
                foreach (var viewDto in sheetDto.Views)
                {
                    var view = FindView(viewDto.Id) ?? CreateView(viewDto, sectionType.Id, planType?.Id);
                    if (view == null) continue;
                    Frame(view, viewDto);
                    if (sheetDto.Scale is int scale && scale > 0) view.Scale = scale;
                    ApplyStyle(view, viewDto, rebar.Select(x => (x.Rebar, bars[x.BarId!])).ToList(), result.MemberStyles);
                    // Paper sheets: the engine's place (centre, y up from the sheet's bottom); else side by side.
                    var centre = viewDto.Place is PlaceDto p && sheetDto.Paper is { Length: 2 } paper
                        ? new XYZ(Units.ToFeet(p.X + p.Width / 2), Units.ToFeet(paper[1] - p.Y - p.Height / 2), 0)
                        : new XYZ(0.4 + 0.9 * slot, 0.5, 0);
                    var existing = new FilteredElementCollector(_doc, sheet.Id).OfClass(typeof(Viewport)).Cast<Viewport>()
                        .FirstOrDefault(v => v.ViewId == view.Id);
                    if (existing != null) existing.SetBoxCenter(centre);
                    else if (Viewport.CanAddViewToSheet(_doc, sheet.Id, view.Id)) Viewport.Create(_doc, sheet.Id, view.Id, centre);
                    slot++;
                }
            }
        }

        private static bool InBox(BoxDto box, double[] p) =>
            Enumerable.Range(0, 3).All(i => p[i] >= box.Min[i] - 1 && p[i] <= box.Max[i] + 1);

        /// <summary>A set's range line and "n x mark" note in the view's plane (BarRange style).</summary>
        private void DrawRange(View view, BarDto bar)
        {
            XYZ OnPlane(double[] mm)
            {
                var p = Units.ToXyz(mm);
                var n = view.ViewDirection;
                return p - n * n.DotProduct(p - view.Origin);
            }
            double[] Mid(IReadOnlyList<double[]> path) => Enumerable.Range(0, 3)
                .Select(i => (path.Min(q => q[i]) + path.Max(q => q[i])) / 2).ToArray();

            var from = OnPlane(bar.Range?.From ?? Mid(bar.Path));
            var to = OnPlane(bar.Range?.To ?? Mid(bar.Path));
            if (from.DistanceTo(to) > _doc.Application.ShortCurveTolerance)
                ProjectStore.TagAnnotation(_doc.Create.NewDetailCurve(view, Line.CreateBound(from, to)), "range");
            var text = $"{bar.Range?.Count ?? bar.Count} x {bar.Mark}";
            var noteType = _doc.GetDefaultElementTypeId(ElementTypeGroup.TextNoteType);
            ProjectStore.TagAnnotation(TextNote.Create(_doc, view.Id, (from + to) / 2, text, noteType), "label");
        }

        /// <summary>The title block type for a paper size: the first whose family or type name has
        /// the size in it (e.g. "A1"), else the project's first title block.</summary>
        private static ElementId TitleBlockFor(List<ElementType> types, string? size)
        {
            var match = string.IsNullOrEmpty(size)
                ? null
                : types.FirstOrDefault(t => (t.FamilyName + " " + t.Name).Contains(size!, StringComparison.OrdinalIgnoreCase));
            return (match ?? types.FirstOrDefault())?.Id ?? ElementId.InvalidElementId;
        }

        private void UseTitleBlock(ViewSheet sheet, ElementId type)
        {
            if (type == ElementId.InvalidElementId) return;
            var instance = new FilteredElementCollector(_doc, sheet.Id).OfCategory(BuiltInCategory.OST_TitleBlocks)
                .WhereElementIsNotElementType().FirstOrDefault();
            if (instance != null && instance.GetTypeId() != type) instance.ChangeTypeId(type);
        }

        /// <summary>Sheet fields Revit has built in: drawn by, checked by, issue date. Company,
        /// project and status are the project's information; revisions stay Revit's own.</summary>
        private static void FillTitleBlock(ViewSheet sheet, TitleBlockDto tb)
        {
            void Set(BuiltInParameter id, string value)
            {
                var p = sheet.get_Parameter(id);
                if (p != null && !p.IsReadOnly && !string.IsNullOrEmpty(value)) p.Set(value);
            }
            Set(BuiltInParameter.SHEET_DRAWN_BY, tb.DrawnBy);
            Set(BuiltInParameter.SHEET_CHECKED_BY, tb.CheckedBy);
            Set(BuiltInParameter.SHEET_ISSUE_DATE, tb.Date);
        }

        private static string SheetNumber(string id) => "RCD-" + id;
        private static string ViewName(string id) => "RCD " + id;

        private ViewSheet? FindSheet(string id) =>
            new FilteredElementCollector(_doc).OfClass(typeof(ViewSheet)).Cast<ViewSheet>()
                .FirstOrDefault(s => s.SheetNumber == SheetNumber(id));

        private ViewSheet CreateSheet(ResultSheetDto dto, ElementId titleBlock)
        {
            var sheet = ViewSheet.Create(_doc, titleBlock);
            sheet.SheetNumber = SheetNumber(dto.Id);
            SheetsCreated++;
            return sheet;
        }

        private static bool IsPlan(ResultViewDto dto) => dto.LookAlong == "Z";

        private View? FindView(string id) =>
            new FilteredElementCollector(_doc).OfClass(typeof(View)).Cast<View>()
                .FirstOrDefault(v => !v.IsTemplate && (v is ViewSection || v is ViewPlan) && v.Name == ViewName(id));

        private View? CreateView(ResultViewDto dto, ElementId sectionType, ElementId? planType)
        {
            View view;
            if (IsPlan(dto))
            {
                var level = LevelFor(Units.ToFeet(dto.Box.Max[2]));
                if (planType == null || level == null)
                {
                    Warnings.Add($"View {dto.Id}: needs a plan view type and a level; skipped.");
                    return null;
                }
                view = ViewPlan.Create(_doc, planType, level.Id);
            }
            else
            {
                view = ViewSection.CreateSection(_doc, sectionType, SectionBox(dto));
            }
            view.Name = ViewName(dto.Id);
            ViewsCreated++;
            return view;
        }

        /// <summary>Highest level at or below the cut, else the lowest level.</summary>
        private Level? LevelFor(double cutFeet)
        {
            var levels = new FilteredElementCollector(_doc).OfClass(typeof(Level)).Cast<Level>()
                .OrderBy(l => l.Elevation).ToList();
            return levels.LastOrDefault(l => l.Elevation <= cutFeet + 1e-6) ?? levels.FirstOrDefault();
        }

        /// <summary>
        /// Section box for the engine's view region. The viewer stands on the lower-coordinate
        /// side of the look axis (the higher side when FromHigh) (as in the engine's SVG views); BasisX x BasisY = BasisZ, the
        /// view direction (towards the viewer). The cut plane is the region's near face.
        /// Matches the engine's section frame: looking along +X, right is -Y.
        /// </summary>
        private static BoundingBoxXYZ SectionBox(ResultViewDto dto)
        {
            var min = Units.ToXyz(dto.Box.Min);
            var max = Units.ToXyz(dto.Box.Max);
            var lookX = dto.LookAlong == "X";
            // BasisZ points to the viewer: the low side normally, the high side for far faces.
            var basisZ = (lookX ? -XYZ.BasisX : -XYZ.BasisY) * (dto.FromHigh ? -1 : 1);
            var basisY = XYZ.BasisZ;
            var basisX = basisY.CrossProduct(basisZ);
            var t = Transform.Identity;
            t.Origin = (min + max) / 2;
            t.BasisX = basisX;
            t.BasisY = basisY;
            t.BasisZ = basisZ;

            var size = max - min;
            var width = lookX ? size.Y : size.X;
            var depth = lookX ? size.X : size.Y;
            return new BoundingBoxXYZ
            {
                Transform = t,
                Min = new XYZ(-width / 2, -size.Z / 2, -depth / 2),
                Max = new XYZ(width / 2, size.Z / 2, depth / 2),
            };
        }

        private static void Frame(View view, ResultViewDto dto)
        {
            view.CropBoxActive = true;
            view.CropBoxVisible = false;
            if (view is ViewPlan plan)
            {
                // Plan crop box is in model coordinates; the view range carries the slice.
                plan.CropBox = new BoundingBoxXYZ { Min = Units.ToXyz(dto.Box.Min), Max = Units.ToXyz(dto.Box.Max) };
                SetViewRange(plan, Units.ToFeet(dto.Box.Min[2]), Units.ToFeet(dto.Box.Max[2]));
            }
            else
            {
                view.CropBox = SectionBox(dto);
            }
        }

        /// <summary>Cut (and top) at the slice top, bottom and view depth at its bottom.</summary>
        private static void SetViewRange(ViewPlan plan, double bottomFeet, double cutFeet)
        {
            var levelId = plan.GenLevel.Id;
            var elevation = plan.GenLevel.Elevation;
            var range = plan.GetViewRange();
            foreach (var p in new[] { PlanViewPlane.TopClipPlane, PlanViewPlane.CutPlane,
                                      PlanViewPlane.BottomClipPlane, PlanViewPlane.ViewDepthPlane })
                range.SetLevelId(p, levelId);
            range.SetOffset(PlanViewPlane.TopClipPlane, cutFeet - elevation);
            range.SetOffset(PlanViewPlane.CutPlane, cutFeet - elevation);
            range.SetOffset(PlanViewPlane.BottomClipPlane, bottomFeet - elevation);
            range.SetOffset(PlanViewPlane.ViewDepthPlane, bottomFeet - elevation);
            plan.SetViewRange(range);
        }

        private void ApplyStyle(View view, ResultViewDto dto, List<(Rebar Rebar, BarDto Bar)> rebar,
                                IReadOnlyDictionary<string, string> memberStyles)
        {
            view.DetailLevel = dto.Style == "SingleLine" ? ViewDetailLevel.Coarse : ViewDetailLevel.Fine;

            // Start from everything shown, then hide what this view's style leaves out.
            var hidden = rebar.Where(x => x.Rebar.IsHidden(view)).Select(x => x.Rebar.Id).ToList();
            if (hidden.Count > 0) view.UnhideElements(hidden);

            var old = ProjectStore.AnnotationsIn(_doc, view);
            if (old.Count > 0) _doc.Delete(old);

            var hide = new List<ElementId>();
            var halftone = new OverrideGraphicSettings().SetHalftone(true);
            var normal = new OverrideGraphicSettings();
            var singleLineInFine = false;
            foreach (var (r, bar) in rebar)
            {
                var style = memberStyles.TryGetValue(bar.Member, out var s) ? s : dto.Style;
                if (style == "Typical" && !bar.Typical) hide.Add(r.Id);
                if (style == "SectionOnly" && dto.Kind != "Section") hide.Add(r.Id);
                if (style == "BarRange")
                {
                    hide.Add(r.Id);
                    if (bar.Typical && InBox(dto.Box, bar.Range?.From ?? bar.Path[0])) DrawRange(view, bar);
                }
                if (style == "SingleLine" && view.DetailLevel != ViewDetailLevel.Coarse) singleLineInFine = true;
                r.SetPresentationMode(view, RebarPresentationMode.All);
                var context = dto.Kind == "PourView" && bar.HostPour != dto.Target;
                view.SetElementOverrides(r.Id, context ? halftone : normal);
            }
            if (hide.Count > 0) view.HideElements(hide);
            if (singleLineInFine)
                Warnings.Add($"View {dto.Id}: a SingleLine member override is drawn solid (Revit sets single line per view).");
        }
    }
}
