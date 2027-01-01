using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Threading;
using System.Windows.Forms;
using AOGConfigOMatic.Receivers;

namespace AOGConfigOMatic.UBlox
{
    public partial class UBloxControl : UserControl
    {
        private const string FirmwareFile = "UBX113.bin", Updater = "ubxfwupdate.exe";

        private readonly ReceiverPage page;

        public UBloxControl()
        {
            InitializeComponent();
            page = new ReceiverPage(this, lbCOMPorts, btnURefresh, btnConnect, richTextBoxSerialChat, chkShowMessages,
                (link, tell) => new F9pSetup(link, tell) { Progress = ShowProgress })
            {
                StateChanged = ShowState,
                Found = TellAboutReceiver
            };
        }

        /// <summary>Settings or the firmware are being written just now.</summary>
        public bool IsBusy => page.IsBusy;

        private void UBloxControl_Load(object sender, EventArgs e) => page.ScanPorts();

        public void Close() => page.Close();

        private void ShowState()
        {
            btnConfigF9P.Enabled = pblF9PConfig.Enabled = page.IsConnected && !page.IsBusy;
            // also without a connection: a receiver whose firmware is damaged does not answer
            btnF9PFlashFirmware.Enabled = !page.IsBusy && page.Port != null;
            if (!page.IsBusy) pbConfiguration.Value = 0;

            var receiver = page.Setup as F9pSetup;
            if (page.IsBusy) return;
            lblFirmware.Text = receiver == null ? "Not connected" : string.Join("\n", receiver.Version) + "\n\nconnected at " + page.Speed + " bps";
            lblFirmwareWarning.Text = receiver == null ? "" : receiver.HasWantedFirmware ? "Correct firmware version" : "Incorrect firmware version";
            lblFirmwareWarning.ForeColor = receiver != null && receiver.HasWantedFirmware ? Color.Green : Color.Red;
        }

        private void ShowProgress(int done, int of) => BeginInvoke(new Action(() =>
        {
            pbConfiguration.Maximum = of;
            pbConfiguration.Value = Math.Min(done, of);
        }));

        // on the work's thread
        private void TellAboutReceiver()
        {
            var receiver = (F9pSetup)page.Setup!;
            if (receiver.HasWantedFirmware) page.Tell("Its firmware is right. Choose how it is used, then press \"" + btnConfigF9P.Text + "\".", Tone.Good);
            else page.Tell("Its firmware is not " + F9pSetup.WantedFirmware + ": press \"" + btnF9PFlashFirmware.Text + "\" first.", Tone.Bad);
        }

        private void btnURefresh_Click(object sender, EventArgs e) => page.ScanPorts();

        private void lbCOMPorts_SelectedIndexChanged(object sender, EventArgs e) => page.ShowState();

        private async void btnConnect_Click(object sender, EventArgs e) => await page.ToggleConnection();

        private async void btnConfigF9P_Click(object sender, EventArgs e)
        {
            if (!(page.Setup is F9pSetup receiver)) return;
            if (!receiver.HasWantedFirmware)
            {
                MessageBox.Show(this, "The firmware must be version 1.13. Please flash it first.", "Configure F9P", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return;
            }
            RadioButton use = rbDualRelPos.Checked ? rbDualRelPos : rbDualLocation.Checked ? rbDualLocation : rbSingleF9P;
            string? config = page.ReadConfig(use == rbDualRelPos ? "DualRelPos.txt" : use == rbDualLocation ? "DualPosition.txt" : "Single.txt");
            if (config == null) return;
            page.Tell("Configuring as \"" + use.Text + "\" ...");
            await page.Run(() =>
            {
                receiver.Configure(config);
                return true;
            });
        }

        private async void btnF9PFlashFirmware_Click(object sender, EventArgs e)
        {
            string? port = page.Port;
            if (port == null) return;
            string? missing = new[] { Updater, FirmwareFile }.FirstOrDefault(f => !File.Exists(ReceiverPage.FileOfProgram(f)));
            if (missing != null)
            {
                page.Tell(missing + " is missing beside the program: unpack the whole download again.", Tone.Bad);
                return;
            }
            if (MessageBox.Show(this, "This will flash the F9P with v1.13. It takes some minutes.\r\n\r\nDo not pull the cable and do not close the program meanwhile!\r\n\r\nReady?",
                "Flash F9P", MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes) return;

            int speed = page.IsConnected ? page.Speed : 460800;
            page.Disconnect();   // the updater needs the port for itself
            page.Tell("Flashing the F9P firmware ...");
            await page.Run(() => Flash(port, speed));
        }

        /// <summary>The updater's words: port, the speeds (now : while starting : while writing), and the firmware.</summary>
        public static string UpdaterArguments(string port, int speed)
        {
            // over a real USB port any speed does; on a serial adapter the receiver only hears its own
            int start = speed == 38400 ? 38400 : 9600;
            return $@"-p \\.\{port} -b {speed}:{start}:460800 -a 1 --no-fis 1 -s 1 -t 1 -v 1 {FirmwareFile}";
        }

        // on the work's thread
        private bool Flash(string port, int speed)
        {
            int ended;
            using (var process = new Process())
            {
                process.StartInfo = new ProcessStartInfo(ReceiverPage.FileOfProgram(Updater), UpdaterArguments(port, speed))
                {
                    WorkingDirectory = AppDomain.CurrentDomain.BaseDirectory,
                    UseShellExecute = false,
                    RedirectStandardOutput = true,
                    RedirectStandardError = true,
                    CreateNoWindow = true
                };
                process.OutputDataReceived += (s, e) => { if (e.Data != null) page.Tell(e.Data, Tone.Detail); };
                process.ErrorDataReceived += (s, e) => { if (e.Data != null) page.Tell(e.Data, Tone.Bad); };
                try
                {
                    process.Start();
                }
                catch (System.ComponentModel.Win32Exception ex)
                {
                    page.Tell("The updater could not be started: " + ex.Message, Tone.Bad);
                    return false;
                }
                process.BeginOutputReadLine();
                process.BeginErrorReadLine();
                process.WaitForExit();
                ended = process.ExitCode;
            }
            if (ended != 0)
            {
                page.Tell("The firmware was NOT written (the updater ended with " + ended + "). See its words above, then try again.", Tone.Bad);
                return false;
            }
            // the receiver itself has to say that it runs the new firmware
            page.Tell("The updater is done. Asking the receiver for its firmware ...");
            Thread.Sleep(3000);
            return page.Connect();
        }
    }
}
