using System.Text.Json.Nodes;
using RcDetailer.Revit.Diagnostics;
using RcDetailer.Revit.Exchange;

namespace RcDetailer.Revit.Native
{
    /// <summary>
    /// The add-in's one way to run the engine: model DTO in, result DTO out. Each run's engine
    /// log goes into the command's <see cref="RunLog"/>, and the model sent is kept there for an
    /// issue report, so a failure can be reproduced outside Revit.
    /// </summary>
    internal sealed class Engine
    {
        private readonly RunLog _log;

        public Engine(RunLog log) => _log = log;

        /// <summary>Throws <see cref="RcdException"/> with the engine's message when the run fails.</summary>
        public ResultDto Run(ModelDto model)
        {
            var json = Json.Write(model);
            _log.LastModelJson = json;
            var (status, result, log) = RcdNative.RunWithLog(json);
            if (log.Length > 0) _log.Engine(Json.ReadLog(log));
            if (status != RcdNative.Status.Ok) throw new RcdException(status, result);
            return Json.ReadResult(result);
        }

        /// <summary>The engine's proposed pour recipe for the model's elements (its own recipe is
        /// ignored). Throws <see cref="RcdException"/> when the engine fails.</summary>
        public JsonArray ProposePours(ModelDto model)
        {
            var json = Json.Write(model);
            _log.LastModelJson = json;
            var (status, result, log) = RcdNative.ProposePours(json);
            if (log.Length > 0) _log.Engine(Json.ReadLog(log));
            if (status != RcdNative.Status.Ok) throw new RcdException(status, result);
            return Json.ReadRecipe(result).PourRecipe;
        }
    }
}
