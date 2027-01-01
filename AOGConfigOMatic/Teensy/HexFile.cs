using System;
using System.IO;

namespace AOGConfigOMatic.Teensy
{
    /// <summary>Checks a firmware file (Intel HEX) before it is written: half a file makes a module that does nothing.</summary>
    public static class HexFile
    {
        /// <summary>What is wrong with the file, or null when it is whole.</summary>
        public static string? Problem(string path)
        {
            string[] lines;
            try { lines = File.ReadAllLines(path); }
            catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { return ex.Message; }

            bool data = false;
            for (int i = 0; i < lines.Length; i++)
            {
                string line = lines[i].Trim();
                if (line.Length == 0) continue;
                int type = TypeOf(line);
                if (type < 0) return "line " + (i + 1) + " is damaged";
                if (type == 0) data = true;
                if (type == 1) return data ? null : "there is no program in it";
            }
            return data ? "its end is missing" : "this is no firmware file";
        }

        // the kind of the line (0 = data, 1 = end of the file), or -1 when it is damaged
        private static int TypeOf(string line)
        {
            if (line[0] != ':' || line.Length < 11 || line.Length % 2 == 0) return -1;
            int sum = 0, count = 0, type = 0;
            for (int i = 1, n = 0; i < line.Length; i += 2, n++)
            {
                int high = Hex(line[i]), low = Hex(line[i + 1]);
                if (high < 0 || low < 0) return -1;
                int b = high * 16 + low;
                if (n == 0) count = b;
                if (n == 3) type = b;
                sum += b;
            }
            return (sum & 0xFF) == 0 && line.Length == 11 + 2 * count ? type : -1;
        }

        private static int Hex(char c) => c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    }
}
