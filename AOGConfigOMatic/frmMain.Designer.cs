using libTeensySharp;
using lunOptics.libTeensySharp;
using System;
using System.Collections.Specialized;
using System.IO;
using System.Threading;
using System.Windows.Forms;


namespace AOGConfigOMatic
{
    partial class frmMain
    {
        /// <summary>
        /// Required designer variable.
        /// </summary>
        private System.ComponentModel.IContainer components = null;

        /// <summary>
        /// Clean up any resources being used.
        /// </summary>
        /// <param name="disposing">true if managed resources should be disposed; otherwise, false.</param>
        protected override void Dispose(bool disposing)
        {
            if (disposing && (components != null))
            {
                components.Dispose();
            }
            base.Dispose(disposing);
        }

        #region Windows Form Designer generated code

        /// <summary>
        /// Required method for Designer support - do not modify
        /// the contents of this method with the code editor.
        /// </summary>
        private void InitializeComponent()
        {
            System.ComponentModel.ComponentResourceManager resources = new System.ComponentModel.ComponentResourceManager(typeof(frmMain));
            this.tbPages = new System.Windows.Forms.TabControl();
            this.tabGPS = new System.Windows.Forms.TabPage();
            this.uBloxControl = new AOGConfigOMatic.UBlox.UBloxControl();
            this.tabTeensy = new System.Windows.Forms.TabPage();
            this.teensyControl = new AOGConfigOMatic.Teensy.TeensyControl();
            this.tabAogFirmware = new System.Windows.Forms.TabPage();
            this.aogFirmwareControl = new AOGConfigOMatic.Teensy.TeensyControl();
            this.tabOtaFirmware = new System.Windows.Forms.TabPage();
            this.otaFirmwareControl = new AOGConfigOMatic.Teensy.TeensyControl();
            this.tabUM982 = new System.Windows.Forms.TabPage();
            this.um982Control = new AOGConfigOMatic.UM982.UM982Control();
            this.tabAgOpenGPS = new System.Windows.Forms.TabPage();
            this.agOpenGpsControl = new AOGConfigOMatic.AgOpenGPS.AgOpenGpsControl();
            this.btnHelp = new System.Windows.Forms.Button();
            this.tbPages.SuspendLayout();
            this.tabGPS.SuspendLayout();
            this.tabTeensy.SuspendLayout();
            this.tabAogFirmware.SuspendLayout();
            this.tabOtaFirmware.SuspendLayout();
            this.tabUM982.SuspendLayout();
            this.tabAgOpenGPS.SuspendLayout();
            this.SuspendLayout();
            // 
            // tbPages
            // 
            this.tbPages.Appearance = System.Windows.Forms.TabAppearance.Buttons;
            this.tbPages.Controls.Add(this.tabGPS);
            this.tbPages.Controls.Add(this.tabTeensy);
            this.tbPages.Controls.Add(this.tabAogFirmware);
            this.tbPages.Controls.Add(this.tabOtaFirmware);
            this.tbPages.Controls.Add(this.tabUM982);
            this.tbPages.Controls.Add(this.tabAgOpenGPS);
            this.tbPages.Font = new System.Drawing.Font("Microsoft Sans Serif", 18F, System.Drawing.FontStyle.Regular, System.Drawing.GraphicsUnit.Point, ((byte)(0)));
            this.tbPages.Location = new System.Drawing.Point(10, 11);
            this.tbPages.Name = "tbPages";
            this.tbPages.SelectedIndex = 0;
            this.tbPages.Size = new System.Drawing.Size(728, 584);
            this.tbPages.TabIndex = 11;
            this.tbPages.SelectedIndexChanged += new System.EventHandler(this.tbPages_SelectedIndexChanged);
            // 
            // tabGPS
            // 
            this.tabGPS.Controls.Add(this.uBloxControl);
            this.tabGPS.Location = new System.Drawing.Point(4, 41);
            this.tabGPS.Name = "tabGPS";
            this.tabGPS.Size = new System.Drawing.Size(720, 539);
            this.tabGPS.TabIndex = 1;
            this.tabGPS.Text = "Ublox";
            this.tabGPS.UseVisualStyleBackColor = true;
            // 
            // uBloxControl
            // 
            this.uBloxControl.Font = new System.Drawing.Font("Microsoft Sans Serif", 8.5F);
            this.uBloxControl.Location = new System.Drawing.Point(0, 0);
            this.uBloxControl.Margin = new System.Windows.Forms.Padding(7);
            this.uBloxControl.Name = "uBloxControl";
            this.uBloxControl.Size = new System.Drawing.Size(720, 539);
            this.uBloxControl.TabIndex = 14;
            // 
            // tabTeensy
            // 
            this.tabTeensy.Controls.Add(this.teensyControl);
            this.tabTeensy.Location = new System.Drawing.Point(4, 41);
            this.tabTeensy.Name = "tabTeensy";
            this.tabTeensy.Padding = new System.Windows.Forms.Padding(3);
            this.tabTeensy.Size = new System.Drawing.Size(720, 539);
            this.tabTeensy.TabIndex = 0;
            this.tabTeensy.Text = "Teensy";
            this.tabTeensy.UseVisualStyleBackColor = true;
            // 
            // teensyControl
            // 
            this.teensyControl.Font = new System.Drawing.Font("Microsoft Sans Serif", 8.5F);
            this.teensyControl.Location = new System.Drawing.Point(0, 0);
            this.teensyControl.Margin = new System.Windows.Forms.Padding(7);
            this.teensyControl.Name = "teensyControl";
            this.teensyControl.Size = new System.Drawing.Size(720, 539);
            this.teensyControl.TabIndex = 14;
            this.teensyControl.ExcludeFolder = "AgOpenGPS-OTA-RawGNSS;AgOpenGPS-OTA";
            //
            // tabAogFirmware - the AgOpenGPS firmwares modified for AgIO (OTA update, raw GNSS for TDCP)
            //
            this.tabAogFirmware.Controls.Add(this.aogFirmwareControl);
            this.tabAogFirmware.Location = new System.Drawing.Point(4, 41);
            this.tabAogFirmware.Name = "tabAogFirmware";
            this.tabAogFirmware.Padding = new System.Windows.Forms.Padding(3);
            this.tabAogFirmware.Size = new System.Drawing.Size(720, 539);
            this.tabAogFirmware.TabIndex = 4;
            this.tabAogFirmware.Text = "OTA & RawGNSS";
            this.tabAogFirmware.UseVisualStyleBackColor = true;
            //
            // aogFirmwareControl
            //
            this.aogFirmwareControl.Font = new System.Drawing.Font("Microsoft Sans Serif", 8.5F);
            this.aogFirmwareControl.Location = new System.Drawing.Point(0, 0);
            this.aogFirmwareControl.Margin = new System.Windows.Forms.Padding(7);
            this.aogFirmwareControl.Name = "aogFirmwareControl";
            this.aogFirmwareControl.Size = new System.Drawing.Size(720, 539);
            this.aogFirmwareControl.TabIndex = 14;
            this.aogFirmwareControl.FirmwareFolder = "AgOpenGPS-OTA-RawGNSS";
            this.aogFirmwareControl.InfoText =
                "AgOpenGPS firmwares modified for AgIO (source: FirmwareSource in this repository, GPL-3.0):\n" +
                "  - firmware update over Ethernet from AgIO (OTA) - only this first time over USB\n" +
                "  - raw GNSS measurements to AgIO for TDCP in AgOpenGPS\n" +
                "  - receiver (UM982 / F9P) settings over Ethernet from AgIO's module configurator\n" +
                "  - any receiver: F9P or UM982, single or dual antenna, found as it runs\n" +
                "Otherwise they work as the originals. Not tried on a tractor yet.";
            //
            // tabOtaFirmware - the original AgOpenGPS firmwares with only the firmware update over Ethernet added
            //
            this.tabOtaFirmware.Controls.Add(this.otaFirmwareControl);
            this.tabOtaFirmware.Location = new System.Drawing.Point(4, 41);
            this.tabOtaFirmware.Name = "tabOtaFirmware";
            this.tabOtaFirmware.Padding = new System.Windows.Forms.Padding(3);
            this.tabOtaFirmware.Size = new System.Drawing.Size(720, 539);
            this.tabOtaFirmware.TabIndex = 5;
            this.tabOtaFirmware.Text = "OTA";
            this.tabOtaFirmware.UseVisualStyleBackColor = true;
            //
            // otaFirmwareControl
            //
            this.otaFirmwareControl.Font = new System.Drawing.Font("Microsoft Sans Serif", 8.5F);
            this.otaFirmwareControl.Location = new System.Drawing.Point(0, 0);
            this.otaFirmwareControl.Margin = new System.Windows.Forms.Padding(7);
            this.otaFirmwareControl.Name = "otaFirmwareControl";
            this.otaFirmwareControl.Size = new System.Drawing.Size(720, 539);
            this.otaFirmwareControl.TabIndex = 14;
            this.otaFirmwareControl.FirmwareFolder = "AgOpenGPS-OTA";
            this.otaFirmwareControl.InfoText =
                "The original AgOpenGPS firmwares with only one thing added (source: FirmwareSource in this repository, GPL-3.0):\n" +
                "  - firmware update over Ethernet from AgIO (OTA) - only this first time over USB\n" +
                "Nothing else is changed: no raw GNSS, no receiver search. For those see the OTA & RawGNSS tab.";
            // 
            // tabUM982
            // 
            this.tabUM982.Controls.Add(this.um982Control);
            this.tabUM982.Location = new System.Drawing.Point(4, 41);
            this.tabUM982.Name = "tabUM982";
            this.tabUM982.Padding = new System.Windows.Forms.Padding(3);
            this.tabUM982.Size = new System.Drawing.Size(720, 539);
            this.tabUM982.TabIndex = 2;
            this.tabUM982.Text = "UM982";
            this.tabUM982.UseVisualStyleBackColor = true;
            // 
            // um982Control
            // 
            this.um982Control.Font = new System.Drawing.Font("Microsoft Sans Serif", 8.5F);
            this.um982Control.Location = new System.Drawing.Point(0, 0);
            this.um982Control.Margin = new System.Windows.Forms.Padding(7);
            this.um982Control.Name = "um982Control";
            this.um982Control.Size = new System.Drawing.Size(720, 539);
            this.um982Control.TabIndex = 12;
            // 
            // tabAgOpenGPS
            // 
            this.tabAgOpenGPS.Controls.Add(this.agOpenGpsControl);
            this.tabAgOpenGPS.Location = new System.Drawing.Point(4, 41);
            this.tabAgOpenGPS.Name = "tabAgOpenGPS";
            this.tabAgOpenGPS.Padding = new System.Windows.Forms.Padding(3);
            this.tabAgOpenGPS.Size = new System.Drawing.Size(720, 539);
            this.tabAgOpenGPS.TabIndex = 3;
            this.tabAgOpenGPS.Text = "AgOpenGPS";
            this.tabAgOpenGPS.UseVisualStyleBackColor = true;
            // 
            // agOpenGpsControl
            // 
            this.agOpenGpsControl.Font = new System.Drawing.Font("Microsoft Sans Serif", 8.5F);
            this.agOpenGpsControl.Location = new System.Drawing.Point(0, 0);
            this.agOpenGpsControl.Margin = new System.Windows.Forms.Padding(7);
            this.agOpenGpsControl.Name = "agOpenGpsControl";
            this.agOpenGpsControl.Size = new System.Drawing.Size(720, 539);
            this.agOpenGpsControl.TabIndex = 15;
            // 
            // btnHelp
            // 
            this.btnHelp.Font = new System.Drawing.Font("Microsoft Sans Serif", 18F, System.Drawing.FontStyle.Bold, System.Drawing.GraphicsUnit.Point, ((byte)(0)));
            this.btnHelp.ForeColor = System.Drawing.Color.Green;
            this.btnHelp.Location = new System.Drawing.Point(714, 2);
            this.btnHelp.Margin = new System.Windows.Forms.Padding(2);
            this.btnHelp.Name = "btnHelp";
            this.btnHelp.Size = new System.Drawing.Size(37, 41);
            this.btnHelp.TabIndex = 15;
            this.btnHelp.Text = "?";
            this.btnHelp.UseVisualStyleBackColor = true;
            this.btnHelp.Click += new System.EventHandler(this.btnHelp_Click);
            // 
            // frmMain
            // 
            this.AutoScaleDimensions = new System.Drawing.SizeF(6F, 13F);
            this.AutoScaleMode = System.Windows.Forms.AutoScaleMode.Font;
            this.ClientSize = new System.Drawing.Size(752, 608);
            this.Controls.Add(this.btnHelp);
            this.Controls.Add(this.tbPages);
            this.Icon = ((System.Drawing.Icon)(resources.GetObject("$this.Icon")));
            this.Margin = new System.Windows.Forms.Padding(2);
            this.Name = "frmMain";
            this.Text = "AOGConfig-O-Matic!";
            this.Load += new System.EventHandler(this.frmMain_Load);
            this.tbPages.ResumeLayout(false);
            this.tabGPS.ResumeLayout(false);
            this.tabTeensy.ResumeLayout(false);
            this.tabAogFirmware.ResumeLayout(false);
            this.tabOtaFirmware.ResumeLayout(false);
            this.tabUM982.ResumeLayout(false);
            this.tabAgOpenGPS.ResumeLayout(false);
            this.ResumeLayout(false);

        }

        #endregion
        private TabControl tbPages;
        private TabPage tabTeensy;
        private TabPage tabGPS;
        private Button btnHelp;
        private TabPage tabUM982;
        private TabPage tabAgOpenGPS;
        private Teensy.TeensyControl teensyControl;
        private TabPage tabAogFirmware;
        private Teensy.TeensyControl aogFirmwareControl;
        private TabPage tabOtaFirmware;
        private Teensy.TeensyControl otaFirmwareControl;
        private UM982.UM982Control um982Control;
        private UBlox.UBloxControl uBloxControl;
        private AgOpenGPS.AgOpenGpsControl agOpenGpsControl;
    }
}

