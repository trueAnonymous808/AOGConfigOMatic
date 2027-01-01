using System;
using System.IO;
using Microsoft.Win32;

namespace AOGConfigOMatic.AgOpenGPS
{
    /// <summary>Starting AgOpenGPS with Windows, and the folder it was installed to; changed only when the user asks for it.</summary>
    internal static class WindowsStart
    {
        private const string RunKey = @"SOFTWARE\Microsoft\Windows\CurrentVersion\Run", Name = "AgOpenGPS";
        private const string OwnKey = @"SOFTWARE\AOGConfigOMatic", FolderValue = "InstallFolder";

        // an older way of starting it; both together would start it twice
        private static string Shortcut => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Startup), "AgOpenGPS.lnk");

        public static bool IsOn()
        {
            if (File.Exists(Shortcut)) return true;
            using (RegistryKey? key = Registry.CurrentUser.OpenSubKey(RunKey, false)) return key?.GetValue(Name) != null;
        }

        /// <summary>Starts this program with Windows; null = none.</summary>
        public static void Set(string? exe)
        {
            using (RegistryKey key = Registry.CurrentUser.CreateSubKey(RunKey))
            {
                if (exe == null) key.DeleteValue(Name, false);
                else key.SetValue(Name, "\"" + exe + "\"");
            }
            if (File.Exists(Shortcut)) File.Delete(Shortcut);
        }

        public static string? InstallFolder
        {
            get
            {
                using (RegistryKey? key = Registry.CurrentUser.OpenSubKey(OwnKey, false)) return key?.GetValue(FolderValue) as string;
            }
            set
            {
                using (RegistryKey key = Registry.CurrentUser.CreateSubKey(OwnKey)) key.SetValue(FolderValue, value ?? "");
            }
        }
    }
}
