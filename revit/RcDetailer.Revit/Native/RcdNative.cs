using System;
using System.Runtime.InteropServices;

namespace RcDetailer.Revit.Native
{
    /// <summary>P/Invoke wrapper over rcd_capi.h. JSON in, JSON out.</summary>
    internal static class RcdNative
    {
        private const string Dll = "rcd_capi";

        public enum Status
        {
            Ok = 0,
            BadArgument = 1,
            FormatError = 2,
            ModelError = 3,
            InternalError = 4,
        }

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern IntPtr rcd_version();

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern int rcd_run_with_log(byte[] modelJsonUtf8, out IntPtr resultJson, out IntPtr logJson);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern int rcd_propose_pours(byte[] modelJsonUtf8, out IntPtr recipeJson, out IntPtr logJson);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern void rcd_free(IntPtr p);

        public static string Version() => Marshal.PtrToStringUTF8(rcd_version()) ?? "?";

        /// <summary>Runs the engine: the result (or {"error": ...}) and its rcd.log/1 log, both as JSON.
        /// Never throws for an engine failure: the status says what happened. Use <see cref="Engine"/>.</summary>
        public static (Status Status, string Result, string Log) RunWithLog(string modelJson) =>
            Call(rcd_run_with_log, modelJson);

        /// <summary>The engine's proposed pour recipe (rcd.recipe/1, or {"error": ...}) and its log.</summary>
        public static (Status Status, string Result, string Log) ProposePours(string modelJson) =>
            Call(rcd_propose_pours, modelJson);

        private delegate int Job(byte[] modelJsonUtf8, out IntPtr resultJson, out IntPtr logJson);

        private static (Status Status, string Result, string Log) Call(Job job, string modelJson)
        {
            var bytes = System.Text.Encoding.UTF8.GetBytes(modelJson + "\0");
            var status = (Status)job(bytes, out var result, out var log);
            try
            {
                return (status, Marshal.PtrToStringUTF8(result) ?? string.Empty, Marshal.PtrToStringUTF8(log) ?? string.Empty);
            }
            finally
            {
                rcd_free(result);
                rcd_free(log);
            }
        }
    }

    internal sealed class RcdException : Exception
    {
        public RcdNative.Status Status { get; }

        internal RcdException(RcdNative.Status status, string json)
            : base($"Detailing engine error ({status}): {json}")
        {
            Status = status;
        }
    }
}
