using System;
using System.Windows.Forms;
using AOGConfigOMatic.Receivers;

namespace AOGConfigOMatic.UM982
{
    public partial class UM982Control : UserControl
    {
        private readonly ReceiverPage page;

        public UM982Control()
        {
            InitializeComponent();
            page = new ReceiverPage(this, lbCOMPortsUM982, btnURefreshUM982, btnConnectUM982, txtSerialChatUM982, chkShowMessagesUM982,
                (link, tell) => new Um982Setup(link, tell))
            {
                StateChanged = ShowState,
                Found = TellAboutReceiver
            };
        }

        /// <summary>Settings are being written just now.</summary>
        public bool IsBusy => page.IsBusy;

        private void UM982Control_Load(object sender, EventArgs e) => page.ScanPorts();

        public void Close() => page.Close();

        private void ShowState()
        {
            btnConfigUM982.Enabled = panel1.Enabled = page.IsConnected && !page.IsBusy;
            txtUM982Status.Text = page.IsBusy ? "Working ..."
                : page.Setup is Um982Setup receiver ? receiver.Version + "\r\nconnected at " + page.Speed + " bps"
                : "Not connected";
        }

        // on the work's thread
        private void TellAboutReceiver()
        {
            var receiver = (Um982Setup)page.Setup!;
            page.Tell("Receiver: " + receiver.Version, Tone.Good);
            page.Tell("It is set up like this now:");
            receiver.ShowSettings();
            page.Tell("Choose Single or Dual, then press \"" + btnConfigUM982.Text + "\".");
        }

        private void btnURefreshUM982_Click(object sender, EventArgs e) => page.ScanPorts();

        private void lbCOMPortsUM982_SelectedIndexChanged(object sender, EventArgs e) => page.ShowState();

        private async void btnConnectUM982_Click(object sender, EventArgs e) => await page.ToggleConnection();

        private async void btnConfigUM982_Click(object sender, EventArgs e)
        {
            bool dual = btnUMDual.Checked;
            string? config = page.ReadConfig(dual ? "ConfigUM982D.txt" : "ConfigUM982S.txt");
            if (config == null || page.Setup == null) return;
            page.Tell("Configuring for " + (dual ? "two antennas" : "one antenna") + " ...");
            ReceiverSetup receiver = page.Setup;
            await page.Run(() =>
            {
                receiver.Configure(config);
                return true;
            });
        }
    }
}
