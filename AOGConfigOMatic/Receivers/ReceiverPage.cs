using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace AOGConfigOMatic.Receivers
{
    /// <summary>
    /// What the u-blox and the UM982 page have in common: the list of ports, connecting, and work that runs beside the
    /// window while its buttons wait.
    /// </summary>
    internal sealed class ReceiverPage
    {
        private const int MaxLogLength = 60000;

        private readonly Control owner;
        private readonly ListBox ports;
        private readonly Button rescan, connect;
        private readonly RichTextBox log;
        private readonly CheckBox showMessages;
        private readonly Func<ISerialLink, Action<string, Tone>, ReceiverSetup> make;
        private readonly System.Windows.Forms.Timer listener = new System.Windows.Forms.Timer { Interval = 250 };
        private readonly CancellationTokenSource stop = new CancellationTokenSource();

        private SerialPortLink? link;
        private bool closing;

        public ReceiverPage(Control owner, ListBox ports, Button rescan, Button connect, RichTextBox log, CheckBox showMessages,
            Func<ISerialLink, Action<string, Tone>, ReceiverSetup> make)
        {
            this.owner = owner;
            this.ports = ports;
            this.rescan = rescan;
            this.connect = connect;
            this.log = log;
            this.showMessages = showMessages;
            this.make = make;
            listener.Tick += (s, e) => ShowWhatComes();
        }

        /// <summary>Called whenever the buttons of the page may have to change.</summary>
        public Action? StateChanged { get; set; }

        /// <summary>Called on the work's thread when a receiver was found, to tell about it.</summary>
        public Action? Found { get; set; }

        public ReceiverSetup? Setup { get; private set; }
        public bool IsBusy { get; private set; }
        public bool IsConnected => link != null;
        public string? Port => (ports.SelectedItem as UsbSerialPortInfo)?.PortName;
        public int Speed => link?.Speed ?? 0;

        public void ScanPorts()
        {
            string? before = Port;
            ports.BeginUpdate();
            ports.Items.Clear();
            foreach (UsbSerialPortInfo port in UsbSerialPortInfo.GetSerialPorts()) ports.Items.Add(port);
            ports.DisplayMember = "FriendlyName";
            ports.EndUpdate();
            ports.SelectedItem = ports.Items.Cast<UsbSerialPortInfo>().FirstOrDefault(p => p.PortName == before)
                // the only one there is needs no choosing
                ?? (ports.Items.Count == 1 ? ports.Items[0] : null);
            if (ports.Items.Count == 0) Tell("No serial port found: plug the receiver in with its USB cable, then press \"" + rescan.Text + "\".", Tone.Bad);
            ShowState();
        }

        public void ShowState()
        {
            ports.Enabled = rescan.Enabled = !IsBusy && !IsConnected;
            connect.Enabled = !IsBusy && (IsConnected || Port != null);
            connect.Text = IsConnected ? "Disconnect" : "Connect";
            StateChanged?.Invoke();
        }

        /// <summary>Runs the work beside the window; a cable pulled out meanwhile ends the connection.</summary>
        public async Task Run(Func<bool> work)
        {
            if (IsBusy) return;
            listener.Stop();
            IsBusy = true;
            ShowState();
            bool keep = false;
            try
            {
                keep = await Task.Run(work);
            }
            catch (OperationCanceledException) { }
            catch (Exception ex) when (ex is IOException || ex is InvalidOperationException || ex is UnauthorizedAccessException || ex is TimeoutException)
            {
                Tell("The connection is lost: " + ex.Message, Tone.Bad);
            }
            catch (Exception ex)
            {
                Tell("Something went wrong: " + ex.Message, Tone.Bad);
            }
            IsBusy = false;
            if (!keep) Disconnect();
            if (closing) return;
            if (IsConnected) listener.Start();
            ShowState();
        }

        public Task ToggleConnection()
        {
            if (!IsConnected) return Run(Connect);
            Disconnect();
            Tell("Disconnected.");
            ShowState();
            return Task.CompletedTask;
        }

        private string? portWanted;

        /// <summary>Opens the chosen port and looks for the receiver at every speed; runs on the work's thread.</summary>
        public bool Connect()
        {
            owner.Invoke(new Action(() => portWanted = Port));
            if (portWanted == null) return false;
            Tell("Looking for the receiver on " + portWanted + " ...");
            try
            {
                link = new SerialPortLink(portWanted, 460800);
            }
            catch (UnauthorizedAccessException)
            {
                Tell(portWanted + " is in use by another program: close AgIO, u-center and whatever else uses it, then connect again.", Tone.Bad);
                return false;
            }
            catch (Exception ex) when (ex is IOException || ex is ArgumentException || ex is InvalidOperationException)
            {
                Tell(portWanted + " cannot be opened: " + ex.Message, Tone.Bad);
                return false;
            }
            Setup = make(link, Tell);
            Setup.Stop = stop.Token;
            if (!Setup.Find())
            {
                Tell("No answer on " + portWanted + " at any speed. Is this the receiver's port, and has the receiver power?", Tone.Bad);
                return false;
            }
            Tell("Found it at " + Speed + " bps.", Tone.Good);
            Found?.Invoke();
            return true;
        }

        public void Disconnect()
        {
            listener.Stop();
            SerialPortLink? old = link;
            link = null;
            Setup = null;
            // a port without its cable may take its time to close
            if (old != null) Task.Run(() => old.Dispose()).Wait(1500);
        }

        private void ShowWhatComes()
        {
            if (IsBusy || Setup == null) return;
            try
            {
                List<ReceiverMessage> messages = Setup.Listen();
                if (!showMessages.Checked || messages.Count == 0) return;
                Append(string.Join("\n", messages.Select(m => m.Line ?? "UBX " + m.Frame![2].ToString("X2") + " " + m.Frame[3].ToString("X2") + ", " + m.Frame.Length + " bytes")), Tone.Detail);
            }
            catch (Exception ex)
            {
                Tell("The connection is lost: " + ex.Message, Tone.Bad);
                Disconnect();
                ShowState();
            }
        }

        /// <summary>Writes a line into the page's log, from any thread.</summary>
        public void Tell(string text, Tone tone = Tone.Plain)
        {
            if (closing || !owner.IsHandleCreated) return;
            if (!owner.InvokeRequired)
            {
                Append(text, tone);
                return;
            }
            try { owner.BeginInvoke(new Action(() => Append(text, tone))); }
            catch (InvalidOperationException) { }   // the window has just gone
        }

        private void Append(string text, Tone tone)
        {
            if (closing || log.IsDisposed) return;
            if (log.TextLength > MaxLogLength)
            {
                bool readOnly = log.ReadOnly;
                log.ReadOnly = false;
                log.Select(0, log.GetFirstCharIndexFromLine(log.GetLineFromCharIndex(MaxLogLength / 2)));
                log.SelectedText = "";
                log.ReadOnly = readOnly;
            }
            log.AppendText(text + "\n", ColorOf(tone));
        }

        private static Color ColorOf(Tone tone)
        {
            switch (tone)
            {
                case Tone.Good: return Color.Green;
                case Tone.Bad: return Color.Red;
                case Tone.Detail: return Color.DimGray;
                default: return Color.Black;
            }
        }

        public void Close()
        {
            closing = true;
            stop.Cancel();
            Disconnect();
        }

        /// <summary>A file that came with the program, wherever the program was started from.</summary>
        public static string FileOfProgram(string name) => Path.Combine(AppDomain.CurrentDomain.BaseDirectory, name);

        /// <summary>The text of a configuration file, or null and a word about it.</summary>
        public string? ReadConfig(string name)
        {
            try
            {
                return File.ReadAllText(FileOfProgram(name), Encoding.UTF8);
            }
            catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException)
            {
                Tell("The configuration file cannot be read: " + ex.Message, Tone.Bad);
                return null;
            }
        }
    }
}
