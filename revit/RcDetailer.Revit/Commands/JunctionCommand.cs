using System;
using Autodesk.Revit.Attributes;
using Autodesk.Revit.DB;
using Autodesk.Revit.UI;
using Autodesk.Revit.UI.Selection;
using RcDetailer.Revit.Exchange;
using RcDetailer.Revit.RevitIO;

namespace RcDetailer.Revit.Commands
{
    /// <summary>
    /// Sets which member is primary where two beams (or two walls) meet: pick the primary
    /// beam / through wall first, then the other. Stored with the pour recipe in the project;
    /// the engine applies it on the next run. Picking the same pair again with "Clear" removes it.
    /// </summary>
    [Transaction(TransactionMode.Manual)]
    public sealed class SetJunctionCommand : IExternalCommand
    {
        public Result Execute(ExternalCommandData data, ref string message, ElementSet elements)
        {
            var uidoc = data.Application.ActiveUIDocument;
            var doc = uidoc.Document;
            try
            {
                var filter = new BeamOrWallFilter();
                var first = doc.GetElement(uidoc.Selection.PickObject(ObjectType.Element, filter,
                    "Pick the primary beam, or the wall that runs through"));
                var second = doc.GetElement(uidoc.Selection.PickObject(ObjectType.Element, filter,
                    "Pick the other beam or wall at the junction"));
                if (BeamOrWallFilter.Prefix(first) != BeamOrWallFilter.Prefix(second))
                    throw new InvalidOperationException("Pick two beams or two walls.");

                var prefix = BeamOrWallFilter.Prefix(first)!;
                var primary = ConcreteExporter.MemberId(first, prefix);
                var other = ConcreteExporter.MemberId(second, prefix);
                if (primary == other) throw new InvalidOperationException("Pick two different members.");

                var dialog = new TaskDialog("RC Detailer")
                {
                    MainInstruction = $"{primary} primary at its junction with {other}?",
                    CommonButtons = TaskDialogCommonButtons.Cancel,
                };
                dialog.AddCommandLink(TaskDialogCommandLinkId.CommandLink1, $"Make {primary} primary");
                dialog.AddCommandLink(TaskDialogCommandLinkId.CommandLink2, "Clear: use the automatic rule");
                var choice = dialog.Show();
                if (choice != TaskDialogResult.CommandLink1 && choice != TaskDialogResult.CommandLink2)
                    return Result.Cancelled;

                var stored = ProjectStore.LoadModelJson(doc);
                var model = (stored == null ? null : Json.ReadModel(stored)) ?? new ModelDto();
                if (choice == TaskDialogResult.CommandLink1) Junctions.SetPrimary(model.Junctions, primary, other);
                else Junctions.Clear(model.Junctions, primary, other);

                using var tx = new Transaction(doc, "RC Detailer: junction");
                tx.Start();
                ProjectStore.SaveModelJson(doc, Json.Write(model));
                tx.Commit();
                return Result.Succeeded;
            }
            catch (Autodesk.Revit.Exceptions.OperationCanceledException)
            {
                return Result.Cancelled;
            }
            catch (Exception ex)
            {
                message = ex.Message;
                return Result.Failed;
            }
        }

        /// <summary>Allows structural framing (beams) and walls only.</summary>
        private sealed class BeamOrWallFilter : ISelectionFilter
        {
            public static string? Prefix(Element e) => e.Category?.BuiltInCategory switch
            {
                BuiltInCategory.OST_StructuralFraming => "B",
                BuiltInCategory.OST_Walls => "W",
                _ => null,
            };

            public bool AllowElement(Element elem) => Prefix(elem) != null;
            public bool AllowReference(Reference reference, XYZ position) => false;
        }
    }
}
