using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;

namespace RcDetailer.Revit.Help
{
    /// <summary>
    /// Where the help files (docs/user-guide/) come from: embedded in the add-in, or a folder in
    /// tests. Paths are relative to the guide root with forward slashes, e.g. "images/ribbon.png".
    /// </summary>
    public interface IHelpSource
    {
        /// <summary>The file's bytes, or null if there is no such file.</summary>
        byte[]? Read(string path);
    }

    /// <summary>Help files embedded by the csproj as "RcDetailer.Revit.Guide/&lt;path&gt;".</summary>
    public sealed class EmbeddedHelpSource : IHelpSource
    {
        public const string Prefix = "RcDetailer.Revit.Guide/";
        private readonly Assembly _assembly;

        public EmbeddedHelpSource(Assembly assembly) => _assembly = assembly;

        public byte[]? Read(string path)
        {
            using var stream = _assembly.GetManifestResourceStream(Prefix + path);
            if (stream == null) return null;
            using var copy = new MemoryStream();
            stream.CopyTo(copy);
            return copy.ToArray();
        }
    }

    /// <summary>Help files read from a folder (the repo's docs/user-guide in tests).</summary>
    public sealed class FolderHelpSource : IHelpSource
    {
        private readonly string _root;

        public FolderHelpSource(string root) =>
            _root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(root)) + Path.DirectorySeparatorChar;

        public byte[]? Read(string path)
        {
            var full = Path.GetFullPath(Path.Combine(_root, path));
            if (!full.StartsWith(_root, StringComparison.Ordinal)) return null;  // stay inside the guide
            return File.Exists(full) ? File.ReadAllBytes(full) : null;
        }

        /// <summary>Every file under the root, as guide paths.</summary>
        public IEnumerable<string> Files() =>
            Directory.EnumerateFiles(_root, "*", SearchOption.AllDirectories)
                .Select(f => Path.GetRelativePath(_root, f).Replace('\\', '/'))
                .OrderBy(f => f, StringComparer.Ordinal);
    }
}
