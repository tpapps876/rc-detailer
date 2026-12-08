using System;
using System.Collections.Generic;
using System.Linq;
using Autodesk.Revit.DB;
using RcDetailer.Revit.Exchange;

namespace RcDetailer.Revit.RevitIO
{
    /// <summary>
    /// Divides elements into Revit parts along the engine's pour cuts (result partCuts), so each
    /// pour has its own piece of concrete and Detail rebar can host on it. Revit makes
    /// rebar-hosting parts from walls, floors and foundation slabs only; other elements keep
    /// hosting their rebar. Division happens in one sketch per element, on the plane through its
    /// middle, normal to its thin direction. Run before Detail rebar: dividing a part deletes
    /// the rebar in it. Parts made here are marked with the cut signature: when the pours change
    /// they are removed and made again (and removed where the element no longer has cuts).
    /// Parts the user made by hand are left alone.
    /// </summary>
    internal sealed class PartsWriter
    {
        private const double ExtendMm = 10;  // lines run this far past the element so they cut it
        private readonly Document _doc;

        public int Divided { get; private set; }
        public int UpToDate { get; private set; }
        public int Removed { get; private set; }
        public List<string> Notes { get; } = new();

        public PartsWriter(Document doc) => _doc = doc;

        /// <summary>Call inside a transaction.</summary>
        public void Write(ResultDto result)
        {
            // Our parts on elements the pours no longer cut: remove them.
            var cutIds = new HashSet<string>(result.PartCuts.Select(pc => pc.ExternalId));
            foreach (var e in ProjectStore.ElementsWithOurParts(_doc).ToList())
                if (!cutIds.Contains(e.UniqueId))
                {
                    RemoveParts(e);
                    Removed++;
                }

            foreach (var pc in result.PartCuts)
            {
                var element = _doc.GetElement(pc.ExternalId);
                if (element == null) continue;
                if (element is not Wall && element is not Floor)
                {
                    Notes.Add($"{pc.Element}: Revit parts of this kind cannot host rebar; not divided.");
                    continue;
                }
                if (PartUtils.HasAssociatedParts(_doc, element.Id))
                {
                    var made = ProjectStore.PartsSignatureOf(element);
                    if (made == null)
                    {
                        Notes.Add($"{pc.Element}: has parts made by hand; left as is.");
                        continue;
                    }
                    if (made == pc.Signature)
                    {
                        UpToDate++;
                        continue;
                    }
                    RemoveParts(element);  // the pours changed: divide again
                    _doc.Regenerate();
                }
                var ids = new List<ElementId> { element.Id };
                if (!PartUtils.AreElementsValidForCreateParts(_doc, ids))
                {
                    Notes.Add($"{pc.Element}: Revit cannot make parts from it.");
                    continue;
                }

                var thin = ThinAxis(pc.Box);
                var curves = new List<Curve>();
                foreach (var cut in pc.Cuts)
                {
                    var line = CutLine(pc.Box, thin, cut);
                    if (line != null) curves.Add(line);
                    else Notes.Add($"{pc.Element}: cut {cut.Axis} {cut.At:0} runs through its thickness; not divided there.");
                }
                if (curves.Count == 0) continue;

                PartUtils.CreateParts(_doc, ids);
                _doc.Regenerate();
                var parts = PartUtils.GetAssociatedParts(_doc, element.Id, false, true);
                var mid = Mid(pc.Box);
                var plane = Plane.CreateByNormalAndOrigin(Unit(thin), Units.ToXyz(mid));
                PartUtils.DivideParts(_doc, parts, new List<ElementId>(), curves, SketchPlane.Create(_doc, plane).Id);
                ProjectStore.SetPartsSignature(element, pc.Signature);
                Divided++;
            }
        }

        /// <summary>Deletes the part maker of an element (its parts go with it) and our mark.</summary>
        private void RemoveParts(Element element)
        {
            var maker = PartUtils.GetAssociatedPartMaker(_doc, element.Id);
            if (maker != null) _doc.Delete(maker.Id);
            ProjectStore.SetPartsSignature(element, null);
        }

        private static int ThinAxis(BoxDto b)
        {
            var size = Enumerable.Range(0, 3).Select(i => b.Max[i] - b.Min[i]).ToArray();
            return Array.IndexOf(size, size.Min());
        }

        private static int AxisIndex(string axis) => axis == "X" ? 0 : axis == "Y" ? 1 : 2;

        private static XYZ Unit(int axis) => axis == 0 ? XYZ.BasisX : axis == 1 ? XYZ.BasisY : XYZ.BasisZ;

        private static double[] Mid(BoxDto b) => Enumerable.Range(0, 3).Select(i => (b.Min[i] + b.Max[i]) / 2).ToArray();

        /// <summary>
        /// The cut on the sketch plane: along the remaining axis over the cut's extent, run past
        /// the element where the cut reaches its edge (so it divides), exact where it stops inside.
        /// </summary>
        private static Line? CutLine(BoxDto box, int thin, CutDto cut)
        {
            var axis = AxisIndex(cut.Axis);
            if (axis == thin) return null;
            var along = 3 - axis - thin;
            double lo = cut.Extent.Min[along], hi = cut.Extent.Max[along];
            if (lo <= box.Min[along] + 1) lo -= ExtendMm;
            if (hi >= box.Max[along] - 1) hi += ExtendMm;
            var a = Mid(box);
            var b = Mid(box);
            a[axis] = b[axis] = cut.At;
            a[along] = lo;
            b[along] = hi;
            return Line.CreateBound(Units.ToXyz(a), Units.ToXyz(b));
        }
    }
}
