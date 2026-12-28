namespace QuadViewsUI
{
    partial class MainForm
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
            this.components = new System.ComponentModel.Container();
            this.tableLayoutPanel = new System.Windows.Forms.TableLayoutPanel();
            this.appLabel = new System.Windows.Forms.Label();
            this.statusLabel = new System.Windows.Forms.Label();
            this.performancePanel = new System.Windows.Forms.Panel();
            this.performanceLabel = new System.Windows.Forms.Label();
            this.recordToggle = new System.Windows.Forms.Button();
            this.settingsPanel = new System.Windows.Forms.Panel();
            this.unadvertise = new System.Windows.Forms.CheckBox();
            this.unityRenderer = new System.Windows.Forms.CheckBox();
            this.resolutionGroup = new System.Windows.Forms.GroupBox();
            this.peripheralMultiplier = new QuadViewsUI.SettingSlider();
            this.focusMultiplier = new QuadViewsUI.SettingSlider();
            this.eyeTrackingLabel = new System.Windows.Forms.Label();
            this.focusRegionWidth = new QuadViewsUI.SettingSlider();
            this.focusRegionHeight = new QuadViewsUI.SettingSlider();
            this.pixelCountLabel = new System.Windows.Forms.Label();
            this.renderingGroup = new System.Windows.Forms.GroupBox();
            this.sharpenFocusView = new QuadViewsUI.SettingSlider();
            this.focusOffset = new QuadViewsUI.SettingSlider();
            this.turboMode = new System.Windows.Forms.CheckBox();
            this.depthConvergence = new System.Windows.Forms.CheckBox();
            this.debugFocusView = new System.Windows.Forms.CheckBox();
            this.buttonPanel = new System.Windows.Forms.Panel();
            this.resetDefaults = new System.Windows.Forms.Button();
            this.settingsStatus = new System.Windows.Forms.Label();
            this.logToggle = new System.Windows.Forms.Button();
            this.updateButton = new System.Windows.Forms.Button();
            this.layerToggle = new System.Windows.Forms.Button();
            this.log = new System.Windows.Forms.TextBox();
            this.refreshTimer = new System.Windows.Forms.Timer(this.components);
            this.saveTimer = new System.Windows.Forms.Timer(this.components);
            this.tableLayoutPanel.SuspendLayout();
            this.performancePanel.SuspendLayout();
            this.settingsPanel.SuspendLayout();
            this.resolutionGroup.SuspendLayout();
            this.renderingGroup.SuspendLayout();
            this.buttonPanel.SuspendLayout();
            this.SuspendLayout();
            // 
            // tableLayoutPanel
            // 
            this.tableLayoutPanel.ColumnCount = 1;
            this.tableLayoutPanel.ColumnStyles.Add(new System.Windows.Forms.ColumnStyle(System.Windows.Forms.SizeType.Percent, 100F));
            this.tableLayoutPanel.Controls.Add(this.appLabel, 0, 0);
            this.tableLayoutPanel.Controls.Add(this.statusLabel, 0, 1);
            this.tableLayoutPanel.Controls.Add(this.performancePanel, 0, 2);
            this.tableLayoutPanel.Controls.Add(this.settingsPanel, 0, 3);
            this.tableLayoutPanel.Controls.Add(this.unityRenderer, 0, 4);
            this.tableLayoutPanel.Controls.Add(this.buttonPanel, 0, 5);
            this.tableLayoutPanel.Controls.Add(this.log, 0, 6);
            this.tableLayoutPanel.Dock = System.Windows.Forms.DockStyle.Fill;
            this.tableLayoutPanel.Location = new System.Drawing.Point(0, 0);
            this.tableLayoutPanel.Name = "tableLayoutPanel";
            this.tableLayoutPanel.Padding = new System.Windows.Forms.Padding(6);
            this.tableLayoutPanel.RowCount = 7;
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Absolute, 36F));
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Absolute, 22F));
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Absolute, 30F));
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Absolute, 378F));
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Absolute, 26F));
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Absolute, 32F));
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Percent, 100F));
            this.tableLayoutPanel.Size = new System.Drawing.Size(480, 738);
            this.tableLayoutPanel.TabIndex = 0;
            // 
            // appLabel
            // 
            this.appLabel.AutoEllipsis = true;
            this.appLabel.Dock = System.Windows.Forms.DockStyle.Fill;
            this.appLabel.Font = new System.Drawing.Font("Microsoft Sans Serif", 14F, System.Drawing.FontStyle.Bold);
            this.appLabel.Location = new System.Drawing.Point(9, 6);
            this.appLabel.Name = "appLabel";
            this.appLabel.Size = new System.Drawing.Size(462, 36);
            this.appLabel.TabIndex = 0;
            this.appLabel.Text = "No application running";
            this.appLabel.TextAlign = System.Drawing.ContentAlignment.MiddleLeft;
            this.appLabel.UseMnemonic = false;
            //
            // statusLabel
            //
            this.statusLabel.Dock = System.Windows.Forms.DockStyle.Fill;
            this.statusLabel.Location = new System.Drawing.Point(9, 42);
            this.statusLabel.Name = "statusLabel";
            this.statusLabel.Size = new System.Drawing.Size(462, 22);
            this.statusLabel.TabIndex = 1;
            this.statusLabel.TextAlign = System.Drawing.ContentAlignment.MiddleLeft;
            //
            // performancePanel
            //
            this.performancePanel.Controls.Add(this.performanceLabel);
            this.performancePanel.Controls.Add(this.recordToggle);
            this.performancePanel.Dock = System.Windows.Forms.DockStyle.Fill;
            this.performancePanel.Location = new System.Drawing.Point(6, 64);
            this.performancePanel.Margin = new System.Windows.Forms.Padding(0);
            this.performancePanel.Name = "performancePanel";
            this.performancePanel.Size = new System.Drawing.Size(468, 30);
            this.performancePanel.TabIndex = 2;
            //
            // recordToggle
            //
            this.recordToggle.Anchor = ((System.Windows.Forms.AnchorStyles)((System.Windows.Forms.AnchorStyles.Top | System.Windows.Forms.AnchorStyles.Right)));
            this.recordToggle.Enabled = false;
            this.recordToggle.Location = new System.Drawing.Point(339, 2);
            this.recordToggle.Name = "recordToggle";
            this.recordToggle.Size = new System.Drawing.Size(120, 26);
            this.recordToggle.TabIndex = 1;
            this.recordToggle.Text = "Record to CSV...";
            this.recordToggle.UseVisualStyleBackColor = true;
            this.recordToggle.Click += new System.EventHandler(this.recordToggle_Click);
            //
            // performanceLabel
            //
            this.performanceLabel.Anchor = ((System.Windows.Forms.AnchorStyles)(((System.Windows.Forms.AnchorStyles.Top | System.Windows.Forms.AnchorStyles.Left)
            | System.Windows.Forms.AnchorStyles.Right)));
            this.performanceLabel.Location = new System.Drawing.Point(3, 2);
            this.performanceLabel.Name = "performanceLabel";
            this.performanceLabel.Size = new System.Drawing.Size(330, 26);
            this.performanceLabel.TabIndex = 0;
            this.performanceLabel.TextAlign = System.Drawing.ContentAlignment.MiddleLeft;
            // 
            // settingsPanel
            // 
            this.settingsPanel.Controls.Add(this.unadvertise);
            this.settingsPanel.Controls.Add(this.resolutionGroup);
            this.settingsPanel.Controls.Add(this.renderingGroup);
            this.settingsPanel.Dock = System.Windows.Forms.DockStyle.Fill;
            this.settingsPanel.Enabled = false;
            this.settingsPanel.Location = new System.Drawing.Point(6, 94);
            this.settingsPanel.Margin = new System.Windows.Forms.Padding(0);
            this.settingsPanel.Name = "settingsPanel";
            this.settingsPanel.Size = new System.Drawing.Size(468, 378);
            this.settingsPanel.TabIndex = 3;
            // 
            // unadvertise
            // 
            this.unadvertise.AutoSize = true;
            this.unadvertise.Location = new System.Drawing.Point(6, 5);
            this.unadvertise.Name = "unadvertise";
            this.unadvertise.Size = new System.Drawing.Size(200, 17);
            this.unadvertise.TabIndex = 0;
            this.unadvertise.Text = "Disable quad views (requires restart)";
            this.unadvertise.UseVisualStyleBackColor = true;
            // 
            // resolutionGroup
            // 
            this.resolutionGroup.Anchor = (((System.Windows.Forms.AnchorStyles)(((System.Windows.Forms.AnchorStyles.Top | System.Windows.Forms.AnchorStyles.Left) 
            | System.Windows.Forms.AnchorStyles.Right))));
            this.resolutionGroup.Controls.Add(this.peripheralMultiplier);
            this.resolutionGroup.Controls.Add(this.focusMultiplier);
            this.resolutionGroup.Controls.Add(this.eyeTrackingLabel);
            this.resolutionGroup.Controls.Add(this.focusRegionWidth);
            this.resolutionGroup.Controls.Add(this.focusRegionHeight);
            this.resolutionGroup.Controls.Add(this.pixelCountLabel);
            this.resolutionGroup.Location = new System.Drawing.Point(3, 28);
            this.resolutionGroup.Name = "resolutionGroup";
            this.resolutionGroup.Size = new System.Drawing.Size(456, 184);
            this.resolutionGroup.TabIndex = 1;
            this.resolutionGroup.TabStop = false;
            this.resolutionGroup.Text = "Resolution (requires restart)";
            // 
            // peripheralMultiplier
            // 
            this.peripheralMultiplier.Anchor = (((System.Windows.Forms.AnchorStyles)(((System.Windows.Forms.AnchorStyles.Top | System.Windows.Forms.AnchorStyles.Left) 
            | System.Windows.Forms.AnchorStyles.Right))));
            this.peripheralMultiplier.Caption = "Peripheral resolution";
            this.peripheralMultiplier.Location = new System.Drawing.Point(6, 18);
            this.peripheralMultiplier.Maximum = 100;
            this.peripheralMultiplier.Minimum = 10;
            this.peripheralMultiplier.Name = "peripheralMultiplier";
            this.peripheralMultiplier.Size = new System.Drawing.Size(444, 28);
            this.peripheralMultiplier.TabIndex = 0;
            // 
            // focusMultiplier
            // 
            this.focusMultiplier.Anchor = (((System.Windows.Forms.AnchorStyles)(((System.Windows.Forms.AnchorStyles.Top | System.Windows.Forms.AnchorStyles.Left) 
            | System.Windows.Forms.AnchorStyles.Right))));
            this.focusMultiplier.Caption = "Focus resolution";
            this.focusMultiplier.Location = new System.Drawing.Point(6, 46);
            this.focusMultiplier.Maximum = 200;
            this.focusMultiplier.Minimum = 50;
            this.focusMultiplier.Name = "focusMultiplier";
            this.focusMultiplier.Size = new System.Drawing.Size(444, 28);
            this.focusMultiplier.TabIndex = 1;
            //
            // eyeTrackingLabel
            //
            this.eyeTrackingLabel.AutoSize = true;
            this.eyeTrackingLabel.Location = new System.Drawing.Point(9, 80);
            this.eyeTrackingLabel.Name = "eyeTrackingLabel";
            this.eyeTrackingLabel.Size = new System.Drawing.Size(250, 13);
            this.eyeTrackingLabel.TabIndex = 2;
            //
            // focusRegionWidth
            // 
            this.focusRegionWidth.Anchor = (((System.Windows.Forms.AnchorStyles)(((System.Windows.Forms.AnchorStyles.Top | System.Windows.Forms.AnchorStyles.Left) 
            | System.Windows.Forms.AnchorStyles.Right))));
            this.focusRegionWidth.Caption = "Focus region width";
            this.focusRegionWidth.Location = new System.Drawing.Point(6, 98);
            this.focusRegionWidth.Maximum = 90;
            this.focusRegionWidth.Minimum = 10;
            this.focusRegionWidth.Name = "focusRegionWidth";
            this.focusRegionWidth.Size = new System.Drawing.Size(444, 28);
            this.focusRegionWidth.TabIndex = 3;
            // 
            // focusRegionHeight
            // 
            this.focusRegionHeight.Anchor = (((System.Windows.Forms.AnchorStyles)(((System.Windows.Forms.AnchorStyles.Top | System.Windows.Forms.AnchorStyles.Left) 
            | System.Windows.Forms.AnchorStyles.Right))));
            this.focusRegionHeight.Caption = "Focus region height";
            this.focusRegionHeight.Location = new System.Drawing.Point(6, 126);
            this.focusRegionHeight.Maximum = 90;
            this.focusRegionHeight.Minimum = 10;
            this.focusRegionHeight.Name = "focusRegionHeight";
            this.focusRegionHeight.Size = new System.Drawing.Size(444, 28);
            this.focusRegionHeight.TabIndex = 4;
            // 
            // pixelCountLabel
            // 
            this.pixelCountLabel.AutoSize = true;
            this.pixelCountLabel.Location = new System.Drawing.Point(9, 160);
            this.pixelCountLabel.Name = "pixelCountLabel";
            this.pixelCountLabel.Size = new System.Drawing.Size(350, 13);
            this.pixelCountLabel.TabIndex = 5;
            // 
            // renderingGroup
            // 
            this.renderingGroup.Anchor = (((System.Windows.Forms.AnchorStyles)(((System.Windows.Forms.AnchorStyles.Top | System.Windows.Forms.AnchorStyles.Left) 
            | System.Windows.Forms.AnchorStyles.Right))));
            this.renderingGroup.Controls.Add(this.sharpenFocusView);
            this.renderingGroup.Controls.Add(this.focusOffset);
            this.renderingGroup.Controls.Add(this.turboMode);
            this.renderingGroup.Controls.Add(this.depthConvergence);
            this.renderingGroup.Controls.Add(this.debugFocusView);
            this.renderingGroup.Location = new System.Drawing.Point(3, 218);
            this.renderingGroup.Name = "renderingGroup";
            this.renderingGroup.Size = new System.Drawing.Size(456, 156);
            this.renderingGroup.TabIndex = 2;
            this.renderingGroup.TabStop = false;
            this.renderingGroup.Text = "Image and performance";
            // 
            // sharpenFocusView
            // 
            this.sharpenFocusView.Anchor = (((System.Windows.Forms.AnchorStyles)(((System.Windows.Forms.AnchorStyles.Top | System.Windows.Forms.AnchorStyles.Left) 
            | System.Windows.Forms.AnchorStyles.Right))));
            this.sharpenFocusView.Caption = "Sharpening (FidelityFX CAS)";
            this.sharpenFocusView.Location = new System.Drawing.Point(6, 18);
            this.sharpenFocusView.Maximum = 100;
            this.sharpenFocusView.Minimum = 0;
            this.sharpenFocusView.Name = "sharpenFocusView";
            this.sharpenFocusView.Size = new System.Drawing.Size(444, 28);
            this.sharpenFocusView.TabIndex = 0;
            // 
            // focusOffset
            // 
            this.focusOffset.Anchor = (((System.Windows.Forms.AnchorStyles)(((System.Windows.Forms.AnchorStyles.Top | System.Windows.Forms.AnchorStyles.Left) 
            | System.Windows.Forms.AnchorStyles.Right))));
            this.focusOffset.Caption = "Focus region vertical offset";
            this.focusOffset.Location = new System.Drawing.Point(6, 46);
            this.focusOffset.Maximum = 50;
            this.focusOffset.Minimum = -50;
            this.focusOffset.Name = "focusOffset";
            this.focusOffset.Size = new System.Drawing.Size(444, 28);
            this.focusOffset.TabIndex = 1;
            // 
            // turboMode
            // 
            this.turboMode.AutoSize = true;
            this.turboMode.Location = new System.Drawing.Point(12, 79);
            this.turboMode.Name = "turboMode";
            this.turboMode.Size = new System.Drawing.Size(200, 17);
            this.turboMode.TabIndex = 2;
            this.turboMode.Text = "Turbo mode (EXPERIMENTAL, may cause issues)";
            this.turboMode.UseVisualStyleBackColor = true;
            // 
            // depthConvergence
            // 
            this.depthConvergence.AutoSize = true;
            this.depthConvergence.Location = new System.Drawing.Point(12, 103);
            this.depthConvergence.Name = "depthConvergence";
            this.depthConvergence.Size = new System.Drawing.Size(290, 17);
            this.depthConvergence.TabIndex = 3;
            this.depthConvergence.Text = "Use game depth buffer for convergence (EXPERIMENTAL)";
            this.depthConvergence.UseVisualStyleBackColor = true;
            // 
            // debugFocusView
            // 
            this.debugFocusView.AutoSize = true;
            this.debugFocusView.Location = new System.Drawing.Point(12, 127);
            this.debugFocusView.Name = "debugFocusView";
            this.debugFocusView.Size = new System.Drawing.Size(200, 17);
            this.debugFocusView.TabIndex = 4;
            this.debugFocusView.Text = "Show focus region";
            this.debugFocusView.UseVisualStyleBackColor = true;
            //
            // unityRenderer
            //
            this.unityRenderer.AutoSize = true;
            this.unityRenderer.Location = new System.Drawing.Point(12, 477);
            this.unityRenderer.Margin = new System.Windows.Forms.Padding(6, 5, 3, 3);
            this.unityRenderer.Name = "unityRenderer";
            this.unityRenderer.Size = new System.Drawing.Size(330, 17);
            this.unityRenderer.TabIndex = 4;
            this.unityRenderer.Text = "Enable use of custom Unity Renderer (increases compatibility)";
            this.unityRenderer.UseVisualStyleBackColor = true;
            // 
            // buttonPanel
            // 
            this.buttonPanel.Controls.Add(this.resetDefaults);
            this.buttonPanel.Controls.Add(this.logToggle);
            this.buttonPanel.Controls.Add(this.updateButton);
            this.buttonPanel.Controls.Add(this.layerToggle);
            this.buttonPanel.Controls.Add(this.settingsStatus);
            this.buttonPanel.Dock = System.Windows.Forms.DockStyle.Fill;
            this.buttonPanel.Location = new System.Drawing.Point(6, 498);
            this.buttonPanel.Margin = new System.Windows.Forms.Padding(0);
            this.buttonPanel.Name = "buttonPanel";
            this.buttonPanel.Size = new System.Drawing.Size(468, 32);
            this.buttonPanel.TabIndex = 5;
            // 
            // resetDefaults
            // 
            this.resetDefaults.Enabled = false;
            this.resetDefaults.Location = new System.Drawing.Point(3, 3);
            this.resetDefaults.Name = "resetDefaults";
            this.resetDefaults.Size = new System.Drawing.Size(100, 26);
            this.resetDefaults.TabIndex = 0;
            this.resetDefaults.Text = "Reset Defaults";
            this.resetDefaults.UseVisualStyleBackColor = true;
            this.resetDefaults.Click += new System.EventHandler(this.resetDefaults_Click);
            // 
            // settingsStatus
            // 
            this.settingsStatus.Anchor = (((System.Windows.Forms.AnchorStyles)(((System.Windows.Forms.AnchorStyles.Top | System.Windows.Forms.AnchorStyles.Left) 
            | System.Windows.Forms.AnchorStyles.Right))));
            this.settingsStatus.AutoEllipsis = true;
            this.settingsStatus.ForeColor = System.Drawing.Color.Firebrick;
            this.settingsStatus.Location = new System.Drawing.Point(205, 3);
            this.settingsStatus.Name = "settingsStatus";
            this.settingsStatus.Size = new System.Drawing.Size(128, 26);
            this.settingsStatus.TabIndex = 2;
            this.settingsStatus.TextAlign = System.Drawing.ContentAlignment.MiddleLeft;
            this.settingsStatus.UseMnemonic = false;
            // 
            // logToggle
            // 
            this.logToggle.Location = new System.Drawing.Point(109, 3);
            this.logToggle.Name = "logToggle";
            this.logToggle.Size = new System.Drawing.Size(90, 26);
            this.logToggle.TabIndex = 1;
            this.logToggle.Text = "Show Log";
            this.logToggle.UseVisualStyleBackColor = true;
            this.logToggle.Click += new System.EventHandler(this.logToggle_Click);
            // 
            // updateButton
            // 
            this.updateButton.Font = new System.Drawing.Font("Microsoft Sans Serif", 8.25F, System.Drawing.FontStyle.Bold);
            this.updateButton.Location = new System.Drawing.Point(202, 3);
            this.updateButton.Name = "updateButton";
            this.updateButton.Size = new System.Drawing.Size(134, 26);
            this.updateButton.TabIndex = 2;
            this.updateButton.UseVisualStyleBackColor = true;
            this.updateButton.Visible = false;
            this.updateButton.Click += new System.EventHandler(this.updateButton_Click);
            // 
            // layerToggle
            // 
            this.layerToggle.Anchor = ((System.Windows.Forms.AnchorStyles)((System.Windows.Forms.AnchorStyles.Top | System.Windows.Forms.AnchorStyles.Right)));
            this.layerToggle.Location = new System.Drawing.Point(339, 3);
            this.layerToggle.Name = "layerToggle";
            this.layerToggle.Size = new System.Drawing.Size(120, 26);
            this.layerToggle.TabIndex = 3;
            this.layerToggle.Text = "Disable Layer";
            this.layerToggle.UseVisualStyleBackColor = true;
            this.layerToggle.Click += new System.EventHandler(this.layerToggle_Click);
            // 
            // log
            // 
            this.log.Dock = System.Windows.Forms.DockStyle.Fill;
            this.log.Location = new System.Drawing.Point(9, 533);
            this.log.Multiline = true;
            this.log.Name = "log";
            this.log.ReadOnly = true;
            this.log.ScrollBars = System.Windows.Forms.ScrollBars.Vertical;
            this.log.Size = new System.Drawing.Size(462, 196);
            this.log.TabIndex = 6;
            // 
            // refreshTimer
            // 
            this.refreshTimer.Interval = 1000;
            this.refreshTimer.Tick += new System.EventHandler(this.refreshTimer_Tick);
            // 
            // saveTimer
            //
            this.saveTimer.Interval = 300;
            this.saveTimer.Tick += new System.EventHandler(this.saveTimer_Tick);
            //
            // MainForm
            // 
            this.AutoScaleDimensions = new System.Drawing.SizeF(6F, 13F);
            this.AutoScaleMode = System.Windows.Forms.AutoScaleMode.Font;
            this.ClientSize = new System.Drawing.Size(480, 738);
            this.Controls.Add(this.tableLayoutPanel);
            this.Font = new System.Drawing.Font("Microsoft Sans Serif", 8.25F);
            this.MinimumSize = new System.Drawing.Size(440, 678);
            this.Name = "MainForm";
            this.Text = "Quad-Views-Foveated";
            this.FormClosing += new System.Windows.Forms.FormClosingEventHandler(this.MainForm_FormClosing);
            this.Load += new System.EventHandler(this.MainForm_Load);
            this.tableLayoutPanel.ResumeLayout(false);
            this.tableLayoutPanel.PerformLayout();
            this.performancePanel.ResumeLayout(false);
            this.settingsPanel.ResumeLayout(false);
            this.settingsPanel.PerformLayout();
            this.resolutionGroup.ResumeLayout(false);
            this.resolutionGroup.PerformLayout();
            this.renderingGroup.ResumeLayout(false);
            this.renderingGroup.PerformLayout();
            this.buttonPanel.ResumeLayout(false);
            this.ResumeLayout(false);

        }

        #endregion

        private System.Windows.Forms.TableLayoutPanel tableLayoutPanel;
        private System.Windows.Forms.Label appLabel;
        private System.Windows.Forms.Label statusLabel;
        private System.Windows.Forms.Panel performancePanel;
        private System.Windows.Forms.Label performanceLabel;
        private System.Windows.Forms.Button recordToggle;
        private System.Windows.Forms.Panel settingsPanel;
        private System.Windows.Forms.CheckBox unadvertise;
        private System.Windows.Forms.CheckBox unityRenderer;
        private System.Windows.Forms.GroupBox resolutionGroup;
        private QuadViewsUI.SettingSlider peripheralMultiplier;
        private QuadViewsUI.SettingSlider focusMultiplier;
        private System.Windows.Forms.Label eyeTrackingLabel;
        private QuadViewsUI.SettingSlider focusRegionWidth;
        private QuadViewsUI.SettingSlider focusRegionHeight;
        private System.Windows.Forms.Label pixelCountLabel;
        private System.Windows.Forms.GroupBox renderingGroup;
        private QuadViewsUI.SettingSlider sharpenFocusView;
        private QuadViewsUI.SettingSlider focusOffset;
        private System.Windows.Forms.CheckBox turboMode;
        private System.Windows.Forms.CheckBox depthConvergence;
        private System.Windows.Forms.CheckBox debugFocusView;
        private System.Windows.Forms.Panel buttonPanel;
        private System.Windows.Forms.Button resetDefaults;
        private System.Windows.Forms.Label settingsStatus;
        private System.Windows.Forms.Button logToggle;
        private System.Windows.Forms.Button updateButton;
        private System.Windows.Forms.Button layerToggle;
        private System.Windows.Forms.TextBox log;
        private System.Windows.Forms.Timer refreshTimer;
        private System.Windows.Forms.Timer saveTimer;
    }
}
