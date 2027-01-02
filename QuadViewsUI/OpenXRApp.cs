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
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Text;

namespace QuadViewsUI
{
    static class OpenXRApp
    {
        const string MappingName = "Local\\Quad-Views-Foveated-App";
        const int ExecutableNameSize = 256;

        // Must be kept in sync with ipc.h
        // Written by the API layer:
        // - uint32 processId (0 while not valid)
        // - char executableName[256] (ANSI)
        // - uint32 framesSubmitted
        // - uint64 cpuFrameTimeSumUs
        // - uint64 gpuFrameTimeSumUs
        // - uint32 cpuFrameTimeSamples
        // - uint32 gpuFrameTimeSamples
        // - uint32 areDefaultSettingsValid
        // - float defaultSettings (see FloatSettings)
        // - uint32 defaultSettings (see BoolSettings)
        // - uint32 isEyeTrackingActive
        // - uint32 isEyeGazeValid
        // - uint32 isQuadViewsRequested
        // - uint32 isViewsChangeRequested
        // - uint32 areViewsQueried
        // - uint32 viewConfiguration
        // - uint32 stereoView.width
        // - uint32 stereoView.height
        // - uint32 stereoView.maxWidth
        // - uint32 stereoView.maxHeight
        // - float stereoView.fov.angleLeft
        // - float stereoView.fov.angleRight
        // - float stereoView.fov.angleUp
        // - float stereoView.fov.angleDown
        // - float stereoView.focusCenter.x
        // - float stereoView.focusCenter.y (without the vertical offset)
        // Written by us:
        // - uint32 liveSettingsVersion
        // - float liveSettings.sharpenFocusView
        // - uint32 liveSettings.turboMode
        // - uint32 liveSettings.debugFocusView
        // - float liveSettings.verticalFixedOffset
        // - float liveSettings.verticalFocusOffset
        // - float liveSettings.peripheralMultiplier
        // - float liveSettings.focusMultiplier
        // - float liveSettings.horizontalFixedSection
        // - float liveSettings.verticalFixedSection
        // - float liveSettings.horizontalFocusSection
        // - float liveSettings.verticalFocusSection
        const long ProcessIdOffset = 0;
        const long ExecutableNameOffset = 4;
        const long FramesSubmittedOffset = ExecutableNameOffset + ExecutableNameSize;
        const long CpuFrameTimeSumOffset = FramesSubmittedOffset + 4;
        const long GpuFrameTimeSumOffset = CpuFrameTimeSumOffset + 8;
        const long CpuFrameTimeSamplesOffset = GpuFrameTimeSumOffset + 8;
        const long GpuFrameTimeSamplesOffset = CpuFrameTimeSamplesOffset + 4;
        const long DefaultSettingsValidOffset = GpuFrameTimeSamplesOffset + 4;
        const long DefaultSettingsOffset = DefaultSettingsValidOffset + 4;

        // The default settings in the order of the layout, by name in settings.cfg.
        static readonly string[] FloatSettings =
        {
            "peripheral_multiplier",
            "focus_multiplier",
            "horizontal_fixed_section",
            "vertical_fixed_section",
            "horizontal_focus_section",
            "vertical_focus_section",
            "vertical_fixed_offset",
            "vertical_focus_offset",
            "sharpen_focus_view",
        };
        static readonly string[] BoolSettings =
        {
            "turbo_mode",
            "unadvertise",
            "debug_focus_view",
        };

        static readonly long EyeTrackingActiveOffset = DefaultSettingsOffset + (FloatSettings.Length + BoolSettings.Length) * 4;
        static readonly long EyeGazeValidOffset = EyeTrackingActiveOffset + 4;
        static readonly long QuadViewsRequestedOffset = EyeGazeValidOffset + 4;
        static readonly long ViewsChangeRequestedOffset = QuadViewsRequestedOffset + 4;
        static readonly long ViewConfigurationOffset = ViewsChangeRequestedOffset + 8;
        static readonly long StereoViewOffset = ViewConfigurationOffset + 4;
        static readonly long LiveSettingsVersionOffset = StereoViewOffset + 10 * 4;
        static readonly long LiveSettingsOffset = LiveSettingsVersionOffset + 4;
        static readonly long Size = LiveSettingsOffset + 11 * 4;

        public enum ViewConfiguration : uint
        {
            Unknown = 0,
            Stereo,
            QuadViews,
        }

        public class Info
        {
            public uint ProcessId;
            public string ExecutableName;
            public PerformanceSnapshot Performance;

            // Null until the application looks for a headset.
            public Dictionary<string, double> DefaultSettings;
            public bool IsEyeTrackingActive;
            public bool IsEyeGazeValid;
            public bool IsQuadViewsRequested;
            public bool IsViewsChangeRequested;
            public ViewConfiguration ViewConfiguration;

            // Null until the view configuration is known.
            public StereoView StereoView;
        }

        // Returns the running OpenXR application, or null. The mapping is opened and closed on every call, so that it
        // goes away when the application exits.
        public static Info GetCurrent()
        {
            try
            {
                using (var mapping = MemoryMappedFile.OpenExisting(MappingName, MemoryMappedFileRights.Read))
                using (var view = mapping.CreateViewAccessor(0, Size, MemoryMappedFileAccess.Read))
                {
                    var processId = view.ReadUInt32(ProcessIdOffset);
                    if (processId == 0)
                    {
                        return null;
                    }

                    var name = new byte[ExecutableNameSize];
                    view.ReadArray(ExecutableNameOffset, name, 0, name.Length);
                    var length = Array.IndexOf(name, (byte)0);

                    // The mapping can outlive the application if another OpenXR application still holds it.
                    using (Process.GetProcessById((int)processId))
                    {
                    }

                    // The layer updates each sum before its sample count, so read the counts first.
                    var performance = new PerformanceSnapshot
                    {
                        ProcessId = processId,
                        FramesSubmitted = view.ReadUInt32(FramesSubmittedOffset),
                        CpuFrameTimeSamples = view.ReadUInt32(CpuFrameTimeSamplesOffset),
                        GpuFrameTimeSamples = view.ReadUInt32(GpuFrameTimeSamplesOffset),
                    };
                    performance.CpuFrameTimeSumMs = view.ReadUInt64(CpuFrameTimeSumOffset) / 1000.0;
                    performance.GpuFrameTimeSumMs = view.ReadUInt64(GpuFrameTimeSumOffset) / 1000.0;

                    return new Info
                    {
                        ProcessId = processId,
                        ExecutableName = Encoding.Default.GetString(name, 0, length >= 0 ? length : name.Length),
                        Performance = performance,
                        DefaultSettings = ReadDefaultSettings(view),
                        IsEyeTrackingActive = view.ReadUInt32(EyeTrackingActiveOffset) != 0,
                        IsEyeGazeValid = view.ReadUInt32(EyeGazeValidOffset) != 0,
                        IsQuadViewsRequested = view.ReadUInt32(QuadViewsRequestedOffset) != 0,
                        IsViewsChangeRequested = view.ReadUInt32(ViewsChangeRequestedOffset) != 0,
                        ViewConfiguration = (ViewConfiguration)view.ReadUInt32(ViewConfigurationOffset),
                        StereoView = ReadStereoView(view)
                    };
                }
            }
            catch (FileNotFoundException)
            {
                // No OpenXR application is running.
                return null;
            }
            catch (ArgumentException)
            {
                // The process that published is gone.
                return null;
            }
            catch (UnauthorizedAccessException)
            {
                // The application runs as another user.
                return null;
            }
        }

        public static bool SendLiveSettings(
            uint processId, double sharpenFocusView, bool turboMode, bool debugFocusView, double verticalFixedOffset, double verticalFocusOffset,
            double peripheralMultiplier, double focusMultiplier, double horizontalFixedSection, double verticalFixedSection,
            double horizontalFocusSection, double verticalFocusSection)
        {
            try
            {
                using (var mapping = MemoryMappedFile.OpenExisting(MappingName, MemoryMappedFileRights.ReadWrite))
                using (var view = mapping.CreateViewAccessor(0, Size, MemoryMappedFileAccess.ReadWrite))
                {
                    if (view.ReadUInt32(ProcessIdOffset) != processId)
                    {
                        return false;
                    }

                    view.Write(LiveSettingsOffset, (float)sharpenFocusView);
                    view.Write(LiveSettingsOffset + 4, turboMode ? 1u : 0u);
                    view.Write(LiveSettingsOffset + 8, debugFocusView ? 1u : 0u);
                    view.Write(LiveSettingsOffset + 12, (float)verticalFixedOffset);
                    view.Write(LiveSettingsOffset + 16, (float)verticalFocusOffset);
                    view.Write(LiveSettingsOffset + 20, (float)peripheralMultiplier);
                    view.Write(LiveSettingsOffset + 24, (float)focusMultiplier);
                    view.Write(LiveSettingsOffset + 28, (float)horizontalFixedSection);
                    view.Write(LiveSettingsOffset + 32, (float)verticalFixedSection);
                    view.Write(LiveSettingsOffset + 36, (float)horizontalFocusSection);
                    view.Write(LiveSettingsOffset + 40, (float)verticalFocusSection);

                    // The layer reads the settings when the version changes, and 0 means never written.
                    var version = unchecked(view.ReadUInt32(LiveSettingsVersionOffset) + 1);
                    view.Write(LiveSettingsVersionOffset, version != 0 ? version : 1u);
                    return true;
                }
            }
            catch (Exception exc) when (exc is FileNotFoundException || exc is UnauthorizedAccessException)
            {
                // The application is gone or not reachable due to user permissions.
                return false;
            }
        }

        static StereoView ReadStereoView(MemoryMappedViewAccessor view)
        {
            // The layer does not measure the views of applications that do not request quad views.
            if (view.ReadUInt32(ViewConfigurationOffset) == (uint)ViewConfiguration.Unknown || view.ReadUInt32(StereoViewOffset) == 0)
            {
                return null;
            }

            return new StereoView
            {
                Width = view.ReadUInt32(StereoViewOffset),
                Height = view.ReadUInt32(StereoViewOffset + 4),
                MaxWidth = view.ReadUInt32(StereoViewOffset + 8),
                MaxHeight = view.ReadUInt32(StereoViewOffset + 12),
                AngleLeft = view.ReadSingle(StereoViewOffset + 16),
                AngleRight = view.ReadSingle(StereoViewOffset + 20),
                AngleUp = view.ReadSingle(StereoViewOffset + 24),
                AngleDown = view.ReadSingle(StereoViewOffset + 28),
                FocusCenterX = view.ReadSingle(StereoViewOffset + 32),
                FocusCenterY = view.ReadSingle(StereoViewOffset + 36),
            };
        }

        static Dictionary<string, double> ReadDefaultSettings(MemoryMappedViewAccessor view)
        {
            if (view.ReadUInt32(DefaultSettingsValidOffset) == 0)
            {
                return null;
            }

            var settings = new Dictionary<string, double>();
            var offset = DefaultSettingsOffset;
            foreach (var name in FloatSettings)
            {
                settings[name] = view.ReadSingle(offset);
                offset += 4;
            }
            foreach (var name in BoolSettings)
            {
                settings[name] = view.ReadUInt32(offset);
                offset += 4;
            }
            return settings;
        }
    }
}
