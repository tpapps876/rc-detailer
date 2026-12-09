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
        private static extern int rcd_run(byte[] modelJsonUtf8, out IntPtr resultJson);

        [DllImport(Dll, CallingConvention = CallingConvention.Cdecl)]
        private static extern void rcd_free(IntPtr p);

        public static string Version() => Marshal.PtrToStringUTF8(rcd_version()) ?? "?";

        /// <summary>Runs the engine. Throws RcdException with the engine's message on failure.</summary>
        public static string Run(string modelJson)
        {
            var bytes = System.Text.Encoding.UTF8.GetBytes(modelJson + "\0");
            var status = (Status)rcd_run(bytes, out var result);
            try
            {
                var text = Marshal.PtrToStringUTF8(result) ?? string.Empty;
                if (status != Status.Ok) throw new RcdException(status, text);
                return text;
            }
            finally
            {
                rcd_free(result);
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
