using System;
using System.Collections.Generic;
using System.Collections.Specialized;
using System.IO;
using System.Linq;
using System.Threading;
using System.Windows.Forms;
using libTeensySharp;
using lunOptics.libTeensySharp;

namespace AOGConfigOMatic.Teensy
{
    public partial class TeensyControl : UserControl
    {
        private readonly List<TeensyFirmwareItem> teensyFirmwareItems = new List<TeensyFirmwareItem>();
        private readonly TeensyWatcher watcher;
        private string chosenFirmware = "";

        /// <summary>The folder under Firmwares this tab lists ("" = all of them).</summary>
        public string FirmwareFolder { get; set; } = "";

        /// <summary>Folders under Firmwares this tab leaves out, separated by ';' ("" = none), e.g. the ones other tabs show.</summary>
        public string ExcludeFolder { get; set; } = "";

        /// <summary>Lines shown in the message box when the tab opens, to tell what its firmwares are.</summary>
        public string InfoText { get; set; } = "";

        public TeensyControl()
        {
            InitializeComponent();
            watcher = new TeensyWatcher(SynchronizationContext.Current);
            watcher.ConnectedTeensies.CollectionChanged += ConnectedTeensiesChanged;
            foreach (var teensy in watcher.ConnectedTeensies)
            {
                lbTeensies.Items.Add(teensy);
            }
            if (lbTeensies.Items.Count > 0) lbTeensies.SelectedIndex = 0;
        }

        private void LogMessage(string Text)
        {
            txtMessages.Text += Text + "\r\n";
            txtMessages.SelectionStart = txtMessages.Text.Length;
            txtMessages.ScrollToCaret();
        }

        /// <summary>A firmware is being written just now.</summary>
        public bool IsBusy { get; private set; }

        private void UpdateFirmwareBox()
        {
            tvFirmware.Nodes.Clear();
            teensyFirmwareItems.Clear();
            chosenFirmware = "";

            // Scan for hex files in Firmwares folder (packaged with application), or the part of it this tab shows
            string firmwaresPath = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "Firmwares", FirmwareFolder ?? "");
            if (Directory.Exists(firmwaresPath))
            {
                // the files lying in the folder itself, then those in the folders under it
                AddHexFilesOf(firmwaresPath, tvFirmware.Nodes);
                ScanDirectoryForHexFiles(firmwaresPath, tvFirmware.Nodes);
            }
            else
            {
                LogMessage("Firmwares folder not found at: " + firmwaresPath);
            }

            tvFirmware.ExpandAll();
            ShowState();
        }

        private void AddHexFilesOf(string directory, TreeNodeCollection nodes)
        {
            foreach (string hexFile in Directory.GetFiles(directory, "*.hex"))
            {
                // Only add if not already in the list
                if (!teensyFirmwareItems.Any(s => s.Location.Equals(hexFile, StringComparison.OrdinalIgnoreCase)))
                    AddFirmware(Path.GetFileNameWithoutExtension(hexFile), hexFile, nodes);
            }
        }

        private TreeNode AddFirmware(string text, string hexFile, TreeNodeCollection nodes)
        {
            var firmwareItem = new TeensyFirmwareItem(text, hexFile);
            teensyFirmwareItems.Add(firmwareItem);
            var node = new TreeNode(text) { Tag = firmwareItem };
            nodes.Add(node);
            return node;
        }

        /// <summary>The buttons: nothing else can be begun while a firmware is being written.</summary>
        private void ShowState()
        {
            btnProgram.Enabled = !IsBusy && chosenFirmware.Length > 0 && lbTeensies.SelectedIndex > -1;
            btnRefreshTeensy.Enabled = btnOwnFile.Enabled = tvFirmware.Enabled = lbTeensies.Enabled = !IsBusy;
        }

        private bool IsExcluded(string directory)
        {
            foreach (string folder in (ExcludeFolder ?? "").Split(new[] { ';' }, StringSplitOptions.RemoveEmptyEntries))
            {
                if (string.Equals(Path.GetFullPath(directory).TrimEnd('\\'),
                        Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "Firmwares", folder.Trim())).TrimEnd('\\'),
                        StringComparison.OrdinalIgnoreCase))
                    return true;
            }
            return false;
        }

        private void ScanDirectoryForHexFiles(string directoryPath, TreeNodeCollection parentNodes)
        {
            try
            {
                // Get all subdirectories
                var subDirs = Directory.GetDirectories(directoryPath);
                
                foreach (var subDir in subDirs)
                {
                    string folderName = Path.GetFileName(subDir);
                    // the folders other tabs show are left out here
                    if (IsExcluded(subDir))
                        continue;
                    TreeNode folderNode = new TreeNode(folderName);
                    folderNode.Tag = null; // Folder node, not a firmware file
                    
                    AddHexFilesOf(subDir, folderNode.Nodes);

                    // Recursively scan subdirectories
                    ScanDirectoryForHexFiles(subDir, folderNode.Nodes);
                    
                    // Only add folder node if it has children
                    if (folderNode.Nodes.Count > 0)
                    {
                        parentNodes.Add(folderNode);
                    }
                }
            }
            catch (Exception ex)
            {
                LogMessage($"Error scanning directory {directoryPath}: {ex.Message}");
            }
        }

        private void ConnectedTeensiesChanged(object sender, NotifyCollectionChangedEventArgs e)
        {
            switch (e.Action)
            {
                case NotifyCollectionChangedAction.Add:
                    foreach (var teensy in e.NewItems)
                    {
                        lbTeensies.Items.Add(teensy);
                    }
                    break;

                case NotifyCollectionChangedAction.Remove:
                    foreach (var teensy in e.OldItems)
                    {
                        lbTeensies.Items.Remove(teensy);
                    }
                    break;
            }
            if (lbTeensies.SelectedIndex == -1 && lbTeensies.Items.Count > 0) lbTeensies.SelectedIndex = 0;
            ShowState();
        }

        private void TeensyControl_Load(object sender, EventArgs e)
        {
            if (!string.IsNullOrEmpty(InfoText))
                foreach (string line in InfoText.Split('\n'))
                    LogMessage(line.TrimEnd('\r'));
            UpdateFirmwareBox();
        }



        private void btnRefreshTeensy_Click(object sender, EventArgs e)
        {
            LogMessage("Rescanning Firmwares folder...");
            UpdateFirmwareBox();
            LogMessage("Firmware list refreshed");
        }

        /// <summary>A firmware file from anywhere on the computer: one's own build, or one somebody sent.</summary>
        private void btnOwnFile_Click(object sender, EventArgs e)
        {
            using (var dialog = new OpenFileDialog { Filter = "Teensy firmware (*.hex)|*.hex", Title = "Choose a firmware file" })
            {
                if (dialog.ShowDialog(this) != DialogResult.OK) return;
                TreeNode node = AddFirmware("Own file: " + dialog.FileName, dialog.FileName, tvFirmware.Nodes);
                tvFirmware.SelectedNode = node;
                node.EnsureVisible();
                tvFirmware.Focus();
            }
        }

        private async void btnProgramTeensy_Click(object sender, EventArgs e)
        {
            string localHexFile = chosenFirmware;
            if (IsBusy || !(lbTeensies.SelectedItem is ITeensy teensy)) return;

            string? problem = HexFile.Problem(localHexFile);
            if (problem != null)
            {
                LogMessage("This firmware file cannot be used: " + problem + " (" + localHexFile + ")");
                return;
            }

            LogMessage("Programming " + Path.GetFileNameWithoutExtension(localHexFile) + " - do not pull the cable!");
            IsBusy = true;
            ShowState();
            try
            {
                var progress = new Progress<int>(v => pbProgram.Value = Math.Max(pbProgram.Minimum, Math.Min(pbProgram.Maximum, v)));
                string result = (await teensy.UploadAsync(localHexFile, progress)).ToString();
                if (result == "OK")
                {
                    LogMessage("Finished programming");
                }
                else if (result == "RebootError")
                {
                    LogMessage("Couldn't reboot Teensy - try pressing the white button on it to trigger download and press Program again");
                }
                else
                {
                    LogMessage("Error: " + result);
                    LogMessage("Are you sure nothing else is using the Teensy?");
                    LogMessage("Close the Arduino IDE and try again, or unplug/reinsert the Teensy");
                }
            }
            catch (Exception ex)
            {
                // the cable pulled out, or the file in use
                LogMessage("NOT finished: " + ex.Message);
                LogMessage("Plug the Teensy in again, press the white button on it, then press Program once more");
            }
            finally
            {
                IsBusy = false;
                pbProgram.Value = 0;
                ShowState();
            }
        }

        private void tvFirmware_AfterSelect(object sender, TreeViewEventArgs e)
        {
            // a folder is no firmware
            chosenFirmware = (e.Node?.Tag as TeensyFirmwareItem)?.Location ?? "";
            ShowState();
        }
    }

    public class TeensyFirmwareItem
    {
        public string DisplayText { get; set; }
        public string Location { get; set; }

        // Constructor
        public TeensyFirmwareItem(string displayText, string location)
        {
            DisplayText = displayText;
            Location = location;
        }
    }
}
