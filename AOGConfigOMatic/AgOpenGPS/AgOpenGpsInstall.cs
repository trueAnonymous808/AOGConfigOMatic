using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;

namespace AOGConfigOMatic.AgOpenGPS
{
    /// <summary>Unpacking a downloaded AgOpenGPS, and finding the one that is installed.</summary>
    public static class AgOpenGpsInstall
    {
        public const string Exe = "AgOpenGPS.exe";

        /// <summary>
        /// The AgOpenGPS.exe in this folder: its own one first, then the newest in the folders under it, three deep. Folders that
        /// may not be looked into are passed over.
        /// </summary>
        public static string? FindExe(string? folder)
        {
            if (string.IsNullOrWhiteSpace(folder) || !Directory.Exists(folder)) return null;
            var level = new List<string> { folder! };
            for (int depth = 0; depth <= 3 && level.Count > 0; depth++)
            {
                string? found = level.Select(f => Path.Combine(f, Exe)).Where(File.Exists).OrderByDescending(VersionOf).FirstOrDefault();
                if (found != null) return found;
                level = level.SelectMany(FoldersIn).ToList();
            }
            return null;
        }

        private static IEnumerable<string> FoldersIn(string folder)
        {
            try { return Directory.GetDirectories(folder); }
            catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { return Enumerable.Empty<string>(); }
        }

        private static Version VersionOf(string exe)
        {
            FileVersionInfo v = FileVersionInfo.GetVersionInfo(exe);
            return new Version(v.FileMajorPart, v.FileMinorPart, v.FileBuildPart, v.FilePrivatePart);
        }

        /// <summary>
        /// Puts the program of a zip into the folder. Nothing in the folder is touched before the whole zip is unpacked and
        /// every file there is known to be free: a program installed by half does not start.
        /// </summary>
        public static void Install(string zipPath, string folder)
        {
            folder = Path.GetFullPath(folder);
            string unpacked = Path.Combine(folder, "unpack-" + Guid.NewGuid().ToString("N"));
            try
            {
                List<string> files = Unpack(zipPath, unpacked);
                if (!files.Contains(Exe, StringComparer.OrdinalIgnoreCase))
                    throw new InvalidDataException("There is no " + Exe + " in the downloaded file.");

                foreach (string file in files)
                {
                    string target = Path.Combine(folder, file);
                    if (!File.Exists(target)) continue;
                    try
                    {
                        using (File.Open(target, FileMode.Open, FileAccess.ReadWrite, FileShare.None)) { }
                    }
                    catch (IOException)
                    {
                        throw new IOException(file + " is in use. Close AgOpenGPS and AgIO, then install again. Nothing was changed.");
                    }
                }

                foreach (string file in files)
                {
                    string target = Path.Combine(folder, file);
                    Directory.CreateDirectory(Path.GetDirectoryName(target));
                    File.Copy(Path.Combine(unpacked, file), target, true);
                }
            }
            finally
            {
                if (Directory.Exists(unpacked)) Directory.Delete(unpacked, true);
            }
        }

        // the files unpacked, as paths under the folder; a single folder all of them lie in is left out
        private static List<string> Unpack(string zipPath, string folder)
        {
            var files = new List<string>();
            using (ZipArchive zip = ZipFile.OpenRead(zipPath))
            {
                List<ZipArchiveEntry> entries = zip.Entries.Where(e => e.Name.Length > 0).ToList();
                string first = entries.Count == 0 ? "" : Slashed(entries[0]);
                string root = first.Substring(0, first.IndexOf('/') + 1);
                if (!entries.All(e => Slashed(e).StartsWith(root, StringComparison.OrdinalIgnoreCase))) root = "";

                string inside = Path.GetFullPath(folder) + Path.DirectorySeparatorChar;
                foreach (ZipArchiveEntry entry in entries)
                {
                    string file = Slashed(entry).Substring(root.Length).Replace('/', Path.DirectorySeparatorChar);
                    string target = Path.GetFullPath(Path.Combine(folder, file));
                    if (!target.StartsWith(inside, StringComparison.OrdinalIgnoreCase))
                        throw new InvalidDataException("The downloaded file wants to write outside the folder: " + entry.FullName);
                    Directory.CreateDirectory(Path.GetDirectoryName(target));
                    entry.ExtractToFile(target, true);
                    files.Add(target.Substring(inside.Length));
                }
            }
            return files;
        }

        private static string Slashed(ZipArchiveEntry entry) => entry.FullName.Replace('\\', '/');
    }
}
