using System;
using System.Linq;
using Autodesk.Revit.DB;
using Autodesk.Revit.DB.ExtensibleStorage;

namespace RcDetailer.Revit.RevitIO
{
    /// <summary>
    /// Extensible storage:
    ///  * project level: the user's pour recipe + standard (rcd.model/1 JSON, elements ignored);
    ///  * per rebar: engine bar id, pour id, mark, so a re-run updates instead of duplicating.
    /// </summary>
    internal static class ProjectStore
    {
        private const string VendorId = "RCDT";
        private static readonly Guid ProjectSchemaId = new("8E2A6C51-3B7D-4F0A-9C64-1D5B2E7F9A30");
        private static readonly Guid BarSchemaId = new("C47D9B12-6E3A-4A85-B2F1-7E9D0C3A5B64");

        private static Schema ProjectSchema() =>
            Schema.Lookup(ProjectSchemaId) ?? Build(ProjectSchemaId, "RcdProject", "ModelJson");

        private static Schema BarSchema() =>
            Schema.Lookup(BarSchemaId) ?? Build(BarSchemaId, "RcdBar", "BarId", "PourId", "Mark");

        private static Schema Build(Guid id, string name, params string[] fields)
        {
            var sb = new SchemaBuilder(id);
            sb.SetSchemaName(name);
            sb.SetReadAccessLevel(AccessLevel.Public);
            sb.SetWriteAccessLevel(AccessLevel.Vendor);
            sb.SetVendorId(VendorId);
            foreach (var f in fields) sb.AddSimpleField(f, typeof(string));
            return sb.Finish();
        }

        // ---------- project recipe ----------

        public static string? LoadModelJson(Document doc)
        {
            var schema = ProjectSchema();
            foreach (var ds in new FilteredElementCollector(doc).OfClass(typeof(DataStorage)))
            {
                var ent = ds.GetEntity(schema);
                if (ent.IsValid()) return ent.Get<string>("ModelJson");
            }
            return null;
        }

        /// <summary>Call inside a transaction.</summary>
        public static void SaveModelJson(Document doc, string json)
        {
            var schema = ProjectSchema();
            var storage = new FilteredElementCollector(doc).OfClass(typeof(DataStorage))
                              .FirstOrDefault(ds => ds.GetEntity(schema).IsValid())
                          ?? DataStorage.Create(doc);
            var ent = new Entity(schema);
            ent.Set("ModelJson", json);
            storage.SetEntity(ent);
        }

        // ---------- per-rebar links ----------

        public static void Tag(Element rebar, string barId, string pourId, string mark)
        {
            var ent = new Entity(BarSchema());
            ent.Set("BarId", barId);
            ent.Set("PourId", pourId);
            ent.Set("Mark", mark);
            rebar.SetEntity(ent);
        }

        public static bool IsOurs(Element e) => e.GetEntity(BarSchema()).IsValid();

        /// <summary>The engine bar id a rebar was created from, or null if not ours.</summary>
        public static string? BarIdOf(Element e)
        {
            var ent = e.GetEntity(BarSchema());
            return ent.IsValid() ? ent.Get<string>("BarId") : null;
        }
    }
}
