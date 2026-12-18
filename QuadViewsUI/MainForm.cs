// MIT License
//
// Copyright(c) 2026 Matthieu Bucchianeri
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this softwareand associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Text;
using System.Windows.Forms;

namespace QuadViewsUI
{
    public partial class MainForm : Form
    {
        static readonly string LogPath = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            "Quad-Views-Foveated",
            "Quad-Views-Foveated.log");

        readonly PerformanceCounter Performance = new PerformanceCounter();

        // The size of the window while the log is shown.
        int ExpandedHeight;
        Size ExpandedMinimumSize;

        public MainForm()
        {
            InitializeComponent();
        }

        private void MainForm_Load(object sender, EventArgs e)
        {
            Text += " v" + Assembly.GetExecutingAssembly().GetName().Version.ToString(3);

            HideLog();
            RefreshAll();
            refreshTimer.Start();
        }

        private void refreshTimer_Tick(object sender, EventArgs e)
        {
            RefreshAll();
        }

        private void logToggle_Click(object sender, EventArgs e)
        {
            if (log.Visible)
            {
                HideLog();
            }
            else
            {
                ShowLog();
            }
        }

        void ShowLog()
        {
            logToggle.Text = "Hide Log";
            log.Visible = true;
            FormBorderStyle = FormBorderStyle.Sizable;
            MaximizeBox = true;
            MinimumSize = ExpandedMinimumSize;
            ClientSize = new Size(ClientSize.Width, ExpandedHeight);
            RefreshLog();
        }

        void HideLog()
        {
            WindowState = FormWindowState.Normal;
            ExpandedHeight = ClientSize.Height;
            ExpandedMinimumSize = MinimumSize;

            logToggle.Text = "Show Log";
            log.Visible = false;
            FormBorderStyle = FormBorderStyle.FixedSingle;
            MaximizeBox = false;
            MinimumSize = Size.Empty;
            ClientSize = new Size(ClientSize.Width, logToggle.Bottom + logToggle.Margin.Bottom + tableLayoutPanel.Padding.Bottom);
        }

        void RefreshAll()
        {
            var app = OpenXRApp.GetCurrent();
            RefreshApplication(app);
            RefreshPerformance(app);
            if (log.Visible)
            {
                RefreshLog();
            }
        }

        void RefreshApplication(OpenXRApp.Info app)
        {
            appLabel.Text = app != null
                ? "Current application: " + app.ExecutableName + " (" + app.ProcessId + ")"
                : "No OpenXR application is running";
        }

        void RefreshPerformance(OpenXRApp.Info app)
        {
            if (app == null)
            {
                Performance.Reset();
                performanceLabel.Text = "";
                return;
            }

            var averages = Performance.Update(app.Performance);
            if (!averages.FrameRate.HasValue)
            {
                performanceLabel.Text = "";
                return;
            }

            // Frame times are only available if the application rendered frames recently.
            var stats = new List<string> { averages.FrameRate.Value.ToString("0.0") + " FPS" };
            if (averages.GpuFrameTime.HasValue)
            {
                stats.Add(averages.GpuFrameTime.Value.ToString("0.0") + " ms GPU");
            }
            if (averages.CpuFrameTime.HasValue)
            {
                stats.Add(averages.CpuFrameTime.Value.ToString("0.0") + " ms CPU");
            }
            performanceLabel.Text = "Application performance: " + string.Join(", ", stats);
        }

        void RefreshLog()
        {
            string text;
            try
            {
                // The API layer keeps the file open for writing.
                using (var stream = new FileStream(LogPath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
                using (var reader = new StreamReader(stream, Encoding.UTF8))
                {
                    text = reader.ReadToEnd();
                }
            }
            catch (Exception exc) when (exc is FileNotFoundException || exc is DirectoryNotFoundException)
            {
                text = "No log file yet. It is created when an OpenXR application runs.";
            }
            catch (Exception exc) when (exc is IOException || exc is UnauthorizedAccessException)
            {
                text = "Failed to read the log file: " + exc.Message;
            }

            // Leave the selection and the scroll position alone unless there is something new to show.
            if (text != log.Text)
            {
                log.Text = text;
                log.SelectionStart = log.TextLength;
                log.ScrollToCaret();
            }
        }
    }
}
