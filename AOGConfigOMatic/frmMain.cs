using System;
using System.Diagnostics;
using System.Drawing;
using System.Windows.Forms;

namespace AOGConfigOMatic
{
    public partial class frmMain : Form
    {
        public frmMain()
        {
            InitializeComponent();
        }

        private void tbPages_SelectedIndexChanged(object sender, EventArgs e)
        {
            if (tbPages.SelectedTab == tabAgOpenGPS) agOpenGpsControl.TabChanged();
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            bool busy = uBloxControl.IsBusy || um982Control.IsBusy || agOpenGpsControl.IsBusy
                || teensyControl.IsBusy || aogFirmwareControl.IsBusy || otaFirmwareControl.IsBusy;
            if (busy && e.CloseReason == CloseReason.UserClosing && MessageBox.Show(this,
                "The program is still working. If it is closed now, the receiver or the Teensy may be left half written.\r\n\r\nClose it all the same?",
                Text, MessageBoxButtons.YesNo, MessageBoxIcon.Warning, MessageBoxDefaultButton.Button2) != DialogResult.Yes)
            {
                e.Cancel = true;
                return;
            }
            uBloxControl.Close();
            um982Control.Close();
            agOpenGpsControl.Close();
            base.OnFormClosing(e);
        }

        private void btnHelp_Click(object sender, EventArgs e)
        {
            ContextMenuStrip contexMenu = new ContextMenuStrip();
            contexMenu.Font = new Font("Microsoft Sans Serif", 14);
            foreach (string[] link in Links) contexMenu.Items.Add(link[0]).Tag = link[1];
            contexMenu.ItemClicked += contexMenu_ItemClicked;
            contexMenu.Show(Cursor.Position.X, Cursor.Position.Y);
        }

        private static readonly string[][] Links =
        {
            new[] { "This program", "https://github.com/trueAnonymous808/AOGConfigOMatic" },
            new[] { "AgOpenGPS with network update and RawGNSS", "https://github.com/trueAnonymous808/AgOpenGPS" },
            new[] { "Original AOGConfig-O-Matic", "https://github.com/lansalot/AOGConfigOMatic" },
            new[] { "Original AgOpenGPS", "https://github.com/AgOpenGPS-Official/AgOpenGPS" },
            new[] { "AgOpenGPS Tools", "https://github.com/lansalot/AgOpenGPS-Tools" },
            new[] { "AgOpenGPS videos", "https://www.youtube.com/playlist?list=PL1N2N2XFHWW1fIDhb7koOa7hxH0LGppYc" },
            new[] { "AgHardware", "https://github.com/AgHardware" },
            new[] { "AOG Discourse", "https://discourse.agopengps.com/" },
            new[] { "Donate to AOG!", "https://www.buymeacoffee.com/agopengps" }
        };

        private void contexMenu_ItemClicked(object sender, ToolStripItemClickedEventArgs e)
        {
            try
            {
                Process.Start((string)e.ClickedItem.Tag);
            }
            catch (Exception ex)
            {
                // no browser is set in Windows
                MessageBox.Show(this, e.ClickedItem.Tag + "\r\n\r\n" + ex.Message, "The page cannot be opened", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            }
        }

        private void frmMain_Load(object sender, EventArgs e)
        {
            var version = FileVersionInfo.GetVersionInfo(Application.ExecutablePath).FileVersion;
            this.Text = $"aogConfigOMatic v{version}";
        }
    }
}
