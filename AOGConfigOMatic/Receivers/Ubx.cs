using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text;

namespace AOGConfigOMatic.Receivers
{
    /// <summary>u-blox frames: building them, and reading the answers.</summary>
    public static class Ubx
    {
        // where a setting is written: only what is in the battery-backed memory AND the flash lasts, since at power-up
        // the battery-backed one lies over the flash - an old value left in it would come back
        public const byte RamBbrFlash = 0x07;
        public const int MaxItemsPerFrame = 64;
        public const uint KeyUart1Speed = 0x40520001, KeyUart2Speed = 0x40530001;

        public static byte[] Frame(byte cls, byte id, params byte[] payload)
        {
            var f = new byte[8 + payload.Length];
            f[0] = 0xB5;
            f[1] = 0x62;
            f[2] = cls;
            f[3] = id;
            f[4] = (byte)(payload.Length & 0xFF);
            f[5] = (byte)(payload.Length >> 8);
            Array.Copy(payload, 0, f, 6, payload.Length);
            Checksum(f, out f[f.Length - 2], out f[f.Length - 1]);
            return f;
        }

        public static bool ChecksumIsRight(byte[] f)
        {
            if (f.Length < 8) return false;
            Checksum(f, out byte a, out byte b);
            return f[f.Length - 2] == a && f[f.Length - 1] == b;
        }

        private static void Checksum(byte[] f, out byte a, out byte b)
        {
            a = 0;
            b = 0;
            for (int i = 2; i < f.Length - 2; i++)
            {
                a += f[i];
                b += a;
            }
        }

        /// <summary>
        /// The settings in a u-center "Generation 9 configuration" file: lines "CFG-VALGET - 06 8B len len version layer
        /// pos pos (key value)...". Other lines (the version at its head) are skipped.
        /// </summary>
        public static List<KeyValuePair<uint, ulong>> ReadConfigFile(string text)
        {
            var items = new List<KeyValuePair<uint, ulong>>();
            int lineNo = 0;
            foreach (string raw in text.Split('\n'))
            {
                lineNo++;
                string line = raw.Trim();
                int dash = line.IndexOf('-', Math.Min("CFG-VALGET".Length, line.Length));
                if (dash < 0 || !line.StartsWith("CFG-VALGET", StringComparison.OrdinalIgnoreCase)) continue;
                try
                {
                    byte[] b = line.Substring(dash + 1).Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries)
                        .Select(h => byte.Parse(h, NumberStyles.HexNumber, CultureInfo.InvariantCulture)).ToArray();
                    int end = 4 + (b[2] | (b[3] << 8));
                    if (b[0] != 0x06 || b[1] != 0x8B || end > b.Length) throw new FormatException("cut short");
                    for (int i = 8; i < end;)
                    {
                        uint key = BitConverter.ToUInt32(b, i);
                        int size = ValueSize(key);
                        if (i + 4 + size > end) throw new FormatException("cut short");
                        ulong value = 0;
                        for (int k = 0; k < size; k++) value |= (ulong)b[i + 4 + k] << (8 * k);
                        items.Add(new KeyValuePair<uint, ulong>(key, value));
                        i += 4 + size;
                    }
                }
                catch (Exception ex) when (ex is FormatException || ex is ArgumentException || ex is IndexOutOfRangeException || ex is OverflowException)
                {
                    throw new FormatException("line " + lineNo + " is damaged (" + ex.Message + ")");
                }
            }
            return items;
        }

        // the bytes of a setting's value, from bits 28-30 of its key
        private static int ValueSize(uint key)
        {
            switch ((key >> 28) & 0x7)
            {
                case 1:
                case 2: return 1;
                case 3: return 2;
                case 4: return 4;
                case 5: return 8;
                default: throw new FormatException("no such setting: " + key.ToString("X8"));
            }
        }

        /// <summary>CFG-VALSET: these settings (64 at most) written so that they last.</summary>
        public static byte[] SetFrame(IEnumerable<KeyValuePair<uint, ulong>> items)
        {
            var payload = new List<byte> { 0x00, RamBbrFlash, 0x00, 0x00 };
            foreach (var item in items)
            {
                payload.AddRange(BitConverter.GetBytes(item.Key));
                payload.AddRange(BitConverter.GetBytes(item.Value).Take(ValueSize(item.Key)));
            }
            return Frame(0x06, 0x8A, payload.ToArray());
        }

        /// <summary>Whether the frame is the answer to a message of this class and id, and if so whether it was taken.</summary>
        public static bool IsAnswerTo(byte[] f, byte cls, byte id, out bool taken)
        {
            taken = f.Length >= 10 && f[3] == 0x01;
            return f.Length >= 10 && f[2] == 0x05 && (f[3] == 0x00 || f[3] == 0x01) && f[6] == cls && f[7] == id;
        }

        /// <summary>MON-VER: the software, the hardware and the further lines (FWVER=..., MOD=ZED-F9P, ...).</summary>
        public static bool IsVersion(byte[] f, out string[] parts)
        {
            parts = Array.Empty<string>();
            if (f.Length < 48 || f[2] != 0x0A || f[3] != 0x04) return false;
            var list = new List<string> { Text(f, 6, 30), Text(f, 36, 10) };
            for (int i = 46; i + 30 <= f.Length - 2; i += 30) list.Add(Text(f, i, 30));
            parts = list.Where(p => p.Length > 0).ToArray();
            return true;
        }

        private static string Text(byte[] f, int start, int max)
        {
            int n = 0;
            while (n < max && f[start + n] != 0) n++;
            return Encoding.ASCII.GetString(f, start, n).Trim();
        }
    }
}
