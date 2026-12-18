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
            this.performanceLabel = new System.Windows.Forms.Label();
            this.logToggle = new System.Windows.Forms.Button();
            this.log = new System.Windows.Forms.TextBox();
            this.refreshTimer = new System.Windows.Forms.Timer(this.components);
            this.tableLayoutPanel.SuspendLayout();
            this.SuspendLayout();
            // 
            // tableLayoutPanel
            // 
            this.tableLayoutPanel.ColumnCount = 1;
            this.tableLayoutPanel.ColumnStyles.Add(new System.Windows.Forms.ColumnStyle(System.Windows.Forms.SizeType.Percent, 100F));
            this.tableLayoutPanel.Controls.Add(this.appLabel, 0, 0);
            this.tableLayoutPanel.Controls.Add(this.performanceLabel, 0, 1);
            this.tableLayoutPanel.Controls.Add(this.logToggle, 0, 2);
            this.tableLayoutPanel.Controls.Add(this.log, 0, 3);
            this.tableLayoutPanel.Dock = System.Windows.Forms.DockStyle.Fill;
            this.tableLayoutPanel.Location = new System.Drawing.Point(0, 0);
            this.tableLayoutPanel.Name = "tableLayoutPanel";
            this.tableLayoutPanel.Padding = new System.Windows.Forms.Padding(6);
            this.tableLayoutPanel.RowCount = 4;
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Absolute, 26F));
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Absolute, 26F));
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Absolute, 32F));
            this.tableLayoutPanel.RowStyles.Add(new System.Windows.Forms.RowStyle(System.Windows.Forms.SizeType.Percent, 100F));
            this.tableLayoutPanel.Size = new System.Drawing.Size(640, 400);
            this.tableLayoutPanel.TabIndex = 0;
            // 
            // appLabel
            // 
            this.appLabel.AutoEllipsis = true;
            this.appLabel.Dock = System.Windows.Forms.DockStyle.Fill;
            this.appLabel.Location = new System.Drawing.Point(9, 6);
            this.appLabel.Name = "appLabel";
            this.appLabel.Size = new System.Drawing.Size(622, 26);
            this.appLabel.TabIndex = 0;
            this.appLabel.Text = "No OpenXR application is running";
            this.appLabel.TextAlign = System.Drawing.ContentAlignment.MiddleLeft;
            this.appLabel.UseMnemonic = false;
            // 
            // performanceLabel
            // 
            this.performanceLabel.Dock = System.Windows.Forms.DockStyle.Fill;
            this.performanceLabel.Location = new System.Drawing.Point(9, 32);
            this.performanceLabel.Name = "performanceLabel";
            this.performanceLabel.Size = new System.Drawing.Size(622, 26);
            this.performanceLabel.TabIndex = 1;
            this.performanceLabel.TextAlign = System.Drawing.ContentAlignment.MiddleLeft;
            // 
            // logToggle
            // 
            this.logToggle.Location = new System.Drawing.Point(9, 61);
            this.logToggle.Name = "logToggle";
            this.logToggle.Size = new System.Drawing.Size(90, 26);
            this.logToggle.TabIndex = 2;
            this.logToggle.Text = "Show Log";
            this.logToggle.UseVisualStyleBackColor = true;
            this.logToggle.Click += new System.EventHandler(this.logToggle_Click);
            // 
            // log
            // 
            this.log.Dock = System.Windows.Forms.DockStyle.Fill;
            this.log.Location = new System.Drawing.Point(9, 93);
            this.log.Multiline = true;
            this.log.Name = "log";
            this.log.ReadOnly = true;
            this.log.ScrollBars = System.Windows.Forms.ScrollBars.Vertical;
            this.log.Size = new System.Drawing.Size(622, 298);
            this.log.TabIndex = 3;
            // 
            // refreshTimer
            // 
            this.refreshTimer.Interval = 1000;
            this.refreshTimer.Tick += new System.EventHandler(this.refreshTimer_Tick);
            // 
            // MainForm
            // 
            this.AutoScaleDimensions = new System.Drawing.SizeF(6F, 13F);
            this.AutoScaleMode = System.Windows.Forms.AutoScaleMode.Font;
            this.ClientSize = new System.Drawing.Size(640, 400);
            this.Controls.Add(this.tableLayoutPanel);
            this.MinimumSize = new System.Drawing.Size(400, 250);
            this.Name = "MainForm";
            this.Text = "Quad-Views-Foveated";
            this.Load += new System.EventHandler(this.MainForm_Load);
            this.tableLayoutPanel.ResumeLayout(false);
            this.tableLayoutPanel.PerformLayout();
            this.ResumeLayout(false);

        }

        #endregion

        private System.Windows.Forms.TableLayoutPanel tableLayoutPanel;
        private System.Windows.Forms.Label appLabel;
        private System.Windows.Forms.Label performanceLabel;
        private System.Windows.Forms.Button logToggle;
        private System.Windows.Forms.TextBox log;
        private System.Windows.Forms.Timer refreshTimer;
    }
}
