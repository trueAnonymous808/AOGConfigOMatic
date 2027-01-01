using System;
using System.Collections.Generic;
using System.Linq;

namespace AOGConfigOMatic.Receivers
{
    /// <summary>Setting up a u-blox ZED-F9P: every CFG-VALSET waits for its own ACK or NAK.</summary>
    public sealed class F9pSetup : ReceiverSetup
    {
        /// <summary>The receiver firmware AgOpenGPS is meant for.</summary>
        public const string WantedFirmware = "HPG 1.13";

        private enum Answer { Ok, Refused, None }

        public F9pSetup(ISerialLink link, Action<string, Tone> tell) : base(link, tell) { }

        protected override int[] Speeds => new[] { 460800, 38400, 115200, 9600, 230400, 921600 };

        /// <summary>The receiver's own words about itself, once found.</summary>
        public string[] Version { get; private set; } = Array.Empty<string>();

        public bool HasWantedFirmware => Version.Any(v => v.Contains(WantedFirmware));

        protected override bool IsThere() => Ask(Ubx.Frame(0x0A, 0x04), 500, m =>
        {
            if (m.Frame == null || !Ubx.IsVersion(m.Frame, out string[] parts)) return false;
            Version = parts;
            return true;
        }, 2);

        private Answer Send(IEnumerable<KeyValuePair<uint, ulong>> items)
        {
            bool taken = false;
            return !Ask(Ubx.SetFrame(items), 1500, m => m.Frame != null && Ubx.IsAnswerTo(m.Frame, 0x06, 0x8A, out taken), 1) ? Answer.None
                : taken ? Answer.Ok : Answer.Refused;
        }

        public override bool Configure(string fileText)
        {
            List<KeyValuePair<uint, ulong>> items;
            try
            {
                items = Ubx.ReadConfigFile(fileText);
            }
            catch (FormatException ex)
            {
                Tell("The configuration file cannot be used: " + ex.Message, Tone.Bad);
                return false;
            }
            if (items.Count == 0)
            {
                Tell("There is no setting in the configuration file.", Tone.Bad);
                return false;
            }

            var refused = new List<uint>();
            for (int i = 0; i < items.Count; i += Ubx.MaxItemsPerFrame)
            {
                List<KeyValuePair<uint, ulong>> part = items.Skip(i).Take(Ubx.MaxItemsPerFrame).ToList();
                Progress?.Invoke(Math.Min(i + part.Count, items.Count), items.Count);
                if (!Write(part, refused))
                {
                    Tell("The receiver does not answer any more. Not everything is set: look at the cable, connect again and configure again.", Tone.Bad);
                    return false;
                }
            }

            if (refused.Count > 0)
                Tell("The receiver did not take " + refused.Count + " of the " + items.Count + " settings: "
                    + string.Join(", ", refused.Take(12).Select(k => k.ToString("X8"))) + (refused.Count > 12 ? ", ..." : ""), Tone.Bad);
            else Tell("All " + items.Count + " settings taken and saved.", Tone.Good);
            TellWhatComes();
            return refused.Count == 0;
        }

        // false = nobody answers
        private bool Write(List<KeyValuePair<uint, ulong>> part, List<uint> refused)
        {
            Answer answer = Send(part);
            for (int n = 1; answer == Answer.None && n < Tries; n++)
            {
                // the speed of the port it is connected on may just have been one of the settings
                int[] speeds = part.Where(p => p.Key == Ubx.KeyUart1Speed || p.Key == Ubx.KeyUart2Speed).Select(p => (int)p.Value).ToArray();
                if (!Find(new[] { link.Speed }.Concat(speeds).ToArray())) return false;
                answer = Send(part);
            }
            if (answer == Answer.None) return false;
            if (answer == Answer.Ok) return true;
            if (part.Count == 1)
            {
                refused.Add(part[0].Key);
                return true;
            }
            // one setting it does not know makes it refuse all of the frame: the rest is still written
            int half = part.Count / 2;
            return Write(part.Take(half).ToList(), refused) && Write(part.Skip(half).ToList(), refused);
        }
    }
}
