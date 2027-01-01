using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Threading.Tasks;
using System.Windows.Forms;
using Newtonsoft.Json;

namespace AOGConfigOMatic.AgOpenGPS
{
    public partial class AgOpenGpsControl : UserControl
    {
        private readonly HttpClient _httpClient;
        private readonly List<AgOpenGpsRelease> _releases = new List<AgOpenGpsRelease>();
        private string _downloadPath = @"C:\AgOpenGPS";
        private bool _includePreReleases = false;
        private bool _readingStart = false;
        private bool _closed = false;

        /// <summary>Where the AgOpenGPS releases come from: the one this program belongs to first.</summary>
        private static readonly string[] Repositories = { "trueAnonymous808/AgOpenGPS", "AgOpenGPS-Official/AgOpenGPS" };

        private string Repository => Repositories[Math.Max(0, cboSource.SelectedIndex)];

        /// <summary>AgOpenGPS is being installed just now.</summary>
        public bool IsBusy { get; private set; }

        public AgOpenGpsControl()
        {
            InitializeComponent();
            _httpClient = new HttpClient();
            _httpClient.DefaultRequestHeaders.Add("User-Agent", "AOGConfigOMatic");
            
            // Load settings
            LoadSettings();
            
            // Initialize UI
            InitializeUI();
        }

        private void LoadSettings()
        {
            try
            {
                string? last = WindowsStart.InstallFolder;
                _downloadPath = !string.IsNullOrWhiteSpace(last) ? last!
                    : System.Configuration.ConfigurationManager.AppSettings["AgOpenGPS_DownloadPath"] ?? @"C:\AgOpenGPS";
                _includePreReleases = bool.Parse(System.Configuration.ConfigurationManager.AppSettings["AgOpenGPS_IncludePreReleases"] ?? "false");
            }
            catch
            {
                // Use defaults if config reading fails
                _downloadPath = @"C:\AgOpenGPS";
                _includePreReleases = false;
            }
        }

        private void InitializeUI()
        {
            txtDownloadPath.Text = _downloadPath;
            chkIncludePreReleases.Checked = _includePreReleases;
            cboSource.SelectedIndex = 0;
            
            // Update local installation info
            UpdateLocalInstallationInfo();
        }

        private bool EnsureDownloadDirectoryExists()
        {
            if (string.IsNullOrWhiteSpace(_downloadPath))
            {
                MessageBox.Show("Download path is not set.", "Error", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                return false;
            }

            if (!Directory.Exists(_downloadPath))
            {
                try
                {
                    Directory.CreateDirectory(_downloadPath);
                    lblStatus.Text = $"Created directory: {_downloadPath}";
                }
                catch (Exception ex)
                {
                    MessageBox.Show($"Could not create download directory '{_downloadPath}': {ex.Message}", 
                        "Directory Creation Failed", MessageBoxButtons.OK, MessageBoxIcon.Error);
                    return false;
                }
            }
            
            return true;
        }

        public async Task RefreshReleases()
        {
            try
            {
                btnRefresh.Enabled = false;
                btnCheckLatest.Enabled = false;
                progressBar.Visible = true;
                lblStatus.Text = "Fetching releases...";

                await FetchReleasesFromGitHub();
                PopulateReleasesGrid();

                lblStatus.Text = $"Found {_releases.Count} releases";
            }
            catch (Exception ex)
            {
                // no internet in the yard is no reason for a window to click away
                if (_closed) return;
                lblStatus.Text = $"The list of releases cannot be fetched: {ex.Message}";
            }
            finally
            {
                btnRefresh.Enabled = true;
                btnCheckLatest.Enabled = true;
                progressBar.Visible = IsBusy;
            }
        }

        private async Task FetchReleasesFromGitHub()
        {
            string apiUrl = $"https://api.github.com/repos/{Repository}/releases";
            
            var response = await _httpClient.GetStringAsync(apiUrl);
            var allReleases = JsonConvert.DeserializeObject<List<AgOpenGpsRelease>>(response) ?? new List<AgOpenGpsRelease>();

            _releases.Clear();
            
            // Filter releases based on user preferences and take last 10
            var filteredReleases = allReleases
                .Where(r => _includePreReleases || !r.IsPrerelease)
                .Take(10)
                .ToList();

            _releases.AddRange(filteredReleases);
        }

        private void PopulateReleasesGrid()
        {
            dataGridViewReleases.Rows.Clear();

            foreach (var release in _releases)
            {
                var versionText = release.IsPrerelease ? $"{release.TagName}β" : release.TagName;
                var mainAsset = release.Assets?.FirstOrDefault(a => 
                    a.Name.StartsWith("agopengps", StringComparison.OrdinalIgnoreCase) && 
                    a.Name.EndsWith(".zip", StringComparison.OrdinalIgnoreCase));
                var sizeText = mainAsset != null ? FormatFileSize(mainAsset.Size) : "N/A";

                dataGridViewReleases.Rows.Add(
                    versionText,
                    release.PublishedAt.ToString("yyyy-MM-dd"),
                    TruncateDescription(release.Body ?? release.Name),
                    sizeText
                );
            }
        }

        private string FormatFileSize(long bytes)
        {
            if (bytes >= 1073741824) return $"{bytes / 1073741824.0:F1} GB";
            if (bytes >= 1048576) return $"{bytes / 1048576.0:F1} MB";
            if (bytes >= 1024) return $"{bytes / 1024.0:F1} KB";
            return $"{bytes} B";
        }

        private string TruncateDescription(string description)
        {
            if (string.IsNullOrEmpty(description)) return "";
            
            // Remove markdown and limit length
            var cleaned = description.Replace("#", "").Replace("*", "").Replace("\r\n", " ").Replace("\n", " ");
            return cleaned.Length > 50 ? cleaned.Substring(0, 47) + "..." : cleaned;
        }

        public void TabChanged()
        {
            // Called when tab becomes active - refresh if needed
            if (_releases.Count == 0)
            {
                _ = RefreshReleases();
            }
        }

        public void Close()
        {
            // Cleanup when form is closing
            _closed = true;
            _httpClient?.Dispose();
        }

        private void cboSource_SelectedIndexChanged(object sender, EventArgs e)
        {
            // before the page is first shown nothing is fetched
            if (_releases.Count > 0) _ = RefreshReleases();
        }

        // Event handlers
        private async void btnRefresh_Click(object sender, EventArgs e)
        {
            await RefreshReleases();
        }

        private void btnCheckLatest_Click(object sender, EventArgs e)
        {
            try
            {
                System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo($"https://github.com/{Repository}/releases/latest") { UseShellExecute = true });
            }
            catch (Exception ex)
            {
                lblStatus.Text = $"Could not open browser: {ex.Message}";
            }
        }

        private void chkIncludePreReleases_CheckedChanged(object sender, EventArgs e)
        {
            _includePreReleases = chkIncludePreReleases.Checked;
            // Save setting and refresh if we have releases loaded
            if (_releases.Count > 0)
            {
                _ = RefreshReleases();
            }
        }

        private void btnBrowsePath_Click(object sender, EventArgs e)
        {
            using (var folderDialog = new FolderBrowserDialog())
            {
                folderDialog.SelectedPath = _downloadPath;
                folderDialog.Description = "Select AgOpenGPS download/install directory";

                if (folderDialog.ShowDialog() == DialogResult.OK)
                {
                    _downloadPath = folderDialog.SelectedPath;
                    txtDownloadPath.Text = _downloadPath;
                    WindowsStart.InstallFolder = _downloadPath;
                    UpdateLocalInstallationInfo();
                }
            }
        }

        private async void btnDownloadZip_Click(object sender, EventArgs e)
        {
            await DownloadSelectedRelease("zip");
        }

        private void btnLaunchAgOpenGPS_Click(object sender, EventArgs e)
        {
            try
            {
                string? agOpenGpsExe = AgOpenGpsInstall.FindExe(_downloadPath);
                if (agOpenGpsExe != null)
                {
                    System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(agOpenGpsExe) { WorkingDirectory = Path.GetDirectoryName(agOpenGpsExe) });
                }
                else
                {
                    MessageBox.Show("agopengps.exe not found in the installation directory.", "Not Found", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                }
            }
            catch (Exception ex)
            {
                MessageBox.Show($"Could not launch AgOpenGPS: {ex.Message}", "Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }

        private void btnOpenInstallFolder_Click(object sender, EventArgs e)
        {
            try
            {
                if (Directory.Exists(_downloadPath))
                {
                    System.Diagnostics.Process.Start("explorer.exe", _downloadPath);
                }
                else
                {
                    MessageBox.Show("Installation directory does not exist.", "Not Found", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                }
            }
            catch (Exception ex)
            {
                MessageBox.Show($"Could not open folder: {ex.Message}", "Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }

        private void UpdateLocalInstallationInfo()
        {
            string? agOpenGpsExe = AgOpenGpsInstall.FindExe(_downloadPath);

            if (!string.IsNullOrEmpty(agOpenGpsExe) && File.Exists(agOpenGpsExe))
            {
                try
                {
                    var versionInfo = System.Diagnostics.FileVersionInfo.GetVersionInfo(agOpenGpsExe);
                    lblInstalledVersion.Text = $"Installed Version: {versionInfo.FileVersion ?? "Unknown"}";
                    lblInstallPath.Text = $"Install Path: {Path.GetDirectoryName(agOpenGpsExe)}";
                    btnLaunchAgOpenGPS.Enabled = true;
                    btnOpenInstallFolder.Enabled = true;
                }
                catch
                {
                    lblInstalledVersion.Text = "Installed Version: (detected, version unknown)";
                    lblInstallPath.Text = $"Install Path: {Path.GetDirectoryName(agOpenGpsExe)}";
                    btnLaunchAgOpenGPS.Enabled = true;
                    btnOpenInstallFolder.Enabled = true;
                }
            }
            else
            {
                lblInstalledVersion.Text = "Installed Version: (not detected)";
                lblInstallPath.Text = $"Install Path: {_downloadPath}";
                btnLaunchAgOpenGPS.Enabled = false;
                btnOpenInstallFolder.Enabled = Directory.Exists(_downloadPath);
            }
            
            // Update startup checkbox state
            UpdateStartupCheckboxState();
        }


        private void UpdateStartupCheckboxState()
        {
            // only shown here: setting the box from the program must not change anything in Windows
            _readingStart = true;
            try
            {
                chkStartWithWindows.Checked = WindowsStart.IsOn();
            }
            catch
            {
                // If we can't read registry, assume it's not set
                chkStartWithWindows.Checked = false;
            }
            finally
            {
                _readingStart = false;
            }
        }

        private void chkStartWithWindows_CheckedChanged(object sender, EventArgs e)
        {
            if (_readingStart) return;
            try
            {
                if (chkStartWithWindows.Checked)
                {
                    string? agOpenGpsExe = AgOpenGpsInstall.FindExe(_downloadPath);
                    if (agOpenGpsExe == null)
                    {
                        lblStatus.Text = "AgOpenGPS is not installed in this folder";
                    }
                    else
                    {
                        WindowsStart.Set(agOpenGpsExe);
                        lblStatus.Text = "AgOpenGPS added to Windows startup";
                    }
                }
                else
                {
                    WindowsStart.Set(null);
                    lblStatus.Text = "AgOpenGPS removed from Windows startup";
                }
            }
            catch (Exception ex)
            {
                MessageBox.Show($"Could not modify startup settings: {ex.Message}",
                    "Startup Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
            // the box shows what Windows has now, also when it could not be changed
            UpdateStartupCheckboxState();
        }

        private void btnCreateDesktopShortcut_Click(object sender, EventArgs e)
        {
            try
            {
                string? agOpenGpsExe = AgOpenGpsInstall.FindExe(_downloadPath);
                if (agOpenGpsExe == null)
                {
                    lblStatus.Text = "AgOpenGPS is not installed in this folder";
                    return;
                }

                // Create desktop shortcut
                string desktopPath = Environment.GetFolderPath(Environment.SpecialFolder.Desktop);
                string shortcutPath = Path.Combine(desktopPath, "AgOpenGPS.lnk");
                
                // Use WScript.Shell COM object to create shortcut (without dynamic)
                Type shellType = Type.GetTypeFromProgID("WScript.Shell");
                object shell = Activator.CreateInstance(shellType);
                object shortcut = shellType.InvokeMember("CreateShortcut", System.Reflection.BindingFlags.InvokeMethod, 
                    null, shell, new object[] { shortcutPath });
                
                // Set shortcut properties
                Type shortcutType = shortcut.GetType();
                shortcutType.InvokeMember("TargetPath", System.Reflection.BindingFlags.SetProperty, null, shortcut, new object?[] { agOpenGpsExe });
                shortcutType.InvokeMember("WorkingDirectory", System.Reflection.BindingFlags.SetProperty, null, shortcut, new object[] { Path.GetDirectoryName(agOpenGpsExe) });
                shortcutType.InvokeMember("Description", System.Reflection.BindingFlags.SetProperty, null, shortcut, new object[] { "AgOpenGPS - Precision Agriculture Application" });
                shortcutType.InvokeMember("Save", System.Reflection.BindingFlags.InvokeMethod, null, shortcut, null);
                
                lblStatus.Text = "Desktop shortcut created successfully";
                MessageBox.Show($"Desktop shortcut created successfully at:\n{shortcutPath}", 
                    "Shortcut Created", MessageBoxButtons.OK, MessageBoxIcon.Information);
            }
            catch (Exception ex)
            {
                MessageBox.Show($"Could not create desktop shortcut: {ex.Message}", 
                    "Shortcut Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
        }

        private void dataGridViewReleases_SelectionChanged(object sender, EventArgs e)
        {
            if (dataGridViewReleases.SelectedRows.Count > 0)
            {
                var selectedIndex = dataGridViewReleases.SelectedRows[0].Index;
                if (selectedIndex < _releases.Count)
                {
                    var selectedRelease = _releases[selectedIndex];
                    lblSelectedRelease.Text = $"Selected: {selectedRelease.TagName}";
                }
            }
            else
            {
                lblSelectedRelease.Text = "Selected: (none)";
            }
        }

        private async Task DownloadSelectedRelease(string assetType)
        {
            if (dataGridViewReleases.SelectedRows.Count == 0)
            {
                MessageBox.Show("Please select a release to download.", "No Selection", MessageBoxButtons.OK, MessageBoxIcon.Information);
                return;
            }

            var selectedIndex = dataGridViewReleases.SelectedRows[0].Index;
            if (selectedIndex >= _releases.Count) return;

            var selectedRelease = _releases[selectedIndex];
            
            // Find AgOpenGPS zip file (agopengps*.zip)
            var targetAsset = selectedRelease.Assets?.FirstOrDefault(a => 
                a.Name.StartsWith("agopengps", StringComparison.OrdinalIgnoreCase) && 
                a.Name.EndsWith(".zip", StringComparison.OrdinalIgnoreCase));

            if (targetAsset == null)
            {
                MessageBox.Show("No AgOpenGPS zip file found for this release.", "Not Available", MessageBoxButtons.OK, MessageBoxIcon.Information);
                return;
            }

            try
            {
                // Ensure download directory exists before attempting download
                if (!EnsureDownloadDirectoryExists())
                {
                    return; // Exit if directory creation failed
                }

                IsBusy = true;
                btnDownloadZip.Enabled = btnBrowsePath.Enabled = false;
                progressBar.Visible = true;
                progressBar.Value = 0;
                lblStatus.Text = $"Downloading {targetAsset.Name}...";

                string downloadPath = Path.Combine(_downloadPath, Path.GetFileName(targetAsset.Name));
                await DownloadFile(targetAsset.DownloadUrl, downloadPath, targetAsset.Size);

                lblStatus.Text = "Extracting files...";
                progressBar.Style = ProgressBarStyle.Marquee;
                
                string folder = _downloadPath;
                await Task.Run(() => AgOpenGpsInstall.Install(downloadPath, folder));
                WindowsStart.InstallFolder = folder;

                lblStatus.Text = "Installation completed!";
                
                // Update local installation info after extraction
                UpdateLocalInstallationInfo();
                
                MessageBox.Show($"AgOpenGPS {selectedRelease.TagName} has been successfully installed to:\n{_downloadPath}", 
                    "Installation Complete", MessageBoxButtons.OK, MessageBoxIcon.Information);
                
                // Optionally delete the zip file after extraction
                try
                {
                    File.Delete(downloadPath);
                }
                catch
                {
                    // Ignore if we can't delete the zip file
                }
            }
            catch (Exception ex)
            {
                if (_closed) return;
                lblStatus.Text = "Not installed";
                MessageBox.Show($"AgOpenGPS was not installed: {ex.Message}", "Error", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
            finally
            {
                IsBusy = false;
                btnDownloadZip.Enabled = btnBrowsePath.Enabled = true;
                progressBar.Style = ProgressBarStyle.Blocks;
                progressBar.Visible = false;
            }
        }

        private async Task DownloadFile(string url, string filePath, long size)
        {
            using (var response = await _httpClient.GetAsync(url, HttpCompletionOption.ResponseHeadersRead))
            {
                response.EnsureSuccessStatusCode();

                var totalBytes = response.Content.Headers.ContentLength ?? 0;
                using (var contentStream = await response.Content.ReadAsStreamAsync())
                using (var fileStream = new FileStream(filePath, FileMode.Create, FileAccess.Write, FileShare.None, 8192, true))
                {
                    var buffer = new byte[8192];
                    var totalBytesRead = 0L;
                    int bytesRead;

                    while ((bytesRead = await contentStream.ReadAsync(buffer, 0, buffer.Length)) > 0)
                    {
                        await fileStream.WriteAsync(buffer, 0, bytesRead);
                        totalBytesRead += bytesRead;

                        if (totalBytes > 0)
                        {
                            var percentage = (int)((totalBytesRead * 100) / totalBytes);
                            progressBar.Value = Math.Min(percentage, 100);
                        }
                    }

                    // a connection that breaks off may look like the end of the file
                    if (size > 0 && totalBytesRead != size) throw new IOException("the download broke off, try again");
                }
            }
        }
    }

    // Data models for GitHub API
    public class AgOpenGpsRelease
    {

        [JsonProperty("html_url")]
        public string HTMLUrl { get; set; } = null!;

        [JsonProperty("tag_name")]
        public string TagName { get; set; } = null!;

        [JsonProperty("name")]
        public string Name { get; set; } = null!;

        [JsonProperty("published_at")]
        public DateTime PublishedAt { get; set; }

        [JsonProperty("body")]
        public string Body { get; set; } = null!;

        [JsonProperty("prerelease")]
        public bool IsPrerelease { get; set; }

        [JsonProperty("assets")]
        public List<ReleaseAsset> Assets { get; set; } = new List<ReleaseAsset>();
    }

    public class ReleaseAsset
    {
        [JsonProperty("name")]
        public string Name { get; set; } = null!;

        [JsonProperty("browser_download_url")]
        public string DownloadUrl { get; set; } = null!;

        [JsonProperty("size")]
        public long Size { get; set; }

        [JsonProperty("content_type")]
        public string ContentType { get; set; } = null!;
    }
}