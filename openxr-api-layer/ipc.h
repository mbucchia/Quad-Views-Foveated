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
#include "quad_views_client.h"

// Shared memory and objects for communicating with the companion UI and with other tools.
namespace openxr_api_layer::ipc {

    // Held by the UI for as long as it runs. We only measure the application's performance while it exists.
    constexpr wchar_t UiMutexName[] = L"Local\\Quad-Views-Foveated-UI";

    using namespace quad_views_foveated::ipc;

#ifdef LAYER_EMBED
    // The embedded layer is for the application's own settings UI, not ours. Therefore, use a different mapping name.
    constexpr const wchar_t* ApplicationInfoMappingName = EmbeddedApplicationInfoMappingName;
#else
    constexpr wchar_t ApplicationInfoMappingName[] = L"Local\\Quad-Views-Foveated-App";
#endif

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
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->isEyeGazeValid), 0);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->isQuadViewsRequested), isQuadViewsRequested);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->isViewsChangeRequested),
                                isViewsChangeRequested);
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->areViewsQueried), 0);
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

        void setEyeGazeValid(bool valid) {
            if (isOwner()) {
                InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->isEyeGazeValid), valid);
            }
        }

        void setViewsQueried() {
            if (isOwner()) {
                InterlockedExchange(reinterpret_cast<volatile LONG*>(&m_info->areViewsQueried), 1);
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
