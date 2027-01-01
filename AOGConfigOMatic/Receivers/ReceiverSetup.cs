using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading;

namespace AOGConfigOMatic.Receivers
{
    public enum Tone { Plain, Detail, Good, Bad }

    /// <summary>
    /// Setting up a receiver over a serial port: finding the speed it talks at, asking it things and waiting for its
    /// answers. Runs beside the window, never on its thread.
    /// </summary>
    public abstract class ReceiverSetup
    {
        protected const int Tries = 3;

        protected readonly ISerialLink link;
        private readonly Action<string, Tone> tell;
        private readonly MessageSplitter splitter = new MessageSplitter();

        protected ReceiverSetup(ISerialLink link, Action<string, Tone> tell)
        {
            this.link = link;
            this.tell = tell;
        }

        /// <summary>Set to give up between two messages (the window is being closed).</summary>
        public CancellationToken Stop { get; set; }

        /// <summary>How far the setting up is: done, of how many.</summary>
        public Action<int, int>? Progress { get; set; }

        /// <summary>The speeds the receiver may talk at, the likeliest first.</summary>
        protected abstract int[] Speeds { get; }

        /// <summary>Asks who is there at the present speed; true when this kind of receiver answered.</summary>
        protected abstract bool IsThere();

        /// <summary>Writes the settings of a configuration file into the receiver; true when every one was taken and saved.</summary>
        public abstract bool Configure(string fileText);

        protected void Tell(string text, Tone tone = Tone.Plain) => tell(text, tone);

        /// <summary>Finds the speed the receiver talks at, these first; the port is left at it.</summary>
        public bool Find(params int[] first)
        {
            foreach (int speed in first.Concat(Speeds).Distinct())
            {
                Stop.ThrowIfCancellationRequested();
                if (link.Speed != speed) link.Speed = speed;
                link.Read();   // what came at the speed before is no text at this one
                splitter.Clear();
                if (IsThere()) return true;
            }
            return false;
        }

        /// <summary>Sends a message and waits for its answer; messages that are no answer to it are dropped.</summary>
        protected bool Ask(byte[] message, int waitMs, Func<ReceiverMessage, bool> isAnswer, int tries = Tries)
        {
            for (int i = 0; i < tries; i++)
            {
                Stop.ThrowIfCancellationRequested();
                if (i > 0) splitter.Clear();
                link.Write(message);
                long until = link.Now + waitMs;
                while (link.Now < until)
                {
                    foreach (ReceiverMessage m in splitter.Take(link.Read()))
                        if (isAnswer(m)) return true;
                    link.Wait(10);
                }
            }
            return false;
        }

        /// <summary>What has come in since the last time, for showing it.</summary>
        public List<ReceiverMessage> Listen() => splitter.Take(link.Read());

        /// <summary>Listens for a while and tells what the receiver sends and how often, as the proof that it works.</summary>
        public Dictionary<string, double> CountWhatComes(int ms)
        {
            link.Read();
            splitter.Clear();
            var found = new Dictionary<string, double>();
            long start = link.Now;
            while (link.Now - start < ms)
            {
                Stop.ThrowIfCancellationRequested();
                foreach (ReceiverMessage m in Listen())
                {
                    string? name = NameOf(m);
                    if (name == null) continue;
                    found.TryGetValue(name, out double n);
                    found[name] = n + 1;
                }
                link.Wait(20);
            }
            return found.ToDictionary(f => f.Key, f => f.Value * 1000 / ms);
        }

        /// <summary>The kind of a position message ("GGA"), or null for anything else.</summary>
        public static string? NameOf(ReceiverMessage m)
        {
            if (m.Frame != null) return m.Frame[2] == 0x01 && m.Frame[3] == 0x3C ? "RELPOSNED" : null;
            string line = m.Line!;
            int comma = line.IndexOf(',');
            // $GNGGA, $GNVTG, $GNHPR; not $command and $CONFIG
            return comma == 6 && line[0] == '$' && line[1] == 'G' ? line.Substring(3, 3) : null;
        }

        protected void TellWhatComes()
        {
            Dictionary<string, double> comes = CountWhatComes(3000);
            if (comes.Count == 0)
                Tell("No position message is coming on this port (they may go out on another port of the receiver).");
            else
                Tell("The receiver sends: " + string.Join(", ", comes.OrderBy(c => c.Key)
                    .Select(c => c.Key + " " + c.Value.ToString("0.#", System.Globalization.CultureInfo.InvariantCulture) + " a second")), Tone.Good);
        }
    }
}
