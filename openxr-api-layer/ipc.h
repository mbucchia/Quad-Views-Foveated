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

#include "pch.h"

#include "framework/log.h"

// Shared memory and objects for communicating with the companion UI and with other tools.
namespace openxr_api_layer::ipc {

    // Held by the UI for as long as it runs. We only measure the application's performance while it exists.
    constexpr wchar_t UiMutexName[] = L"Local\\Quad-Views-Foveated-UI";

    // Published by the layer. Keep in sync with QuadViewsUI/OpenXRApp.cs.
    constexpr wchar_t ApplicationInfoMappingName[] = L"Local\\Quad-Views-Foveated-App";
    constexpr uint32_t ExecutableNameSize = 256;

    enum class ViewConfiguration : uint32_t {
        Unknown = 0,
        Stereo,
        QuadViews,
    };

    // We report the default values for each setting to the UI. We need to do this from the API layer because only the
    // API layer know what sections are read at runtime, for example the sections based on systemName.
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

    // The settings that the UI can change while the application runs.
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

    // We report what the runtime recommends for stereo, for the left eye. This is used for display in the UI (effective
    // resolutions for the sliders, and FOV angles for the sliders).
    struct StereoView {
        uint32_t width;
        uint32_t height;
        uint32_t maxWidth;
        uint32_t maxHeight;
        XrFovf fov;
        // Without the vertical offset, which the UI can change while the application runs.
        XrVector2f focusCenter;
    };

    struct ApplicationInfo {
        uint32_t processId; // Written last, 0 while not valid.

        // Not the name from XrApplicationInfo, which some applications do not set properly.
        char executableName[ExecutableNameSize];

        // Cumulative statistics: the UI computes averages from the difference between two reads. Each sum is updated
        // before its sample count, and the 64-bit sums are naturally aligned for atomic access.
        uint32_t framesSubmitted;
        uint64_t cpuFrameTimeSumUs;
        uint64_t gpuFrameTimeSumUs;
        uint32_t cpuFrameTimeSamples;
        uint32_t gpuFrameTimeSamples;

        uint32_t areDefaultSettingsValid;
        DefaultSettings defaultSettings;
        uint32_t isEyeTrackingActive;
        uint32_t isQuadViewsRequested;
        uint32_t isViewsChangeRequested;
        ViewConfiguration viewConfiguration;
        StereoView stereoView;

        // Written by the UI.
        uint32_t liveSettingsVersion;
        LiveSettings liveSettings;
    };
    static_assert(offsetof(ApplicationInfo, cpuFrameTimeSumUs) == 8 + ExecutableNameSize);
    static_assert(offsetof(ApplicationInfo, defaultSettings) == 8 + ExecutableNameSize + 28);
    static_assert(offsetof(ApplicationInfo, liveSettings) == offsetof(ApplicationInfo, defaultSettings) + 108);
    static_assert(sizeof(LiveSettings) == 44);

    // This event exists for as long as the session of the application uses quad views. It signals PimaxMagic4All turns
    // off its own foveated rendering. String is followed by the process ID.
    constexpr wchar_t QuadViewsInUseEventPrefix[] = L"Local\\Quad-Views-Foveated-InUse-";

    class QuadViewsSignal {
      public:
        void set(bool isInUse) {
            if (!isInUse) {
                m_event.reset();
            } else if (!m_event) {
                const std::wstring name = QuadViewsInUseEventPrefix + std::to_wstring(GetCurrentProcessId());
                m_event.reset(CreateEventW(nullptr, TRUE, TRUE, name.c_str()));
                if (!m_event) {
                    log::Log(fmt::format("Failed to create the quad views event: {}\n", GetLastError()));
                }
            }
        }

      private:
        wil::unique_handle m_event;
    };

    inline bool isUiRunning() {
        const wil::unique_handle mutex(OpenMutexW(SYNCHRONIZE, FALSE, UiMutexName));
        return !!mutex;
    }

    class ApplicationPublisher {
      public:
        ~ApplicationPublisher() {
            // The UI or another application may still hold the mapping.
            if (isOwner()) {
                InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->processId), 0);
            }
        }

        // If another application is already published, take over (the most recent one wins).
        void publish(const std::string& executableName, bool isQuadViewsRequested, bool isViewsChangeRequested) {
            m_info.reset();

            m_mapping.reset(CreateFileMappingW(
                INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(ApplicationInfo), ApplicationInfoMappingName));
            if (!m_mapping) {
                log::Log(fmt::format("Failed to create the application info mapping: {}\n", GetLastError()));
                return;
            }

            m_info.reset(static_cast<ApplicationInfo*>(
                MapViewOfFile(m_mapping.get(), FILE_MAP_WRITE, 0, 0, sizeof(ApplicationInfo))));
            if (!m_info) {
                log::Log(fmt::format("Failed to map the application info: {}\n", GetLastError()));
                m_mapping.reset();
                return;
            }

            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->processId), 0);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->areDefaultSettingsValid), 0);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->liveSettingsVersion), 0);
            m_info->liveSettings = {};
            m_liveSettingsVersion = 0;
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->isEyeTrackingActive), 0);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->isQuadViewsRequested), isQuadViewsRequested);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->isViewsChangeRequested),
                                isViewsChangeRequested);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->viewConfiguration),
                                static_cast<LONG>(ViewConfiguration::Unknown));
            strncpy_s(m_info->executableName, executableName.c_str(), _TRUNCATE);
            InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&m_info->cpuFrameTimeSumUs), 0);
            InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&m_info->gpuFrameTimeSumUs), 0);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->cpuFrameTimeSamples), 0);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->gpuFrameTimeSamples), 0);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->framesSubmitted), 0);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->processId),
                                static_cast<LONG>(GetCurrentProcessId()));
        }

        void publishDefaultSettings(const DefaultSettings& settings) {
            if (isOwner()) {
                InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->areDefaultSettingsValid), 0);
                m_info->defaultSettings = settings;
                InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->areDefaultSettingsValid), 1);
            }
        }

        void setEyeTrackingActive(bool active) {
            if (isOwner()) {
                InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->isEyeTrackingActive), active);
            }
        }

        void setViewConfiguration(ViewConfiguration viewConfiguration, const StereoView& stereoView) {
            if (isOwner()) {
                m_info->stereoView = stereoView;
                InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->viewConfiguration),
                                    static_cast<LONG>(viewConfiguration));
            }
        }

        std::optional<LiveSettings> pollLiveSettings() {
            if (!isOwner()) {
                return {};
            }

            const auto version = static_cast<uint32_t>(
                InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&m_info->liveSettingsVersion), 0, 0));
            if (version == m_liveSettingsVersion) {
                return {};
            }

            // If the UI is writing again at the same time, we will see another version on the next call.
            m_liveSettingsVersion = version;
            return m_info->liveSettings;
        }

        void addCpuFrameTime(uint64_t durationUs) {
            if (isOwner()) {
                addSample(m_info->cpuFrameTimeSumUs, m_info->cpuFrameTimeSamples, durationUs);
            }
        }

        void addGpuFrameTime(uint64_t durationUs) {
            if (isOwner()) {
                addSample(m_info->gpuFrameTimeSumUs, m_info->gpuFrameTimeSamples, durationUs);
            }
        }

        void addSubmittedFrame() {
            if (isOwner()) {
                InterlockedIncrement(reinterpret_cast<volatile LONG*>(&m_info->framesSubmitted));
            }
        }

      private:
        bool isOwner() const {
            return m_info && m_info->processId == GetCurrentProcessId();
        }

        static void addSample(uint64_t& sum, uint32_t& samples, uint64_t value) {
            InterlockedExchangeAdd64(reinterpret_cast<volatile LONG64*>(&sum), static_cast<LONG64>(value));
            InterlockedIncrement(reinterpret_cast<volatile LONG*>(&samples));
        }

        wil::unique_handle m_mapping;
        wil::unique_mapview_ptr<ApplicationInfo> m_info;
        uint32_t m_liveSettingsVersion{0};
    };

} // namespace openxr_api_layer::ipc
