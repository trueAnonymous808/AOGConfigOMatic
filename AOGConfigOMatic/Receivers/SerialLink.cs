using System;
using System.Collections.Generic;
using System.IO.Ports;
using System.Threading;

namespace AOGConfigOMatic.Receivers
{
    /// <summary>The cable to a receiver, and the time: what the setup code needs of a serial port, so it can be tested without one.</summary>
    public interface ISerialLink
    {
        /// <summary>The speed of the port, in bps. May be changed while it is open.</summary>
        int Speed { get; set; }

        void Write(byte[] data);

        /// <summary>What has come in since the last call; empty when nothing did.</summary>
        byte[] Read();

        void Wait(int ms);

        /// <summary>Milliseconds on a clock that only goes forward.</summary>
        long Now { get; }
    }

    /// <summary>
    /// A serial port of this computer. Read by asking, not by its DataReceived event: closing a port while that event is
    /// waiting for the window froze the program for ever.
    /// </summary>
    public sealed class SerialPortLink : ISerialLink, IDisposable
    {
        private readonly SerialPort port;
        private readonly System.Diagnostics.Stopwatch clock = System.Diagnostics.Stopwatch.StartNew();

        public SerialPortLink(string portName, int speed)
        {
            port = new SerialPort(portName, speed, Parity.None, 8, StopBits.One)
            {
                ReadTimeout = 500,
                WriteTimeout = 1500,
                ReadBufferSize = 65536
            };
            port.Open();
        }

        public int Speed
        {
            get => port.BaudRate;
            set => port.BaudRate = value;
        }

        public void Write(byte[] data) => port.Write(data, 0, data.Length);

        public byte[] Read()
        {
            // throws when the cable was pulled out: whoever asked tells it
            int n = port.BytesToRead;
            if (n <= 0) return Array.Empty<byte>();
            var data = new byte[n];
            int got = port.Read(data, 0, n);
            if (got != n) Array.Resize(ref data, got);
            return data;
        }

        public void Wait(int ms) => Thread.Sleep(ms);

        public long Now => clock.ElapsedMilliseconds;

        public void Dispose()
        {
            // a port whose cable was pulled out throws here
            try { port.Dispose(); }
            catch (Exception ex) { System.Diagnostics.Debug.WriteLine("Closing the port: " + ex.Message); }
        }
    }

    /// <summary>One whole message of a receiver: a UBX frame with a right checksum, or a line of text.</summary>
    public readonly struct ReceiverMessage
    {
        public ReceiverMessage(byte[] frame) { Frame = frame; Line = null; }
        public ReceiverMessage(string line) { Frame = null; Line = line; }

        public byte[]? Frame { get; }
        public string? Line { get; }
    }

    /// <summary>
    /// Cuts what comes from a receiver into whole messages, however the serial port hands it over: several messages in
    /// one read, or one message in several.
    /// </summary>
    public sealed class MessageSplitter
    {
        private const int MaxFrame = 4096, MaxLine = 2048;
        private readonly List<byte> buffer = new List<byte>();

        public void Clear() => buffer.Clear();

        public List<ReceiverMessage> Take(byte[] data)
        {
            buffer.AddRange(data);
            var messages = new List<ReceiverMessage>();
            int at = 0;
            while (at < buffer.Count)
            {
                byte b = buffer[at];
                int used;
                if (b == 0xB5) used = TakeFrame(at, messages);
                else if (b == '$' || b == '#' || b == '<') used = TakeLine(at, messages);
                else used = 1;
                if (used == 0) break;   // the rest of it has not come yet
                at += used;
            }
            buffer.RemoveRange(0, at);
            return messages;
        }

        // the bytes taken: 0 = not whole yet, 1 = it was no frame after all
        private int TakeFrame(int at, List<ReceiverMessage> messages)
        {
            int left = buffer.Count - at;
            if (left < 2) return 0;
            if (buffer[at + 1] != 0x62) return 1;
            if (left < 6) return 0;
            int whole = 8 + (buffer[at + 4] | (buffer[at + 5] << 8));
            if (whole > MaxFrame) return 1;
            if (left < whole) return 0;
            byte[] frame = buffer.GetRange(at, whole).ToArray();
            if (!Ubx.ChecksumIsRight(frame)) return 1;
            messages.Add(new ReceiverMessage(frame));
            return whole;
        }

        private int TakeLine(int at, List<ReceiverMessage> messages)
        {
            for (int i = at + 1; i < buffer.Count; i++)
            {
                byte b = buffer[i];
                if (b == '\r' || b == '\n')
                {
                    messages.Add(new ReceiverMessage(System.Text.Encoding.ASCII.GetString(buffer.GetRange(at, i - at).ToArray())));
                    return i - at + 1;
                }
                // a line cut short by the next one, or no text at all
                if (b == '$' || b == '#' || b == 0xB5) return i - at;
                if ((b < 0x20 && b != '\t') || b > 0x7E || i - at > MaxLine) return i - at + 1;
            }
            return 0;
        }
    }
}
