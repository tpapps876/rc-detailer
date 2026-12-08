using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text.Json.Nodes;

namespace RcDetailer.Revit.Exchange
{
    /// <summary>
    /// Builds and describes pour operations (docs/exchange-format.md, "Pour operations") as the
    /// JSON the engine replays. No Revit types: the pour editor UI and commands share it.
    /// </summary>
    public static class PourRecipe
    {
        public static JsonObject Combine(IEnumerable<string> pours, string id)
        {
            var list = new JsonArray();
            foreach (var p in pours) list.Add(p);
            return new JsonObject { ["op"] = "combine", ["pours"] = list, ["id"] = id };
        }

        public static JsonObject Split(string pour, string axis, double value, string low, string high) => new()
        {
            ["op"] = "split",
            ["pour"] = pour,
            ["plane"] = new JsonObject { ["axis"] = axis, ["value"] = value },
            ["low"] = low,
            ["high"] = high,
        };

        public static JsonObject Sequence(string pour, int value) =>
            new() { ["op"] = "sequence", ["pour"] = pour, ["value"] = value };

        public static JsonObject Rename(string pour, string name) =>
            new() { ["op"] = "rename", ["pour"] = pour, ["name"] = name };

        /// <summary>One line for a step, e.g. "split L1 at X 2500 -> L1-A | L1-B".</summary>
        public static string Describe(JsonNode? op, IReadOnlyDictionary<string, string>? names = null)
        {
            string Name(JsonNode? id)
            {
                var s = id?.GetValue<string>() ?? "?";
                return names != null && names.TryGetValue(s, out var n) ? n : s;
            }
            if (op is not JsonObject o) return "?";
            var kind = o["op"]?.GetValue<string>() ?? "?";
            switch (kind)
            {
                case "combine":
                    var pours = (o["pours"] as JsonArray)?.Select(Name) ?? Enumerable.Empty<string>();
                    return $"combine {string.Join(" + ", pours)} -> {Name(o["id"])}";
                case "split":
                    var value = o["plane"]?["value"]?.GetValue<double>() ?? 0;
                    return $"split {Name(o["pour"])} at {o["plane"]?["axis"]?.GetValue<string>()} " +
                           $"{value.ToString("0", CultureInfo.InvariantCulture)} -> {Name(o["low"])} | {Name(o["high"])}";
                case "sequence":
                    return $"sequence {Name(o["pour"])} = {o["value"]}";
                case "rename":
                    return $"rename {Name(o["pour"])} to {o["name"]?.GetValue<string>()}";
                default:
                    return $"{kind} {Name(o["pour"])} {o["value"]}";
            }
        }
    }
}
