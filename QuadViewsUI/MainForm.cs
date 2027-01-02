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
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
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

        static readonly Version CurrentVersion = Assembly.GetExecutingAssembly().GetName().Version;

        readonly PerformanceCounter Performance = new PerformanceCounter();
        PerformanceRecorder Recorder;

        readonly Dictionary<string, SettingSlider> Sliders;
        readonly Dictionary<string, CheckBox> CheckBoxes;

        // The application that the settings are for: the last one that ran, to let the user edit them after it exits.
        string SettingsApp;
        Dictionary<string, double> DefaultSettings;
        bool IsEyeTrackingActive;
        bool IsEyeGazeValid;
        OpenXRApp.ViewConfiguration ViewConfiguration;
        StereoView StereoView;
        Dictionary<string, double> SavedSettings = new Dictionary<string, double>();

        // What we last sent to the running application (0 if SettingsApp is not running).
        uint RunningProcessId;
        (uint, double, bool, bool, double, double, double, double, double, double, double, double)? SentSettings;

        // The changes to write to the settings file. A null value removes the setting.
        readonly Dictionary<string, string> PendingSettings = new Dictionary<string, string>();

        // The changes that only last until the application exits, and that we do not write to the settings file.
        readonly Dictionary<string, double> SessionSettings = new Dictionary<string, double>();

        int ExpandedHeight;
        Size ExpandedMinimumSize;

        public MainForm()
        {
            InitializeComponent();
            Icon = new Icon(typeof(MainForm), "QuadViewsUI.ico");
            Translate(this);

            Sliders = new Dictionary<string, SettingSlider>
            {
                { "peripheral_multiplier", peripheralMultiplier },
                { "focus_multiplier", focusMultiplier },
                { "horizontal_focus_section", focusRegionWidth },
                { "vertical_focus_section", focusRegionHeight },
                { "sharpen_focus_view", sharpenFocusView },
                { "vertical_focus_offset", focusOffset },
            };
            CheckBoxes = new Dictionary<string, CheckBox>
            {
                { "unadvertise", unadvertise },
                { "turbo_mode", turboMode },
                { "debug_focus_view", debugFocusView },
            };

            unadvertise.CheckedChanged += (sender, e) => EnableSettings();
            unityRenderer.Click += (sender, e) => SaveGlobalSetting("unity_renderer", unityRenderer.Checked ? null : "0");
            settingsStatus.TextChanged += (sender, e) => ShowUpdateButton();

            foreach (var slider in Sliders)
            {
                slider.Value.ValueEdited += (sender, e) => EditSetting(
                    GetActiveName(slider.Key),
                    (slider.Value.Value / 100.0).ToString("0.##", CultureInfo.InvariantCulture),
                    slider.Value.Value == ToPercentage(DefaultSettings[GetActiveName(slider.Key)]));
            }
            foreach (var checkBox in CheckBoxes)
            {
                checkBox.Value.Click += (sender, e) =>
                {
                    var isSessionOnly = checkBox.Value == debugFocusView;
                    if (isSessionOnly)
                    {
                        SessionSettings[checkBox.Key] = checkBox.Value.Checked ? 1 : 0;
                    }
                    EditSetting(
                        checkBox.Key,
                        checkBox.Value.Checked ? "1" : "0",
                        isSessionOnly || checkBox.Value.Checked == (DefaultSettings[checkBox.Key] != 0));
                };
            }
        }

        static void Translate(Control control)
        {
            if (control is SettingSlider slider)
            {
                slider.Caption = Translations.Get(slider.Caption);
                return;
            }

            control.Text = Translations.Get(control.Text);
            foreach (Control child in control.Controls)
            {
                Translate(child);
            }
        }

        private void MainForm_Load(object sender, EventArgs e)
        {
            Text += " v" + CurrentVersion.ToString(3);

            HideLog();
            RefreshAll();
            refreshTimer.Start();
        }

        protected override void OnShown(EventArgs e)
        {
            base.OnShown(e);
            CheckUpdate();
            CheckLayer();
        }

        async void CheckUpdate()
        {
            var version = await UpdateCheck.GetNewerVersionAsync(CurrentVersion);
            if (version != null)
            {
                updateButton.Text = Translations.Format("Update to {0}", version);
                ShowUpdateButton();
            }
        }

        void ShowUpdateButton()
        {
            // The errors are shown in the same place.
            updateButton.Visible = updateButton.Text != "" && settingsStatus.Text == "";
        }

        private void updateButton_Click(object sender, EventArgs e)
        {
            Process.Start(UpdateCheck.LatestReleaseUrl);
        }

        void CheckLayer()
        {
            var status = OpenXRLayer.GetStatus();
            ShowLayerStatus(status);
            if (status == OpenXRLayer.Status.Enabled)
            {
                return;
            }

            var message = status == OpenXRLayer.Status.Disabled
                ? "The OpenXR API layer is disabled. Applications cannot use quad views."
                : "The OpenXR API layer is not registered. Applications cannot use quad views.";
            if (MessageBox.Show(
                this,
                Translations.Get(message) + "\n\n" + Translations.Get("Enable it now?"),
                Text,
                MessageBoxButtons.YesNo,
                MessageBoxIcon.Warning) == DialogResult.Yes)
            {
                SetLayerEnabled(true);
            }
        }

        private void layerToggle_Click(object sender, EventArgs e)
        {
            var enable = OpenXRLayer.GetStatus() != OpenXRLayer.Status.Enabled;
            if (enable || MessageBox.Show(
                this,
                Translations.Get("No application will use the OpenXR API layer until you enable it again.") + "\n\n" + Translations.Get("Disable it now?"),
                Text,
                MessageBoxButtons.YesNo,
                MessageBoxIcon.Warning) == DialogResult.Yes)
            {
                SetLayerEnabled(enable);
            }
        }

        void SetLayerEnabled(bool enable)
        {
            if (!OpenXRLayer.SetEnabledElevated(enable))
            {
                MessageBox.Show(
                    this,
                    Translations.Get(enable ? "The OpenXR API layer was not enabled." : "The OpenXR API layer was not disabled."),
                    Text,
                    MessageBoxButtons.OK,
                    MessageBoxIcon.Error);
            }
            ShowLayerStatus(OpenXRLayer.GetStatus());
        }

        void ShowLayerStatus(OpenXRLayer.Status status)
        {
            layerToggle.Text = Translations.Get(status == OpenXRLayer.Status.Enabled ? "Disable Layer" : "Enable Layer");
        }

        private void MainForm_FormClosing(object sender, FormClosingEventArgs e)
        {
            if (!SaveSettings() && e.CloseReason == CloseReason.UserClosing)
            {
                e.Cancel = MessageBox.Show(
                    this,
                    settingsStatus.Text + "\n\n" + Translations.Get("Close without saving?"),
                    Text,
                    MessageBoxButtons.YesNo,
                    MessageBoxIcon.Warning) != DialogResult.Yes;
            }
        }

        private void refreshTimer_Tick(object sender, EventArgs e)
        {
            RefreshAll();
        }

        private void saveTimer_Tick(object sender, EventArgs e)
        {
            SaveSettings();
        }

        private void resetDefaults_Click(object sender, EventArgs e)
        {
            SessionSettings.Clear();
            foreach (var name in DefaultSettings.Keys)
            {
                PendingSettings[name] = null;
            }
            SaveSettings();
            ShowSettings();
        }

        private void recordToggle_Click(object sender, EventArgs e)
        {
            if (Recorder != null)
            {
                StopRecording();
                return;
            }

            var app = OpenXRApp.GetCurrent();
            if (app == null)
            {
                return;
            }

            using (var dialog = new SaveFileDialog
            {
                DefaultExt = "csv",
                FileName = Path.GetFileNameWithoutExtension(app.ExecutableName) + DateTime.Now.ToString(" yyyy-MM-dd HH-mm-ss", CultureInfo.InvariantCulture),
                Filter = "CSV (*.csv)|*.csv",
            })
            {
                if (dialog.ShowDialog(this) != DialogResult.OK)
                {
                    return;
                }

                // The application can exit while the dialog is open.
                var current = OpenXRApp.GetCurrent();
                if (current?.ProcessId != app.ProcessId)
                {
                    return;
                }

                try
                {
                    Recorder = new PerformanceRecorder(dialog.FileName, current.Performance);
                    recordToggle.Text = Translations.Get("Stop");

                    // The first line must cover a full interval.
                    refreshTimer.Stop();
                    refreshTimer.Start();
                }
                catch (Exception exc) when (exc is IOException || exc is UnauthorizedAccessException)
                {
                    ShowRecordingError(exc);
                }
            }
        }

        void RefreshRecording(OpenXRApp.Info app)
        {
            recordToggle.Enabled = app != null;
            if (Recorder == null)
            {
                return;
            }

            if (app?.ProcessId != Recorder.ProcessId)
            {
                StopRecording();
                return;
            }

            try
            {
                Recorder.Update(app.Performance);
            }
            catch (IOException exc)
            {
                StopRecording();
                ShowRecordingError(exc);
            }
        }

        void StopRecording()
        {
            Recorder.Dispose();
            Recorder = null;
            recordToggle.Text = Translations.Get("Record to CSV...");
        }

        void ShowRecordingError(Exception exc)
        {
            MessageBox.Show(
                this,
                Translations.Format("Failed to write the CSV file: {0}", exc.Message),
                Text,
                MessageBoxButtons.OK,
                MessageBoxIcon.Error);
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
            logToggle.Text = Translations.Get("Hide Log");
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

            logToggle.Text = Translations.Get("Show Log");
            log.Visible = false;
            FormBorderStyle = FormBorderStyle.FixedSingle;
            MaximizeBox = false;
            MinimumSize = Size.Empty;
            ClientSize = new Size(ClientSize.Width, buttonPanel.Bottom + tableLayoutPanel.Padding.Bottom);
        }

        void RefreshAll()
        {
            var app = OpenXRApp.GetCurrent();
            RefreshPerformance(app);
            RefreshSettings(app);
            RefreshGlobalSettings();
            RefreshApplication(app);
            if (log.Visible)
            {
                RefreshLog();
            }
            RefreshRecording(app);
        }

        void RefreshApplication(OpenXRApp.Info app)
        {
            if (app == null && SettingsApp == null)
            {
                appLabel.Text = Translations.Get("No application running");
                statusLabel.Text = Translations.Get("Start an OpenXR application to edit its settings.");
                return;
            }

            appLabel.Text = app?.ExecutableName ?? SettingsApp;
            statusLabel.Text = app != null ? GetStatus(app) : Translations.Get("The application is no longer running.");
            settingsPanel.Enabled = resetDefaults.Enabled = appLabel.Text == SettingsApp;
        }

        static string GetStatus(OpenXRApp.Info app)
        {
            if (!app.IsQuadViewsRequested)
            {
                return Translations.Get("The application has not requested quad views.");
            }

            switch (app.ViewConfiguration)
            {
                case OpenXRApp.ViewConfiguration.QuadViews:
                    return Translations.Get("The application is using quad views.");
                case OpenXRApp.ViewConfiguration.Stereo:
                    return Translations.Get("The application is using stereo instead of quad views.");
                default:
                    return Translations.Get("The application is starting.");
            }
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
            var stats = new List<string> { Translations.Format("{0:0.0} FPS", averages.FrameRate.Value) };
            if (averages.GpuFrameTime.HasValue)
            {
                stats.Add(Translations.Format("{0:0.0} ms GPU", averages.GpuFrameTime.Value));
            }
            if (averages.CpuFrameTime.HasValue)
            {
                stats.Add(Translations.Format("{0:0.0} ms CPU", averages.CpuFrameTime.Value));
            }
            performanceLabel.Text = string.Join(", ", stats);
        }

        void RefreshSettings(OpenXRApp.Info app)
        {
            // This also retries after an error.
            if (!SaveSettings())
            {
                return;
            }

            if (app?.DefaultSettings != null)
            {
                // Keep what we know from the last time that the application ran until it starts a session.
                if (app.ViewConfiguration != OpenXRApp.ViewConfiguration.Unknown || app.ExecutableName != SettingsApp)
                {
                    ViewConfiguration = app.ViewConfiguration;
                    StereoView = app.StereoView;
                }
                SettingsApp = app.ExecutableName;
                DefaultSettings = app.DefaultSettings;
                IsEyeTrackingActive = app.IsEyeTrackingActive;
                IsEyeGazeValid = app.IsEyeGazeValid;
                unadvertise.Enabled = app.IsQuadViewsRequested;
            }
            var processId = app?.DefaultSettings != null ? app.ProcessId : 0;
            if (processId != RunningProcessId)
            {
                SessionSettings.Clear();
                RunningProcessId = processId;
            }
            debugFocusView.Enabled = RunningProcessId != 0;
            // The resolution applies live when the application handles XR_EXT_view_configuration_views_change.
            var resolutionText = Translations.Get(
                RunningProcessId != 0 && app.IsViewsChangeRequested ? "Resolution" : "Resolution (requires restart)");
            if (resolutionGroup.Text != resolutionText)
            {
                resolutionGroup.Text = resolutionText;
            }
            if (SettingsApp == null)
            {
                return;
            }

            // The user can also edit the file by hand.
            try
            {
                SavedSettings = SettingsFile.Read(SettingsApp);
                settingsStatus.Text = "";
            }
            catch (Exception exc) when (exc is IOException || exc is UnauthorizedAccessException)
            {
                SavedSettings.Clear();
                settingsStatus.Text = Translations.Format("Failed to read the settings: {0}", exc.Message);
            }

            ShowSettings();
        }

        void EnableSettings()
        {
            resolutionGroup.Enabled = renderingGroup.Enabled =
                !unadvertise.Checked && ViewConfiguration != OpenXRApp.ViewConfiguration.Stereo;
            // Quad views can always be disabled or enabled again, since that can be the reason why the application uses stereo.
        }

        string GetActiveName(string name)
        {
            // The layer has separate settings for the size of the focus region with and without eye tracking. We show the ones
            // that the application currently uses.
            return IsEyeTrackingActive && IsEyeGazeValid ? name : name.Replace("_focus_section", "_fixed_section").Replace("_focus_offset", "_fixed_offset");
        }

        void ShowSettings()
        {
            eyeTrackingLabel.Text = Translations.Get(!IsEyeTrackingActive ? "Eye tracking is not in use."
                : IsEyeGazeValid ? "Eye tracking is in use."
                : "Eye tracking is supported but has no data. Try wearing the headset.");
            var isFixed = !IsEyeTrackingActive || !IsEyeGazeValid;
            focusRegionWidth.Caption = Translations.Get(isFixed ? "Focus region width (Fixed)" : "Focus region width");
            focusRegionHeight.Caption = Translations.Get(isFixed ? "Focus region height (Fixed)" : "Focus region height");
            foreach (var slider in Sliders)
            {
                slider.Value.Value = ToPercentage(GetSetting(GetActiveName(slider.Key)));
            }
            foreach (var checkBox in CheckBoxes)
            {
                checkBox.Value.Checked = GetSetting(checkBox.Key) != 0;
            }
            EnableSettings();
            ShowDetails();
            SendLiveSettings();
        }

        void ShowDetails()
        {
            if (StereoView == null)
            {
                foreach (var slider in Sliders.Values)
                {
                    slider.Details = "";
                }
                pixelCountLabel.Text = "";
                return;
            }

            var horizontalSection = GetSetting(GetActiveName("horizontal_focus_section"));
            var verticalSection = GetSetting(GetActiveName("vertical_focus_section"));
            var verticalOffset = GetSetting(GetActiveName("vertical_focus_offset"));
            var peripheral = StereoView.GetPeripheralResolution(GetSetting("peripheral_multiplier"));
            var focus = StereoView.GetFocusResolution(GetSetting("focus_multiplier"), horizontalSection, verticalSection);
            peripheralMultiplier.Details = peripheral.Width + "x" + peripheral.Height;
            focusMultiplier.Details = focus.Width + "x" + focus.Height;
            focusRegionWidth.Details = StereoView.GetHorizontalFocusFov(horizontalSection).ToString("0.0") + "\u00b0";
            focusRegionHeight.Details = StereoView.GetVerticalFocusFov(verticalSection, verticalOffset).ToString("0.0") + "\u00b0";
            focusOffset.Details = StereoView.GetVerticalOffsetAngle(verticalOffset).ToString("0.0") + "\u00b0";

            // For both eyes.
            var stereoPixels = 2.0 * StereoView.Width * StereoView.Height;
            var quadViewsPixels = 2.0 * (peripheral.Width * peripheral.Height + focus.Width * focus.Height);
            var savings = 100 * (1 - quadViewsPixels / stereoPixels);
            pixelCountLabel.Text = Translations.Format(
                savings >= 0 ? "{0:0.0}% fewer pixels than stereo." : "{0:0.0}% more pixels than stereo.",
                Math.Abs(savings));
        }

        void SendLiveSettings()
        {
            var settings = (
                RunningProcessId,
                GetSetting("sharpen_focus_view"),
                GetSetting("turbo_mode") != 0,
                GetSetting("debug_focus_view") != 0,
                GetSetting("vertical_fixed_offset"),
                GetSetting("vertical_focus_offset"),
                GetSetting("peripheral_multiplier"),
                GetSetting("focus_multiplier"),
                GetSetting("horizontal_fixed_section"),
                GetSetting("vertical_fixed_section"),
                GetSetting("horizontal_focus_section"),
                GetSetting("vertical_focus_section"));
            if (RunningProcessId != 0 && !settings.Equals(SentSettings) &&
                OpenXRApp.SendLiveSettings(
                    settings.Item1, settings.Item2, settings.Item3, settings.Item4, settings.Item5, settings.Item6,
                    settings.Item7, settings.Item8, settings.Item9, settings.Item10, settings.Item11, settings.Item12))
            {
                SentSettings = settings;
            }
        }

        double GetSetting(string name)
        {
            if (SessionSettings.TryGetValue(name, out var session))
            {
                return session;
            }
            if (PendingSettings.TryGetValue(name, out var pending))
            {
                return pending != null ? double.Parse(pending, CultureInfo.InvariantCulture) : DefaultSettings[name];
            }
            return SavedSettings.TryGetValue(name, out var saved) ? saved : DefaultSettings[name];
        }

        void EditSetting(string name, string value, bool isDefault)
        {
            // Settings with their default value are not written, to follow the defaults for the headset.
            PendingSettings[name] = isDefault ? null : value;
            ShowDetails();
            SendLiveSettings();

            // Do not write the file for every step while a slider moves.
            saveTimer.Stop();
            saveTimer.Start();
        }

        bool SaveSettings()
        {
            saveTimer.Stop();
            if (PendingSettings.Count == 0)
            {
                return true;
            }

            try
            {
                SettingsFile.Update(SettingsApp, PendingSettings);
                SavedSettings = SettingsFile.Read(SettingsApp);
            }
            catch (Exception exc) when (exc is IOException || exc is UnauthorizedAccessException)
            {
                settingsStatus.Text = Translations.Format("Failed to save the settings: {0}", exc.Message);
                return false;
            }

            PendingSettings.Clear();
            settingsStatus.Text = "";
            return true;
        }

        void RefreshGlobalSettings()
        {
            try
            {
                // On by default.
                unityRenderer.Checked = !SettingsFile.Read(null).TryGetValue("unity_renderer", out var value) || value != 0;
            }
            catch (Exception exc) when (exc is IOException || exc is UnauthorizedAccessException)
            {
            }
        }

        void SaveGlobalSetting(string name, string value)
        {
            try
            {
                SettingsFile.Update(null, new Dictionary<string, string> { { name, value } });
            }
            catch (Exception exc) when (exc is IOException || exc is UnauthorizedAccessException)
            {
                settingsStatus.Text = Translations.Format("Failed to save the settings: {0}", exc.Message);
            }
            RefreshGlobalSettings();
        }

        static int ToPercentage(double value)
        {
            return (int)Math.Round(value * 100);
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
                text = Translations.Get("No log file yet. It is created when an OpenXR application runs.");
            }
            catch (Exception exc) when (exc is IOException || exc is UnauthorizedAccessException)
            {
                text = Translations.Format("Failed to read the log file: {0}", exc.Message);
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
