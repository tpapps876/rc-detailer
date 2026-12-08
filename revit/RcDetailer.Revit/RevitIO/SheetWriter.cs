using System;
using System.Collections.Generic;
using System.Linq;
using Autodesk.Revit.DB;
using Autodesk.Revit.DB.Structure;
using RcDetailer.Revit.Exchange;

namespace RcDetailer.Revit.RevitIO
{
    /// <summary>
    /// Engine drawing set → Revit sheets and section views. The engine decides what each view
    /// frames, which way it looks and its style; this class only maps them:
    ///  * AllBars: fine detail level, every bar.
    ///  * SingleLine: coarse detail level (Revit draws rebar as single lines).
    ///  * Typical: fine, bars that are not their set's representative are hidden.
    ///  * Pour views: bars not hosted by the pour are halftone (context).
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

            var sectionType = new FilteredElementCollector(_doc).OfClass(typeof(ViewFamilyType)).Cast<ViewFamilyType>()
                .FirstOrDefault(t => t.ViewFamily == ViewFamily.Section)
                ?? throw new InvalidOperationException("No section view type in this project.");
            var titleBlock = new FilteredElementCollector(_doc).OfCategory(BuiltInCategory.OST_TitleBlocks)
                .WhereElementIsElementType().FirstElementId();

            foreach (var sheetDto in result.Drawings.Sheets)
            {
                var sheet = FindSheet(sheetDto.Id) ?? CreateSheet(sheetDto, titleBlock);
                sheet.Name = sheetDto.Title;
                var slot = 0;
                foreach (var viewDto in sheetDto.Views)
                {
                    var view = FindView(viewDto.Id) ?? CreateView(viewDto, sectionType.Id);
                    Frame(view, viewDto);
                    ApplyStyle(view, viewDto, rebar.Select(x => (x.Rebar, bars[x.BarId!])).ToList(), result.MemberStyles);
                    if (Viewport.CanAddViewToSheet(_doc, sheet.Id, view.Id))
                        Viewport.Create(_doc, sheet.Id, view.Id, new XYZ(0.4 + 0.9 * slot, 0.5, 0));
                    slot++;
                }
            }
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

        private ViewSection? FindView(string id) =>
            new FilteredElementCollector(_doc).OfClass(typeof(ViewSection)).Cast<ViewSection>()
                .FirstOrDefault(v => !v.IsTemplate && v.Name == ViewName(id));

        private ViewSection CreateView(ResultViewDto dto, ElementId sectionType)
        {
            var view = ViewSection.CreateSection(_doc, sectionType, SectionBox(dto));
            view.Name = ViewName(dto.Id);
            ViewsCreated++;
            return view;
        }

        /// <summary>
        /// Section box for the engine's view region. The viewer stands on the lower-coordinate
        /// side of the look axis (as in the engine's SVG views); BasisX x BasisY = BasisZ, the
        /// view direction (towards the viewer). The cut plane is the region's near face.
        /// </summary>
        private static BoundingBoxXYZ SectionBox(ResultViewDto dto)
        {
            var min = Units.ToXyz(dto.Box.Min);
            var max = Units.ToXyz(dto.Box.Max);
            var lookX = dto.LookAlong == "X";
            var basisZ = lookX ? -XYZ.BasisX : -XYZ.BasisY;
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

        private static void Frame(ViewSection view, ResultViewDto dto)
        {
            view.CropBoxActive = true;
            view.CropBoxVisible = false;
            view.CropBox = SectionBox(dto);
        }

        private void ApplyStyle(View view, ResultViewDto dto, List<(Rebar Rebar, BarDto Bar)> rebar,
                                IReadOnlyDictionary<string, string> memberStyles)
        {
            view.DetailLevel = dto.Style == "SingleLine" ? ViewDetailLevel.Coarse : ViewDetailLevel.Fine;

            // Start from everything shown, then hide what this view's style leaves out.
            var hidden = rebar.Where(x => x.Rebar.IsHidden(view)).Select(x => x.Rebar.Id).ToList();
            if (hidden.Count > 0) view.UnhideElements(hidden);

            var hide = new List<ElementId>();
            var halftone = new OverrideGraphicSettings().SetHalftone(true);
            var normal = new OverrideGraphicSettings();
            var singleLineInFine = false;
            foreach (var (r, bar) in rebar)
            {
                var style = memberStyles.TryGetValue(bar.Member, out var s) ? s : dto.Style;
                if (style == "Typical" && !bar.Typical) hide.Add(r.Id);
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
