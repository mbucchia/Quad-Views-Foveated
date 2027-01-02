// MIT License
//
// Copyright(c) 2022-2026 Matthieu Bucchianeri
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this softwareand associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright noticeand this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#pragma once

// Client API to let an application that ships the embedded flavor of the Quad-Views-Foveated API layer change the
// layer's settings. This requires enable_ipc=1 in settings-quadviews.cfg, next to the layer's DLL.
//
// The settings can be changed:
// - Once, after xrGetSystem() and before the first xrEnumerateViewConfigurationViews() or xrLocateViews().
// - At any time, if the application enables XR_EXT_view_configuration_views_change and recreates its swapchains upon
//   XrEventDataViewConfigurationViewsChangedEXT.
// Settings that do not affect the resolution (offsets, sharpening, debug) can be changed at any time.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <openxr/openxr.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace quad_views_foveated {

    // A developer may ignore the internals of this `ipc` namespace and just use the `Client` class below.
    namespace ipc {

        constexpr wchar_t EmbeddedApplicationInfoMappingName[] = L"Local\\Quad-Views-Foveated-Embedded-App";
        constexpr uint32_t ExecutableNameSize = 256;

        enum class ViewConfiguration : uint32_t {
            Unknown = 0,
            Stereo,
            QuadViews,
        };

        // The values the layer uses before any change. Only the layer knows what sections of its configuration files
        // apply at runtime, for example the sections based on systemName.
        struct DefaultSettings {
            float peripheralMultiplier;
            float focusMultiplier;
            float horizontalFixedSection;
            float verticalFixedSection;
            float horizontalFocusSection;
            float verticalFocusSection;
            float verticalFixedOffset;
            float verticalFocusOffset;
            float sharpenFocusView;
            uint32_t turboMode;
            uint32_t unadvertise;
            uint32_t debugFocusView;
        };

        // The settings that can change while the application runs.
        struct LiveSettings {
            float sharpenFocusView;
            uint32_t turboMode;
            uint32_t debugFocusView;
            float verticalFixedOffset;
            float verticalFocusOffset;
            float peripheralMultiplier;
            float focusMultiplier;
            float horizontalFixedSection;
            float verticalFixedSection;
            float horizontalFocusSection;
            float verticalFocusSection;
        };

        // What the runtime recommends for stereo, for the left eye.
        struct StereoView {
            uint32_t width;
            uint32_t height;
            uint32_t maxWidth;
            uint32_t maxHeight;
            XrFovf fov;
            // Without the vertical offset, which can change while the application runs.
            XrVector2f focusCenter;
        };

        struct ApplicationInfo {
            uint32_t processId; // Written last, 0 while not valid.

            // Not the name from XrApplicationInfo, which some applications do not set properly.
            char executableName[ExecutableNameSize];

            // Cumulative statistics: averages come from the difference between two reads. Each sum is updated before
            // its sample count, and the 64-bit sums are naturally aligned for atomic access.
            uint32_t framesSubmitted;
            uint64_t cpuFrameTimeSumUs;
            uint64_t gpuFrameTimeSumUs;
            uint32_t cpuFrameTimeSamples;
            uint32_t gpuFrameTimeSamples;

            uint32_t areDefaultSettingsValid;
            DefaultSettings defaultSettings;
            uint32_t isEyeTrackingActive;
            // Set while the eye tracker gave a valid gaze in the last 120 seconds.
            uint32_t isEyeGazeValid;
            uint32_t isQuadViewsRequested;
            uint32_t isViewsChangeRequested;
            // Set upon the first xrEnumerateViewConfigurationViews() or xrLocateViews().
            uint32_t areViewsQueried;
            ViewConfiguration viewConfiguration;
            StereoView stereoView;

            // Written by the settings UI.
            uint32_t liveSettingsVersion;
            LiveSettings liveSettings;
        };
        static_assert(offsetof(ApplicationInfo, cpuFrameTimeSumUs) == 8 + ExecutableNameSize);
        static_assert(offsetof(ApplicationInfo, defaultSettings) == 8 + ExecutableNameSize + 28);
        static_assert(offsetof(ApplicationInfo, liveSettings) == offsetof(ApplicationInfo, defaultSettings) + 116);
        static_assert(sizeof(LiveSettings) == 44);

    } // namespace ipc

    struct Settings {
        // Pixel density of the peripheral and focus views, relative to what the runtime recommends for stereo (at
        // least 0.1).
        float peripheralMultiplier;
        float focusMultiplier;

        // Size of the focus region, relative to the field of view (0.1 to 0.9), without and with eye tracking.
        float horizontalFixedSection;
        float verticalFixedSection;
        float horizontalFocusSection;
        float verticalFocusSection;

        // Vertical position of the focus region (-0.5 to 0.5), without and with eye tracking.
        float verticalFixedOffset;
        float verticalFocusOffset;

        // Sharpening of the focus region (0 to 1).
        float sharpenFocusView;

        // Tint the focus region, to see it.
        bool debugFocusView;
    };

    // What the settings result in, for the left eye (the right eye mirrors it).
    struct Details {
        uint32_t peripheralWidth;
        uint32_t peripheralHeight;
        uint32_t focusWidth;
        uint32_t focusHeight;

        // In degrees.
        float horizontalFocusFov;
        float verticalFocusFov;

        // Portion of the pixels that stereo would render, saved with quad views (negative when quad views render more).
        float savedPixels;
    };

    enum class EyeTracking {
        // Not supported, or the application does not use foveated rendering.
        NotInUse,
        // Supported, but no valid gaze in the last 120 seconds, for example while the headset is not worn.
        NoData,
        InUse,
    };

    class Client {
      public:
        Client() = default;
        Client(const Client&) = delete;
        Client& operator=(const Client&) = delete;

        ~Client() {
            disconnect();
        }

        // Returns false until the layer publishes its settings during xrGetSystem().
        bool connect() {
            if (m_info) {
                return true;
            }

            m_mapping =
                OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, ipc::EmbeddedApplicationInfoMappingName);
            if (m_mapping) {
                m_info = static_cast<ipc::ApplicationInfo*>(
                    MapViewOfFile(m_mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(ipc::ApplicationInfo)));
            }

            // The mapping may belong to another application.
            if (!m_info || Load(m_info->processId) != GetCurrentProcessId() || !Load(m_info->areDefaultSettingsValid)) {
                disconnect();
                return false;
            }
            return true;
        }

        void disconnect() {
            if (m_info) {
                UnmapViewOfFile(m_info);
                m_info = nullptr;
            }
            if (m_mapping) {
                CloseHandle(m_mapping);
                m_mapping = nullptr;
            }
        }

        // The settings in use, or that will be in use.
        // Returns false until the layer publishes its settings during xrGetSystem().
        bool getSettings(Settings& settings) {
            if (!connect()) {
                return false;
            }

            const ipc::LiveSettings current = getLiveSettings();
            settings.peripheralMultiplier = current.peripheralMultiplier;
            settings.focusMultiplier = current.focusMultiplier;
            settings.horizontalFixedSection = current.horizontalFixedSection;
            settings.verticalFixedSection = current.verticalFixedSection;
            settings.horizontalFocusSection = current.horizontalFocusSection;
            settings.verticalFocusSection = current.verticalFocusSection;
            settings.verticalFixedOffset = current.verticalFixedOffset;
            settings.verticalFocusOffset = current.verticalFocusOffset;
            settings.sharpenFocusView = current.sharpenFocusView;
            settings.debugFocusView = current.debugFocusView;
            return true;
        }

        // Returns false if the layer is not available, or if the resolution can no longer change.
        bool setSettings(const Settings& settings) {
            if (!connect()) {
                return false;
            }

            ipc::LiveSettings live = getLiveSettings();
            const bool isResolutionChanged = settings.peripheralMultiplier != live.peripheralMultiplier ||
                                             settings.focusMultiplier != live.focusMultiplier ||
                                             settings.horizontalFixedSection != live.horizontalFixedSection ||
                                             settings.verticalFixedSection != live.verticalFixedSection ||
                                             settings.horizontalFocusSection != live.horizontalFocusSection ||
                                             settings.verticalFocusSection != live.verticalFocusSection;
            if (isResolutionChanged && Load(m_info->areViewsQueried) && !Load(m_info->isViewsChangeRequested)) {
                return false;
            }

            live.peripheralMultiplier = settings.peripheralMultiplier;
            live.focusMultiplier = settings.focusMultiplier;
            live.horizontalFixedSection = settings.horizontalFixedSection;
            live.verticalFixedSection = settings.verticalFixedSection;
            live.horizontalFocusSection = settings.horizontalFocusSection;
            live.verticalFocusSection = settings.verticalFocusSection;
            live.verticalFixedOffset = settings.verticalFixedOffset;
            live.verticalFocusOffset = settings.verticalFocusOffset;
            live.sharpenFocusView = settings.sharpenFocusView;
            live.debugFocusView = settings.debugFocusView;
            m_info->liveSettings = live;

            // The layer reads the settings when the version changes, and 0 means never written.
            if (InterlockedIncrement(reinterpret_cast<volatile LONG*>(&m_info->liveSettingsVersion)) == 0) {
                InterlockedIncrement(reinterpret_cast<volatile LONG*>(&m_info->liveSettingsVersion));
            }
            return true;
        }

        // Uses the size of the focus region with or without eye tracking, whichever is in use. Returns false until the
        // application begins its session.
        bool getDetails(const Settings& settings, Details& details) {
            if (!connect() || static_cast<ipc::ViewConfiguration>(Load(reinterpret_cast<const uint32_t&>(
                                  m_info->viewConfiguration))) == ipc::ViewConfiguration::Unknown) {
                return false;
            }

            const ipc::StereoView stereo = m_info->stereoView;
            const bool isEyeTrackingActive = Load(m_info->isEyeTrackingActive) && Load(m_info->isEyeGazeValid);
            const float horizontalSection =
                ClampSection(isEyeTrackingActive ? settings.horizontalFocusSection : settings.horizontalFixedSection);
            const float verticalSection =
                ClampSection(isEyeTrackingActive ? settings.verticalFocusSection : settings.verticalFixedSection);
            const float verticalOffset = std::clamp(
                isEyeTrackingActive ? settings.verticalFocusOffset : settings.verticalFixedOffset, -0.5f, 0.5f);

            const float peripheralDensity = (std::max)(0.1f, settings.peripheralMultiplier);
            const float focusDensity = (std::max)(0.1f, settings.focusMultiplier);
            details.peripheralWidth = Align(peripheralDensity * stereo.width, stereo.maxWidth);
            details.peripheralHeight = Align(peripheralDensity * stereo.height, stereo.maxHeight);
            details.focusWidth = Align(focusDensity * horizontalSection * stereo.width, stereo.maxWidth);
            details.focusHeight = Align(focusDensity * verticalSection * stereo.height, stereo.maxHeight);

            details.horizontalFocusFov =
                GetFocusFov(stereo.fov.angleLeft, stereo.fov.angleRight, stereo.focusCenter.x, horizontalSection);
            details.verticalFocusFov = GetFocusFov(
                stereo.fov.angleDown, stereo.fov.angleUp, stereo.focusCenter.y + verticalOffset, verticalSection);

            const double stereoPixels = static_cast<double>(stereo.width) * stereo.height;
            const double quadViewsPixels = static_cast<double>(details.peripheralWidth) * details.peripheralHeight +
                                           static_cast<double>(details.focusWidth) * details.focusHeight;
            details.savedPixels = stereoPixels > 0 ? static_cast<float>(1 - quadViewsPixels / stereoPixels) : 0.f;
            return true;
        }

        // Whether the size of the focus region uses the settings with eye tracking or without.
        // Returns false until the layer publishes its settings during xrGetSystem().
        bool getEyeTracking(EyeTracking& eyeTracking) {
            if (!connect()) {
                return false;
            }

            eyeTracking = !Load(m_info->isEyeTrackingActive) ? EyeTracking::NotInUse
                          : Load(m_info->isEyeGazeValid)     ? EyeTracking::InUse
                                                             : EyeTracking::NoData;
            return true;
        }

      private:
        ipc::LiveSettings getLiveSettings() const {
            if (Load(m_info->liveSettingsVersion)) {
                return m_info->liveSettings;
            }

            const ipc::DefaultSettings& defaults = m_info->defaultSettings;
            ipc::LiveSettings live{};
            live.sharpenFocusView = defaults.sharpenFocusView;
            live.turboMode = defaults.turboMode;
            live.debugFocusView = defaults.debugFocusView;
            live.verticalFixedOffset = defaults.verticalFixedOffset;
            live.verticalFocusOffset = defaults.verticalFocusOffset;
            live.peripheralMultiplier = defaults.peripheralMultiplier;
            live.focusMultiplier = defaults.focusMultiplier;
            live.horizontalFixedSection = defaults.horizontalFixedSection;
            live.verticalFixedSection = defaults.verticalFixedSection;
            live.horizontalFocusSection = defaults.horizontalFocusSection;
            live.verticalFocusSection = defaults.verticalFocusSection;
            return live;
        }

        // These must match the calculations in the layer, and in QuadViewsUI/StereoView.cs.
        static float ClampSection(float section) {
            return std::clamp(section, 0.1f, 0.9f);
        }

        static uint32_t Align(float size, uint32_t maximum) {
            return (std::min)((static_cast<uint32_t>(size) + 1) / 2 * 2, maximum);
        }

        // The region is a portion of the image plane, which is linear with the tangent of the angles.
        static double ToAngle(double minAngle, double maxAngle, double position) {
            const double portion = (std::clamp(position, -1.0, 1.0) + 1) / 2;
            return std::atan(std::tan(minAngle) + portion * (std::tan(maxAngle) - std::tan(minAngle)));
        }

        static float GetFocusFov(double minAngle, double maxAngle, double center, double section) {
            constexpr double RadiansToDegrees = 57.295779513082321;
            return static_cast<float>(
                (ToAngle(minAngle, maxAngle, center + section) - ToAngle(minAngle, maxAngle, center - section)) *
                RadiansToDegrees);
        }

        static uint32_t Load(const uint32_t& value) {
            return static_cast<uint32_t>(
                InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(const_cast<uint32_t*>(&value)), 0, 0));
        }

        HANDLE m_mapping{nullptr};
        ipc::ApplicationInfo* m_info{nullptr};
    };

} // namespace quad_views_foveated
