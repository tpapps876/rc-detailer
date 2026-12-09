using System;
using System.Collections.Generic;
using System.Linq;
using Autodesk.Revit.DB;
using Autodesk.Revit.DB.ExtensibleStorage;

namespace RcDetailer.Revit.RevitIO
{
    /// <summary>
    /// Extensible storage:
    ///  * project level: the user's pour recipe + standard (rcd.model/1 JSON, elements ignored);
    ///  * per rebar: engine bar id, pour id, mark and the engine's bar signature, so a re-run
    ///    keeps unchanged rebar and replaces only what changed. Version 1 (no signature) is still
    ///    read; such rebar is replaced on the next run;
    ///  * project level: the bar ids the last run wrote, so a rebar the engineer deleted reads
    ///    back as a removal (EditReader).
    /// </summary>
    internal static class ProjectStore
    {
        private const string VendorId = "RCDT";
        private static readonly Guid ProjectSchemaId = new("8E2A6C51-3B7D-4F0A-9C64-1D5B2E7F9A30");
        private static readonly Guid BarSchemaV1Id = new("C47D9B12-6E3A-4A85-B2F1-7E9D0C3A5B64");
        private static readonly Guid BarSchemaId = new("5B0E3D27-9A41-4C6F-8E12-A3D7F49C0B81");
        private static readonly Guid PartsSchemaId = new("A6F1C83E-2D57-4B19-9E04-7C3B5D81F2A6");

        private static Schema ProjectSchema() =>
            Schema.Lookup(ProjectSchemaId) ?? Build(ProjectSchemaId, "RcdProject", "ModelJson");

        private static Schema BarSchema() =>
            Schema.Lookup(BarSchemaId) ?? Build(BarSchemaId, "RcdBar2", "BarId", "PourId", "Mark", "Signature");

        private static Schema BarSchemaV1() =>
            Schema.Lookup(BarSchemaV1Id) ?? Build(BarSchemaV1Id, "RcdBar", "BarId", "PourId", "Mark");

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

        // ---------- bars written last run (to tell a deleted rebar from a new bar) ----------

        private static readonly Guid WrittenSchemaId = new("E1C4A9D6-58B2-47F3-A06E-2B9D7F13C845");

        private static Schema WrittenSchema() =>
            Schema.Lookup(WrittenSchemaId) ?? Build(WrittenSchemaId, "RcdWrittenBars", "BarIds");

        /// <summary>The engine bar ids the last Detail run wrote as rebar (empty before the first run).</summary>
        public static HashSet<string> LoadWrittenBarIds(Document doc)
        {
            var schema = WrittenSchema();
            foreach (var ds in new FilteredElementCollector(doc).OfClass(typeof(DataStorage)))
            {
                var ent = ds.GetEntity(schema);
                if (ent.IsValid())
                    return new HashSet<string>(ent.Get<string>("BarIds").Split('\n', StringSplitOptions.RemoveEmptyEntries));
            }
            return new HashSet<string>();
        }

        /// <summary>Call inside a transaction.</summary>
        public static void SaveWrittenBarIds(Document doc, IEnumerable<string> barIds)
        {
            var schema = WrittenSchema();
            var storage = new FilteredElementCollector(doc).OfClass(typeof(DataStorage))
                              .FirstOrDefault(ds => ds.GetEntity(schema).IsValid())
                          ?? DataStorage.Create(doc);
            var ent = new Entity(schema);
            ent.Set("BarIds", string.Join("\n", barIds));
            storage.SetEntity(ent);
        }

        // ---------- parts made by Make parts ----------

        private static readonly Guid AnnotationSchemaId = new("3D9B6F20-7C1E-4E58-A4B3-91F0C2D6E857");

        private static Schema AnnotationSchema() =>
            Schema.Lookup(AnnotationSchemaId) ?? Build(AnnotationSchemaId, "RcdAnnotation", "Kind");

        /// <summary>Marks a view annotation (range line, label) as ours, so a rerun replaces it.</summary>
        public static void TagAnnotation(Element e, string kind)
        {
            var ent = new Entity(AnnotationSchema());
            ent.Set("Kind", kind);
            e.SetEntity(ent);
        }

        /// <summary>Our annotations in a view.</summary>
        public static IList<ElementId> AnnotationsIn(Document doc, View view) =>
            new FilteredElementCollector(doc, view.Id).WherePasses(new ExtensibleStorageFilter(AnnotationSchema().GUID))
                .ToElementIds().ToList();

        private static Schema PartsSchema() =>
            Schema.Lookup(PartsSchemaId) ?? Build(PartsSchemaId, "RcdParts", "CutsSignature");

        /// <summary>The cut signature an element's parts were made for, or null if not made by us.</summary>
        public static string? PartsSignatureOf(Element e)
        {
            var ent = e.GetEntity(PartsSchema());
            return ent.IsValid() ? ent.Get<string>("CutsSignature") : null;
        }

        /// <summary>Call inside a transaction. Null clears the mark.</summary>
        public static void SetPartsSignature(Element e, string? signature)
        {
            if (signature == null)
            {
                e.DeleteEntity(PartsSchema());
                return;
            }
            var ent = new Entity(PartsSchema());
            ent.Set("CutsSignature", signature);
            e.SetEntity(ent);
        }

        /// <summary>Elements whose parts Make parts made.</summary>
        public static IEnumerable<Element> ElementsWithOurParts(Document doc)
        {
            var schema = PartsSchema();
            return new FilteredElementCollector(doc).WherePasses(new ExtensibleStorageFilter(schema.GUID));
        }

        // ---------- per-rebar links ----------

        public static void Tag(Element rebar, string barId, string pourId, string mark, string signature)
        {
            var ent = new Entity(BarSchema());
            ent.Set("BarId", barId);
            ent.Set("PourId", pourId);
            ent.Set("Mark", mark);
            ent.Set("Signature", signature);
            rebar.SetEntity(ent);
        }

        public static bool IsOurs(Element e) => BarIdOf(e) != null;

        /// <summary>The engine bar id a rebar was created from, or null if not ours.</summary>
        public static string? BarIdOf(Element e)
        {
            var ent = e.GetEntity(BarSchema());
            if (ent.IsValid()) return ent.Get<string>("BarId");
            var v1 = e.GetEntity(BarSchemaV1());
            return v1.IsValid() ? v1.Get<string>("BarId") : null;
        }

        /// <summary>The engine signature stored with a rebar ("" for version 1 tags or not ours).</summary>
        public static string SignatureOf(Element e)
        {
            var ent = e.GetEntity(BarSchema());
            return ent.IsValid() ? ent.Get<string>("Signature") : "";
        }
    }
}
