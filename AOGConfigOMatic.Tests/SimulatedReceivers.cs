using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using AOGConfigOMatic.Receivers;

namespace AOGConfigOMatic.Tests
{
    /// <summary>A receiver at the other end of the cable, with a clock that runs only when somebody waits.</summary>
    internal abstract class SimulatedReceiver : ISerialLink
    {
        private readonly List<(long At, int Speed, byte[] Data)> coming = new List<(long, int, byte[])>();

        protected SimulatedReceiver(int speed)
        {
            PortSpeed = speed;
            Speed = 460800;
        }

        /// <summary>The speed the receiver talks at now.</summary>
        public int PortSpeed { get; protected set; }

        public int Speed { get; set; }
        public long Now { get; private set; }
        public long DeadUntil { get; set; }
        public bool PulledOut { get; set; }

        /// <summary>Messages that do not get through, counted from now.</summary>
        public int Lose { get; set; }

        public void Wait(int ms) => Now += ms;

        public void Write(byte[] data)
        {
            if (PulledOut) throw new System.IO.IOException("the device is gone");
            if (Speed != PortSpeed || Now < DeadUntil) return;
            if (Lose > 0) { Lose--; return; }
            Take(data);
        }

        public byte[] Read()
        {
            var now = coming.Where(c => c.At <= Now).OrderBy(c => c.At).ToList();
            coming.RemoveAll(c => c.At <= Now);
            // at another speed only rubbish comes through
            return now.SelectMany(c => c.Speed == Speed ? c.Data : c.Data.Select(b => (byte)(b ^ 0x95))).ToArray();
        }

        protected void Say(byte[] data, int afterMs = 20) => coming.Add((Now + afterMs, PortSpeed, data));

        protected abstract void Take(byte[] data);
    }

    internal sealed class SimulatedUm982 : SimulatedReceiver
    {
        public readonly List<string> Set = new List<string>();
        public List<string> Saved = new List<string>();
        public readonly HashSet<string> Refused = new HashSet<string>();
        public int SavedSpeed;
        public int Restarts;
        public bool RestartsAtOnce;

        /// <summary>The power fails for a moment when this command comes.</summary>
        public string PowerFailsAt = "";
        private string signals = "2";

        public SimulatedUm982(int speed) : base(speed) { SavedSpeed = speed; }

        protected override void Take(byte[] data)
        {
            string command = Encoding.ASCII.GetString(data).Trim();
            if (command == PowerFailsAt)
            {
                PowerFailsAt = "";
                StartAgain();
                return;
            }
            bool restart = command.StartsWith("CONFIG SIGNALGROUP") && !command.EndsWith(signals);
            if (!restart || !RestartsAtOnce)
                Line("$command," + command + ",response: " + (Refused.Contains(command) ? "PARSING FAILD NO MATCHING FUNC" : "OK"));
            if (Refused.Contains(command)) return;
            if (command == "VERSIONA")
            {
                Line("#VERSIONA,97,GPS,FINE,2190,375570000,0,0,18,881;\"UM982\",\"R4.10Build7923\",\"HRPT00-S10C-P\"*fcb4ab9a");
                return;
            }
            if (command == "SAVECONFIG")
            {
                Saved = Set.ToList();
                SavedSpeed = PortSpeed;
                return;
            }
            Set.Add(command);
            if (command.StartsWith("CONFIG COM1 ")) PortSpeed = int.Parse(command.Substring(12));
            if (restart)
            {
                signals = command.Substring("CONFIG SIGNALGROUP ".Length);
                StartAgain();
                Set.Add(command);
            }
        }

        // without what was not saved
        private void StartAgain()
        {
            Restarts++;
            Set.Clear();
            Set.AddRange(Saved);
            PortSpeed = SavedSpeed;
            DeadUntil = Now + 6000;
        }

        private void Line(string text) => Say(Encoding.ASCII.GetBytes("$GNGGA,1,2*00\r\n" + text + "\r\n"));
    }

    internal sealed class SimulatedF9p : SimulatedReceiver
    {
        public readonly Dictionary<uint, ulong> Settings = new Dictionary<uint, ulong>();
        public readonly HashSet<uint> Unknown = new HashSet<uint>();
        public readonly List<byte> Layers = new List<byte>();
        public string Firmware = "FWVER=HPG 1.13";
        public uint PortKey = Ubx.KeyUart1Speed;

        public SimulatedF9p(int speed) : base(speed) { }

        protected override void Take(byte[] f)
        {
            if (!Ubx.ChecksumIsRight(f)) throw new InvalidOperationException("a frame with a wrong checksum");
            if (f[2] == 0x0A)
            {
                var payload = new byte[40 + 2 * 30];
                Encoding.ASCII.GetBytes("EXT CORE 1.00 (f10c36)").CopyTo(payload, 0);
                Encoding.ASCII.GetBytes("00190000").CopyTo(payload, 30);
                Encoding.ASCII.GetBytes("ROM BASE 0x118B2060").CopyTo(payload, 40);
                Encoding.ASCII.GetBytes(Firmware).CopyTo(payload, 70);
                Say(Ubx.Frame(0x0A, 0x04, payload));
                return;
            }
            Layers.Add(f[7]);
            var items = new Dictionary<uint, ulong>();
            for (int i = 10; i < f.Length - 2;)
            {
                uint key = BitConverter.ToUInt32(f, i);
                int size = new[] { 0, 1, 1, 2, 4, 8 }[(key >> 28) & 7];
                ulong value = 0;
                for (int k = 0; k < size; k++) value |= (ulong)f[i + 4 + k] << (8 * k);
                items[key] = value;
                i += 4 + size;
            }
            bool taken = !items.Keys.Any(Unknown.Contains);
            if (taken) foreach (var item in items) Settings[item.Key] = item.Value;
            // the answer already comes at the new speed
            if (taken && items.TryGetValue(PortKey, out ulong speed)) PortSpeed = (int)speed;
            Say(Ubx.Frame(0x05, (byte)(taken ? 1 : 0), 0x06, 0x8A));
        }
    }
}
