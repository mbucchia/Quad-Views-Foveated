// MIT License
//
// Copyright(c) 2022-2023 Matthieu Bucchianeri
//
// Based on https://github.com/mbucchia/OpenXR-Layer-Template.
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

#include "pch.h"

#include "layer.h"
#include <log.h>
#include <util.h>

#define A_CPU
#include <ffx_a.h>
#include <ffx_cas.h>

#include "ipc.h"
#ifndef LAYER_EMBED
#include "timer.h"
#include "unity_display.h"
#endif
#include "views.h"

#include <ProjectionVS.h>
#include <ProjectionPS.h>
#include <DepthProbePS.h>

#ifdef _WIN64
#include "vulkan_device.h"

#include "ProjectionVS.spv.h"
#include "ProjectionPS.spv.h"
#include "DepthProbePS.spv.h"

// Vulkan dispatch table for NVRHI.
VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE
#endif

namespace openxr_api_layer {

    using namespace log;
    using namespace xr::math;

    // Our API layer implement these extensions, and their specified version.
    const std::vector<std::pair<std::string, uint32_t>> advertisedExtensions = {
        {XR_VARJO_QUAD_VIEWS_EXTENSION_NAME, 1}, {XR_VARJO_FOVEATED_RENDERING_EXTENSION_NAME, 3}};

    // Initialize these vectors with arrays of extensions to block and implicitly request for the instance.
    const std::vector<std::string> blockedExtensions = {XR_VARJO_QUAD_VIEWS_EXTENSION_NAME,
                                                        XR_VARJO_FOVEATED_RENDERING_EXTENSION_NAME};
    const std::vector<std::string> implicitExtensions = {XR_EXT_EYE_GAZE_INTERACTION_EXTENSION_NAME};

    bool MayUseQuadViews(const XrInstanceCreateInfo& createInfo) {
        TraceLoggingWrite(g_traceProvider,
                          "MayUseQuadViews",
                          TLArg(xr::ToString(createInfo.applicationInfo.apiVersion).c_str(), "ApiVersion"));

        bool result = createInfo.applicationInfo.apiVersion >= XR_MAKE_VERSION(1, 1, 0);
#if !defined(LAYER_EMBED) && defined(_WIN64)
        // Our Unity renderer is only decided after the instance is created.
        result = result || g_unityRequestedQuadViews || GetModuleHandleA("UnityOpenXR.dll");
#endif
        for (uint32_t i = 0; i < createInfo.enabledExtensionCount; i++) {
            result =
                result || std::string_view(createInfo.enabledExtensionNames[i]) == XR_VARJO_QUAD_VIEWS_EXTENSION_NAME;
        }

        TraceLoggingWrite(g_traceProvider, "MayUseQuadViews", TLArg(result, "MayUseQuadViews"));
        return result;
    }

    constexpr uint32_t MaxConstantBufferVersions = 64;

    // Some applications render the edges of the focus view incorrectly. Filtering reads 1.5 pixels further.
    constexpr float FocusViewDiscardedPixels = 10.f + 1.5f;

    struct ProjectionVSConstants {
        alignas(16) DirectX::XMFLOAT4X4 focusProjection;
    };

    struct ProjectionPSConstants {
        alignas(16) uint32_t sharpeningConst1[4];
        alignas(4) float smoothingArea;
        alignas(4) bool ignoreAlpha;
        alignas(4) bool isUnpremultipliedAlpha;
        alignas(4) bool sharpenFocusView;
        alignas(4) bool debugFocusView;
        alignas(4) bool debugEyeGaze;
        alignas(4) float eyeGazePosition[2];
        alignas(4) float focusMargin[2];
    };

    struct DepthProbePSConstants {
        alignas(16) int32_t center[2];
        alignas(4) int32_t spacing[2];
        alignas(4) int32_t rectMin[2];
        alignas(4) int32_t rectMax[2];
        // The vertex shader reads a matrix from the same slot.
        alignas(16) float unused[8];
    };

    // Convergence of the focus views when no depth is submitted (2m).
    constexpr float DefaultConvergenceDiopters = 0.5f;
    constexpr float MaxConvergenceDiopters = 4.f;
    constexpr float ConvergenceTimeConstant = 0.1f;
    constexpr uint32_t DepthProbeGridSize = 8;

    // Forwards NVRHI's messages to our log and trace.
    class NvrhiMessageCallback : public nvrhi::IMessageCallback {
      public:
        void message(nvrhi::MessageSeverity severity, const char* messageText) override {
            switch (severity) {
            case nvrhi::MessageSeverity::Info:
                DebugLog("NVRHI: %s\n", messageText);
                break;
            case nvrhi::MessageSeverity::Warning:
                Log("NVRHI warning: %s\n", messageText);
                break;
            case nvrhi::MessageSeverity::Error:
                ErrorLog("NVRHI error: %s\n", messageText);
                break;
            case nvrhi::MessageSeverity::Fatal:
                ErrorLog("NVRHI fatal error: %s\n", messageText);
                break;
            }
        }
    };
    NvrhiMessageCallback g_nvrhiMessageCallback;

    int64_t toSwapchainFormat(nvrhi::GraphicsAPI api, nvrhi::Format format) {
#ifdef _WIN64
        if (api == nvrhi::GraphicsAPI::VULKAN) {
            return nvrhi::vulkan::convertFormat(format);
        }
#endif
        return nvrhi::d3d11::convertFormat(format);
    }

    nvrhi::Format fromSwapchainFormat(nvrhi::GraphicsAPI api, int64_t format) {
        // DXGI depth formats are not shader resource formats.
        if (api != nvrhi::GraphicsAPI::VULKAN) {
            switch (format) {
            case DXGI_FORMAT_D16_UNORM:
                return nvrhi::Format::D16;
            case DXGI_FORMAT_D24_UNORM_S8_UINT:
                return nvrhi::Format::D24S8;
            case DXGI_FORMAT_D32_FLOAT:
                return nvrhi::Format::D32;
            case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
                return nvrhi::Format::D32S8;
            }
        }
        for (uint32_t i = 1; i < static_cast<uint32_t>(nvrhi::Format::COUNT); i++) {
            const nvrhi::Format candidate = static_cast<nvrhi::Format>(i);
            if (toSwapchainFormat(api, candidate) == format) {
                return candidate;
            }
        }
        return nvrhi::Format::UNKNOWN;
    }

#if !defined(LAYER_EMBED) && defined(_WIN64)
    bool (*original_session_InitializeSession)() = nullptr;

    // Whether we successfully enabled quad views in UnityOpenXR, at any point.
    bool g_unityRequestedQuadViews = false;

    bool hooked_session_InitializeSession() {
        const bool result = original_session_InitializeSession();
        if (result) {
            InstallUnityHook();
        }
        return result;
    }

    void InstallUnityHook() {
        const HMODULE unityOpenXRModule = GetModuleHandleA("UnityOpenXR.dll");
        const auto requestEnableExtensionString =
            unityOpenXRModule ? reinterpret_cast<bool (*)(const char*)>(
                                    GetProcAddress(unityOpenXRModule, "unity_ext_RequestEnableExtensionString"))
                              : nullptr;
        if (!requestEnableExtensionString) {
            return;
        }

        // Make the Unity OpenXR plugin enable quad views, which it otherwise only does with OpenXR 1.1.
        const bool requested = requestEnableExtensionString(XR_VARJO_QUAD_VIEWS_EXTENSION_NAME);
        Log(fmt::format(
            "Unity: requesting {} {}\n", XR_VARJO_QUAD_VIEWS_EXTENSION_NAME, requested ? "succeeded" : "failed"));
        g_unityRequestedQuadViews = g_unityRequestedQuadViews || requested;
        if (original_session_InitializeSession) {
            return;
        }

        // The hook must outlive both DLLs: the loader unloads ours when the application destroys its instance.
        HMODULE pinnedModule;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN, "UnityOpenXR.dll", &pinnedModule) ||
            !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                reinterpret_cast<LPCSTR>(&InstallUnityHook),
                                &pinnedModule)) {
            Log("Unity: failed to pin modules\n");
            return;
        }

        original_session_InitializeSession =
            reinterpret_cast<bool (*)()>(GetProcAddress(unityOpenXRModule, "session_InitializeSession"));
        if (!original_session_InitializeSession) {
            Log("Unity: session_InitializeSession() not found\n");
            return;
        }

        DetourTransactionBegin();
        DetourUpdateThread(GetCurrentThread());
        if (DetourAttach(reinterpret_cast<PVOID*>(&original_session_InitializeSession),
                         hooked_session_InitializeSession) != NO_ERROR ||
            DetourTransactionCommit() != NO_ERROR) {
            DetourTransactionAbort();
            original_session_InitializeSession = nullptr;
            Log("Unity: failed to hook session_InitializeSession()\n");
            return;
        }

        Log("Unity: hooked session_InitializeSession()\n");
    }
#endif

    // This class implements our API layer.
    class OpenXrLayer : public openxr_api_layer::OpenXrApi {
      public:
        OpenXrLayer() = default;
        ~OpenXrLayer() = default;

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrGetInstanceProcAddr
        XrResult xrGetInstanceProcAddr(XrInstance instance, const char* name, PFN_xrVoidFunction* function) override {
            TraceLoggingWrite(g_traceProvider,
                              "xrGetInstanceProcAddr",
                              TLXArg(instance, "Instance"),
                              TLArg(name, "Name"),
                              TLArg(m_bypassApiLayer, "Bypass"));

            XrResult result = m_bypassApiLayer ? m_xrGetInstanceProcAddr(instance, name, function)
                                               : OpenXrApi::xrGetInstanceProcAddr(instance, name, function);

            TraceLoggingWrite(g_traceProvider, "xrGetInstanceProcAddr", TLPArg(*function, "Function"));

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrCreateInstance
        XrResult xrCreateInstance(const XrInstanceCreateInfo* createInfo) override {
            if (createInfo->type != XR_TYPE_INSTANCE_CREATE_INFO) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            // Needed to resolve the requested function pointers.
            OpenXrApi::xrCreateInstance(createInfo);

            // Dump the application name, OpenXR runtime information and other useful things for debugging.
            TraceLoggingWrite(g_traceProvider,
                              "xrCreateInstance",
                              TLArg(xr::ToString(createInfo->applicationInfo.apiVersion).c_str(), "ApiVersion"),
                              TLArg(createInfo->applicationInfo.applicationName, "ApplicationName"),
                              TLArg(createInfo->applicationInfo.applicationVersion, "ApplicationVersion"),
                              TLArg(createInfo->applicationInfo.engineName, "EngineName"),
                              TLArg(createInfo->applicationInfo.engineVersion, "EngineVersion"),
                              TLArg(createInfo->createFlags, "CreateFlags"));
            {
                char path[_MAX_PATH];
                GetModuleFileNameA(nullptr, path, sizeof(path));
                std::string_view fullPath(path);
                size_t offset = fullPath.rfind('\\');
                if (offset != std::string::npos) {
                    m_applicationExecutableName = fullPath.substr(offset + 1);
                } else {
                    m_applicationExecutableName = fullPath;
                }
            }
            Log(fmt::format(
                "Application: {} ({})\n", createInfo->applicationInfo.applicationName, GetApplicationExecutableName()));

#if !defined(LAYER_EMBED) && defined(_WIN64)
            m_unityDisplay = unity::FindDisplayProvider();
#endif

            for (uint32_t i = 0; i < createInfo->enabledApiLayerCount; i++) {
                TraceLoggingWrite(
                    g_traceProvider, "xrCreateInstance", TLArg(createInfo->enabledApiLayerNames[i], "ApiLayerName"));
            }

            for (uint32_t i = 0; i < createInfo->enabledExtensionCount; i++) {
                const std::string_view ext(createInfo->enabledExtensionNames[i]);
                TraceLoggingWrite(g_traceProvider, "xrCreateInstance", TLArg(ext.data(), "ExtensionName"));
                if (ext == XR_VARJO_QUAD_VIEWS_EXTENSION_NAME) {
                    m_requestedQuadViews = true;
                } else if (ext == XR_VARJO_FOVEATED_RENDERING_EXTENSION_NAME) {
                    m_requestedFoveatedRendering = true;
                } else if (ext == XR_KHR_COMPOSITION_LAYER_DEPTH_EXTENSION_NAME) {
                    m_requestedDepthSubmission = true;
                } else if (ext == XR_KHR_D3D11_ENABLE_EXTENSION_NAME) {
                    m_requestedD3D11 = true;
                } else if (ext == XR_KHR_D3D12_ENABLE_EXTENSION_NAME) {
                    m_requestedD3D12 = true;
                } else if (ext == XR_KHR_VULKAN_ENABLE_EXTENSION_NAME || ext == XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME) {
                    m_requestedVulkan = true;
                }
            }

#if !defined(LAYER_EMBED) && defined(_WIN64)
            if (g_unityRequestedQuadViews) {
                m_hasBrokenUnityQuadViews = hasBrokenUnityQuadViews();
                m_requestedQuadViews = true;
            } else if (createInfo->applicationInfo.apiVersion < XR_MAKE_VERSION(1, 1, 0) &&
                       GetModuleHandleA("UnityOpenXR.dll")) {
                // We can still render the focus views for Unity.
                m_hasBrokenUnityQuadViews = hasBrokenUnityQuadViews();
            }
#endif

            // With OpenXR 1.1, quad views are core (XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO_WITH_FOVEATED_INSET,
            // which has the same value as XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO) and need no extension.
            if (createInfo->applicationInfo.apiVersion >= XR_MAKE_VERSION(1, 1, 0)) {
                // Unity uses quad views without the developer asking for it, and older versions of the plugin crash.
                if (!m_requestedQuadViews) {
                    m_hasBrokenUnityQuadViews = hasBrokenUnityQuadViews();
                }
                m_requestedQuadViews = true;
            }

            if (!m_requestedQuadViews) {
                m_requestedFoveatedRendering = false;
            }

            // We support D3D11, and D3D12/Vulkan on 64-bit only (NVRHI's other backends are 64-bit only).
#ifdef _WIN64
            m_bypassApiLayer = !m_requestedD3D11 && !m_requestedD3D12 && !m_requestedVulkan;
#else
            m_bypassApiLayer = !m_requestedD3D11;
#endif
            if (m_bypassApiLayer) {
                Log("Application is using an unsupported graphics API\n");
                Log(fmt::format("{} layer will be bypassed\n", LayerName));
                return XR_SUCCESS;
            }

            XrInstanceProperties instanceProperties = {XR_TYPE_INSTANCE_PROPERTIES};
            CHECK_XRCMD(OpenXrApi::xrGetInstanceProperties(GetXrInstance(), &instanceProperties));
            m_runtimeName = instanceProperties.runtimeName;
            const auto runtimeName = fmt::format("{} {}.{}.{}",
                                                 instanceProperties.runtimeName,
                                                 XR_VERSION_MAJOR(instanceProperties.runtimeVersion),
                                                 XR_VERSION_MINOR(instanceProperties.runtimeVersion),
                                                 XR_VERSION_PATCH(instanceProperties.runtimeVersion));
            TraceLoggingWrite(g_traceProvider, "xrCreateInstance", TLArg(runtimeName.c_str(), "RuntimeName"));
            Log(fmt::format("Using OpenXR runtime: {}\n", runtimeName));

            // Platform-specific quirks.
            m_needDeferredSwapchainReleaseQuirk = runtimeName.find("Varjo") != std::string::npos;

            // Unity ignores the sign of angleLeft and angleDown when rendering.
            m_needFovSignQuirk = GetModuleHandleW(L"UnityOpenXR.dll");

#ifndef LAYER_EMBED
            // Game-specific quirks.
            m_needFocusFovCorrectionQuirk = GetApplicationName() == "DCS World" || GetApplicationName() == "DCS";

            m_applicationPublisher.publish(GetApplicationExecutableName(),
                                           m_requestedQuadViews || m_hasBrokenUnityQuadViews);
#endif

            return XR_SUCCESS;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrGetSystem
        XrResult xrGetSystem(XrInstance instance, const XrSystemGetInfo* getInfo, XrSystemId* systemId) override {
            if (getInfo->type != XR_TYPE_SYSTEM_GET_INFO) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            TraceLoggingWrite(g_traceProvider,
                              "xrGetSystem",
                              TLXArg(instance, "Instance"),
                              TLArg(xr::ToCString(getInfo->formFactor), "FormFactor"));

            const XrResult result = OpenXrApi::xrGetSystem(instance, getInfo, systemId);

            if (XR_SUCCEEDED(result) && getInfo->formFactor == XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY) {
                if (*systemId != m_systemId) {
                    // Check if the system supports eye tracking.
                    XrSystemEyeGazeInteractionPropertiesEXT eyeGazeInteractionProperties{
                        XR_TYPE_SYSTEM_EYE_GAZE_INTERACTION_PROPERTIES_EXT};
                    XrSystemProperties systemProperties{XR_TYPE_SYSTEM_PROPERTIES};
                    const auto& grantedExtensions = GetGrantedExtensions();
                    if (std::find(grantedExtensions.cbegin(),
                                  grantedExtensions.cend(),
                                  XR_EXT_EYE_GAZE_INTERACTION_EXTENSION_NAME) != grantedExtensions.cend()) {
                        systemProperties.next = &eyeGazeInteractionProperties;
                    }

                    XrResult propertiesResult =
                        OpenXrApi::xrGetSystemProperties(instance, *systemId, &systemProperties);
                    if (XR_FAILED(propertiesResult) && systemProperties.next) {
                        systemProperties.next = nullptr;
                        eyeGazeInteractionProperties.supportsEyeGazeInteraction = XR_FALSE;
                        propertiesResult = OpenXrApi::xrGetSystemProperties(instance, *systemId, &systemProperties);
                    }
                    CHECK_XRCMD(propertiesResult);

                    m_systemName = systemProperties.systemName;
                    TraceLoggingWrite(
                        g_traceProvider,
                        "xrGetSystem",
                        TLArg(systemProperties.systemName, "SystemName"),
                        TLArg(eyeGazeInteractionProperties.supportsEyeGazeInteraction, "SupportsEyeGazeInteraction"));
                    Log(fmt::format("Using OpenXR system: {}\n", systemProperties.systemName));

                    // Parse the configuration.
#ifdef LAYER_EMBED
                    LoadConfiguration(dllHome / "settings-quadviews.cfg");
#else
                    // Load the file shipped with the layer first, followed by the file the users may edit.
                    LoadConfiguration(dllHome / "settings.cfg");
                    LoadConfiguration(localAppData / "settings.cfg", true /* defaultsOnly */);
                    if (m_hasBrokenUnityQuadViews && !m_enableUnityRenderer) {
                        Log("Unity OpenXR plugin has broken quad views, disabling by default\n");
                        m_unadvertiseQuadViews = true;
                    }
                    PublishDefaultSettings();
                    LoadConfiguration(localAppData / "settings.cfg");
#endif

#if !defined(LAYER_EMBED) && defined(_WIN64)
                    if (m_forceUnityQuadViews ||
                        (m_enableUnityRenderer && m_hasBrokenUnityQuadViews && !m_unadvertiseQuadViews)) {
                        m_isUnityHooked = m_unityDisplay && m_unityDisplay->install();

                        // Unity must stay in stereo, and its own quad views are broken if we could not hook it.
                        m_unadvertiseQuadViews = true;
                    }
#endif

                    m_useFovTangent = !m_isUnityHooked && (m_fovTangentX != 1.f || m_fovTangentY != 1.f);

#ifndef LAYER_EMBED
                    if (m_needDeferredSwapchainReleaseQuirk && m_useTurboMode) {
                        Log("Denying Turbo Mode due to deferred swapchain release!\n");
                        m_useTurboMode = false;
                    }
#endif

                    TraceLoggingWrite(g_traceProvider,
                                      "xrGetSystem",
                                      TLArg(m_peripheralPixelDensity, "PeripheralResolutionFactor"),
                                      TLArg(m_focusPixelDensity, "FocusResolutionFactor"),
                                      TLArg(m_horizontalFovSection[0], "FixedHorizontalSection"),
                                      TLArg(m_verticalFovSection[0], "FixedVerticalSection"),
                                      TLArg(m_horizontalFovSection[1], "FoveatedHorizontalSection"),
                                      TLArg(m_verticalFovSection[1], "FoveatedVerticalSection"),
                                      TLArg(m_horizontalFixedOffset, "FixedHorizontalOffset"),
                                      TLArg(m_verticalFixedOffset, "FixedVerticalOffset"),
                                      TLArg(m_horizontalFocusOffset, "FoveatedHorizontalOffset"),
                                      TLArg(m_verticalFocusOffset, "FoveatedVerticalOffset"),
                                      TLArg(m_horizontalFocusWideningMultiplier, "HorizontalFocusWideningMultiplier"),
                                      TLArg(m_verticalFocusWideningMultiplier, "VerticalFocusWideningMultiplier"),
                                      TLArg(m_focusWideningDeadzone, "FocusWideningDeadzone"),
                                      TLArg(m_preferFoveatedRendering, "PreferFoveatedRendering"),
                                      TLArg(m_forceNoEyeTracking, "ForceNoEyeTracking"),
                                      TLArg(m_smoothenFocusViewEdges, "SmoothenEdges"),
                                      TLArg(m_sharpenFocusView, "SharpenFocusView"),
                                      TLArg(m_fovTangentX, "FovTangentX"),
                                      TLArg(m_fovTangentY, "FovTangentY"));
#ifndef LAYER_EMBED
                    TraceLoggingWrite(g_traceProvider, "xrGetSystem", TLArg(m_useTurboMode, "TurboMode"));
#endif

                    m_trackerType = Tracker::None;
                    if (m_requestedQuadViews || m_isUnityHooked) {
                        if (!m_forceNoEyeTracking) {
                            if (m_debugSimulateTracking) {
                                m_trackerType = Tracker::SimulatedTracking;
                            } else if (eyeGazeInteractionProperties.supportsEyeGazeInteraction) {
                                m_trackerType = Tracker::EyeGazeInteraction;
                            }
                        }

                        Log(fmt::format("Eye tracking is {}\n",
                                        m_trackerType != Tracker::None ? "supported" : "not supported"));
                    }
#ifndef LAYER_EMBED
                    m_applicationPublisher.setEyeTrackingActive(m_trackerType != Tracker::None &&
                                                                m_preferFoveatedRendering);
#endif
                }

                m_systemId = *systemId;
            }

            TraceLoggingWrite(g_traceProvider, "xrGetSystem", TLArg((int)*systemId, "SystemId"));

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrGetSystemProperties
        XrResult xrGetSystemProperties(XrInstance instance,
                                       XrSystemId systemId,
                                       XrSystemProperties* properties) override {
            TraceLoggingWrite(g_traceProvider,
                              "xrGetSystemProperties",
                              TLXArg(instance, "Instance"),
                              TLArg((int)systemId, "SystemId"));

            const XrResult result = OpenXrApi::xrGetSystemProperties(instance, systemId, properties);

            if (XR_SUCCEEDED(result)) {
                if (isSystemHandled(systemId) && m_requestedFoveatedRendering) {
                    XrSystemFoveatedRenderingPropertiesVARJO* foveatedProperties =
                        reinterpret_cast<XrSystemFoveatedRenderingPropertiesVARJO*>(properties->next);
                    while (foveatedProperties) {
                        if (foveatedProperties->type == XR_TYPE_SYSTEM_FOVEATED_RENDERING_PROPERTIES_VARJO) {
                            foveatedProperties->supportsFoveatedRendering =
                                m_trackerType != Tracker::None ? XR_TRUE : XR_FALSE;

                            TraceLoggingWrite(
                                g_traceProvider,
                                "xrGetSystemProperties",
                                TLArg(!!foveatedProperties->supportsFoveatedRendering, "SupportsFoveatedRendering"));
                            break;
                        }
                        foveatedProperties =
                            reinterpret_cast<XrSystemFoveatedRenderingPropertiesVARJO*>(foveatedProperties->next);
                    }
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrEnumerateViewConfigurations
        XrResult xrEnumerateViewConfigurations(XrInstance instance,
                                               XrSystemId systemId,
                                               uint32_t viewConfigurationTypeCapacityInput,
                                               uint32_t* viewConfigurationTypeCountOutput,
                                               XrViewConfigurationType* viewConfigurationTypes) override {
            TraceLoggingWrite(g_traceProvider,
                              "xrEnumerateViewConfigurations",
                              TLXArg(instance, "Instance"),
                              TLArg((int)systemId, "SystemId"),
                              TLArg(viewConfigurationTypeCapacityInput, "ViewConfigurationTypeCapacityInput"));

            XrResult result = XR_ERROR_RUNTIME_FAILURE;
            if (isSystemHandled(systemId) && m_requestedQuadViews && !m_unadvertiseQuadViews) {
                uint32_t count = 0;
                result = OpenXrApi::xrEnumerateViewConfigurations(instance, systemId, 0, &count, nullptr);
                std::vector<XrViewConfigurationType> types(count);
                if (XR_SUCCEEDED(result)) {
                    result = OpenXrApi::xrEnumerateViewConfigurations(instance, systemId, count, &count, types.data());
                }
                if (XR_SUCCEEDED(result)) {
                    types.resize(count);

                    // An OpenXR 1.1 runtime may support quad views natively, but we always use our own implementation.
                    types.erase(std::remove(types.begin(), types.end(), XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO),
                                types.end());

                    // Prepend (since we prefer quad views).
                    types.insert(types.begin(), XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO);

                    *viewConfigurationTypeCountOutput = (uint32_t)types.size();
                    if (viewConfigurationTypeCapacityInput) {
                        if (viewConfigurationTypeCapacityInput < types.size()) {
                            result = XR_ERROR_SIZE_INSUFFICIENT;
                        } else {
                            std::copy(types.begin(), types.end(), viewConfigurationTypes);
                        }
                    }
                }
            } else {
                result = OpenXrApi::xrEnumerateViewConfigurations(instance,
                                                                  systemId,
                                                                  viewConfigurationTypeCapacityInput,
                                                                  viewConfigurationTypeCountOutput,
                                                                  viewConfigurationTypes);
            }

            if (XR_SUCCEEDED(result)) {
                TraceLoggingWrite(g_traceProvider,
                                  "xrEnumerateViewConfigurations",
                                  TLArg(*viewConfigurationTypeCountOutput, "ViewConfigurationTypeCountOutput"));

                if (viewConfigurationTypeCapacityInput && viewConfigurationTypes) {
                    for (uint32_t i = 0; i < *viewConfigurationTypeCountOutput; i++) {
                        TraceLoggingWrite(g_traceProvider,
                                          "xrEnumerateViewConfigurations",
                                          TLArg(xr::ToCString(viewConfigurationTypes[i]), "ViewConfigurationType"));
                    }
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrEnumerateViewConfigurationViews
        XrResult xrEnumerateViewConfigurationViews(XrInstance instance,
                                                   XrSystemId systemId,
                                                   XrViewConfigurationType viewConfigurationType,
                                                   uint32_t viewCapacityInput,
                                                   uint32_t* viewCountOutput,
                                                   XrViewConfigurationView* views) override {
            TraceLoggingWrite(g_traceProvider,
                              "xrEnumerateViewConfigurationViews",
                              TLXArg(instance, "Instance"),
                              TLArg((int)systemId, "SystemId"),
                              TLArg(viewCapacityInput, "ViewCapacityInput"),
                              TLArg(xr::ToCString(viewConfigurationType), "ViewConfigurationType"));

            XrResult result = XR_ERROR_RUNTIME_FAILURE;
            if (isSystemHandled(systemId) &&
                ((m_requestedQuadViews && viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO) ||
                 ((m_useFovTangent || canUseUnityFocusViews()) &&
                  viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO))) {
                const uint32_t viewCount = viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO
                                               ? xr::StereoView::Count
                                               : xr::QuadView::Count;
                if (viewCapacityInput) {
                    XrViewConfigurationView stereoViews[xr::StereoView::Count]{{XR_TYPE_VIEW_CONFIGURATION_VIEW},
                                                                               {XR_TYPE_VIEW_CONFIGURATION_VIEW}};
                    if (viewCapacityInput >= viewCount) {
                        result = OpenXrApi::xrEnumerateViewConfigurationViews(instance,
                                                                              systemId,
                                                                              XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                                                              xr::StereoView::Count,
                                                                              viewCountOutput,
                                                                              stereoViews);
                    } else {
                        result = XR_ERROR_SIZE_INSUFFICIENT;
                    }

                    if (XR_SUCCEEDED(result)) {
                        *viewCountOutput = viewCount;

                        for (uint32_t i = 0; i < *viewCountOutput; i++) {
                            if (views[i].type != XR_TYPE_VIEW_CONFIGURATION_VIEW) {
                                return XR_ERROR_VALIDATION_FAILURE;
                            }
                        }

                        XrExtent2Di stereoResolution = {
                            (int32_t)stereoViews[xr::StereoView::Left].recommendedImageRectWidth,
                            (int32_t)stereoViews[xr::StereoView::Left].recommendedImageRectHeight};

                        // Override default to specify whether foveated rendering is desired when the application does
                        // not specify.
                        bool foveatedRenderingActive = m_trackerType != Tracker::None && m_preferFoveatedRendering;

                        // When foveated rendering extension is active, look whether the application is requesting it
                        // for the views. The spec is a little questionable and calls for each view to have the flag
                        // specified. Here we check that at least one view has the flag on.
                        if (m_requestedFoveatedRendering) {
                            for (uint32_t i = 0; i < *viewCountOutput; i++) {
                                const XrFoveatedViewConfigurationViewVARJO* foveatedViewConfiguration =
                                    reinterpret_cast<const XrFoveatedViewConfigurationViewVARJO*>(views[i].next);
                                while (foveatedViewConfiguration) {
                                    if (foveatedViewConfiguration->type ==
                                        XR_TYPE_FOVEATED_VIEW_CONFIGURATION_VIEW_VARJO) {
                                        foveatedRenderingActive = foveatedRenderingActive ||
                                                                  foveatedViewConfiguration->foveatedRenderingActive;
                                        break;
                                    }
                                    foveatedViewConfiguration =
                                        reinterpret_cast<const XrFoveatedViewConfigurationViewVARJO*>(
                                            foveatedViewConfiguration->next);
                                }
                            }

                            TraceLoggingWrite(g_traceProvider,
                                              "xrEnumerateViewConfigurationViews",
                                              TLArg(foveatedRenderingActive, "FoveatedRenderingActive"));
                        }

                        const float basePixelDensity = stereoViews[xr::StereoView::Left].recommendedImageRectWidth /
                                                       (-m_cachedEyeFov[xr::StereoView::Left].angleLeft +
                                                        m_cachedEyeFov[xr::StereoView::Left].angleRight);

                        for (uint32_t i = 0; i < *viewCountOutput; i++) {
                            uint32_t referenceFovIndex = i;

                            // When using quad views, we use 2 peripheral views with lower pixel densities, and 2 focus
                            // views with higher pixel densities.
                            float pixelDensityMultiplier = m_peripheralPixelDensity;
                            if (i >= xr::StereoView::Count) {
                                pixelDensityMultiplier = m_focusPixelDensity;
                                if (foveatedRenderingActive) {
                                    referenceFovIndex = i + 2;
                                }
                            }

                            float newWidth, newHeight;
                            if (viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO) {
                                if (i < xr::StereoView::Count) {
                                    newWidth = pixelDensityMultiplier *
                                               stereoViews[i % xr::StereoView::Count].recommendedImageRectWidth;
                                    newHeight = pixelDensityMultiplier *
                                                stereoViews[i % xr::StereoView::Count].recommendedImageRectHeight;
                                } else {
                                    newWidth = pixelDensityMultiplier *
                                               m_horizontalFovSection[foveatedRenderingActive ? 1 : 0] *
                                               stereoViews[i % xr::StereoView::Count].recommendedImageRectWidth;
                                    newHeight = pixelDensityMultiplier *
                                                m_verticalFovSection[foveatedRenderingActive ? 1 : 0] *
                                                stereoViews[i % xr::StereoView::Count].recommendedImageRectHeight;
                                }
                            } else if (canUseUnityFocusViews()) {
                                newWidth = m_peripheralPixelDensity * stereoViews[i].recommendedImageRectWidth;
                                newHeight = m_peripheralPixelDensity * stereoViews[i].recommendedImageRectHeight;
                            } else {
                                // Apply FOV tangent.
                                newWidth = m_fovTangentX * stereoViews[i].recommendedImageRectWidth;
                                newHeight = m_fovTangentY * stereoViews[i].recommendedImageRectHeight;
                            }

                            views[i] = stereoViews[i % xr::StereoView::Count];
                            views[i].recommendedImageRectWidth =
                                std::min(AlignTo<2>((uint32_t)newWidth), views[i].maxImageRectWidth);
                            views[i].recommendedImageRectHeight =
                                std::min(AlignTo<2>((uint32_t)newHeight), views[i].maxImageRectHeight);
                        }

                        if (!m_loggedResolution) {
                            const bool isQuadViews =
                                viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO;
                            const bool hasFocusViews = isQuadViews || canUseUnityFocusViews();
                            const XrExtent2Di focusResolution =
                                isQuadViews
                                    ? XrExtent2Di{(int32_t)views[xr::QuadView::FocusLeft].recommendedImageRectWidth,
                                                  (int32_t)views[xr::QuadView::FocusLeft].recommendedImageRectHeight}
                                    : getUnityFocusResolution(getFullFovResolution(stereoViews[xr::StereoView::Left]));
                            if (hasFocusViews) {
                                Log(fmt::format("Recommended peripheral resolution: {}x{} ({:.3f}x density)\n",
                                                views[xr::StereoView::Left].recommendedImageRectWidth,
                                                views[xr::StereoView::Left].recommendedImageRectHeight,
                                                m_peripheralPixelDensity));
                                Log(fmt::format("Recommended focus resolution: {}x{} ({:.3f}x density)\n",
                                                focusResolution.width,
                                                focusResolution.height,
                                                m_focusPixelDensity));
                            } else {
                                Log(fmt::format("Recommended resolution: {}x{} ({:.3f}/{:.3f} tangents)\n",
                                                views[xr::StereoView::Left].recommendedImageRectWidth,
                                                views[xr::StereoView::Left].recommendedImageRectHeight,
                                                m_fovTangentX,
                                                m_fovTangentY));
                            }

                            const int32_t stereoPixelsCount =
                                xr::StereoView::Count * stereoResolution.width * stereoResolution.height;
                            Log(fmt::format("  Stereo pixel count was: {:L} ({}x{})\n",
                                            stereoPixelsCount,
                                            stereoResolution.width,
                                            stereoResolution.height));

                            uint32_t newPixelsCount;
                            if (hasFocusViews) {
                                newPixelsCount = xr::StereoView::Count *
                                                 (views[xr::StereoView::Left].recommendedImageRectWidth *
                                                      views[xr::StereoView::Left].recommendedImageRectHeight +
                                                  focusResolution.width * focusResolution.height);
                                Log(fmt::format("  Quad views pixel count is: {:L}\n", newPixelsCount));
                            } else {
                                newPixelsCount = xr::StereoView::Count *
                                                 views[xr::StereoView::Left].recommendedImageRectWidth *
                                                 views[xr::StereoView::Left].recommendedImageRectHeight;
                                Log(fmt::format("  FOV tangents pixel count is: {:L}\n", newPixelsCount));
                            }

                            Log(fmt::format("  Savings: -{:.1f}%\n",
                                            100.f * (1.f - (float)newPixelsCount / stereoPixelsCount)));

                            m_loggedResolution = true;
                        }
                    }
                } else {
                    result = OpenXrApi::xrEnumerateViewConfigurationViews(
                        instance, systemId, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, viewCountOutput, nullptr);
                    if (XR_SUCCEEDED(result)) {
                        *viewCountOutput = viewCount;
                    }
                }
            } else {
                result = OpenXrApi::xrEnumerateViewConfigurationViews(
                    instance, systemId, viewConfigurationType, viewCapacityInput, viewCountOutput, views);
            }

            if (XR_SUCCEEDED(result)) {
                if (viewCapacityInput && views) {
                    for (uint32_t i = 0; i < *viewCountOutput; i++) {
                        TraceLoggingWrite(
                            g_traceProvider,
                            "xrEnumerateViewConfigurationViews",
                            TLArg(i, "ViewIndex"),
                            TLArg(views[i].maxImageRectWidth, "MaxImageRectWidth"),
                            TLArg(views[i].maxImageRectHeight, "MaxImageRectHeight"),
                            TLArg(views[i].maxSwapchainSampleCount, "MaxSwapchainSampleCount"),
                            TLArg(views[i].recommendedImageRectWidth, "RecommendedImageRectWidth"),
                            TLArg(views[i].recommendedImageRectHeight, "RecommendedImageRectHeight"),
                            TLArg(views[i].recommendedSwapchainSampleCount, "RecommendedSwapchainSampleCount"));
                    }
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrEnumerateEnvironmentBlendModes
        XrResult xrEnumerateEnvironmentBlendModes(XrInstance instance,
                                                  XrSystemId systemId,
                                                  XrViewConfigurationType viewConfigurationType,
                                                  uint32_t environmentBlendModeCapacityInput,
                                                  uint32_t* environmentBlendModeCountOutput,
                                                  XrEnvironmentBlendMode* environmentBlendModes) override {
            TraceLoggingWrite(g_traceProvider,
                              "xrEnumerateEnvironmentBlendModes",
                              TLXArg(instance, "Instance"),
                              TLArg((int)systemId, "SystemId"),
                              TLArg(xr::ToCString(viewConfigurationType), "ViewConfigurationType"),
                              TLArg(environmentBlendModeCapacityInput, "EnvironmentBlendModeCapacityInput"));

            // We will implement quad views on top of stereo.
            if (isSystemHandled(systemId) && m_requestedQuadViews &&
                viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO) {
                viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
            }

            const XrResult result = OpenXrApi::xrEnumerateEnvironmentBlendModes(instance,
                                                                                systemId,
                                                                                viewConfigurationType,
                                                                                environmentBlendModeCapacityInput,
                                                                                environmentBlendModeCountOutput,
                                                                                environmentBlendModes);

            if (XR_SUCCEEDED(result)) {
                TraceLoggingWrite(g_traceProvider,
                                  "xrEnumerateEnvironmentBlendModes",
                                  TLArg(*environmentBlendModeCountOutput, "EnvironmentBlendModeCountOutput"));

                if (environmentBlendModeCapacityInput && environmentBlendModes) {
                    for (uint32_t i = 0; i < *environmentBlendModeCountOutput; i++) {
                        TraceLoggingWrite(g_traceProvider,
                                          "xrEnumerateEnvironmentBlendModes",
                                          TLArg(xr::ToCString(environmentBlendModes[i]), "EnvironmentBlendMode"));
                    }
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrGetViewConfigurationProperties
        XrResult xrGetViewConfigurationProperties(XrInstance instance,
                                                  XrSystemId systemId,
                                                  XrViewConfigurationType viewConfigurationType,
                                                  XrViewConfigurationProperties* configurationProperties) override {
            TraceLoggingWrite(g_traceProvider,
                              "xrGetViewConfigurationProperties",
                              TLXArg(instance, "Instance"),
                              TLArg((int)systemId, "SystemId"),
                              TLArg(xr::ToCString(viewConfigurationType), "ViewConfigurationType"));

            // We will implement quad views on top of stereo.
            const XrViewConfigurationType originalViewConfigurationType = viewConfigurationType;
            if (isSystemHandled(systemId) && m_requestedQuadViews &&
                viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO) {
                viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
            }

            const XrResult result = OpenXrApi::xrGetViewConfigurationProperties(
                instance, systemId, viewConfigurationType, configurationProperties);

            if (XR_SUCCEEDED(result)) {
                if (originalViewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO) {
                    configurationProperties->viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO;
                }

                TraceLoggingWrite(
                    g_traceProvider,
                    "xrGetViewConfigurationProperties",
                    TLArg(xr::ToCString(configurationProperties->viewConfigurationType), "ViewConfigurationType"),
                    TLArg(!!configurationProperties->fovMutable, "FovMutable"));
            }

            return result;
        }

#ifdef _WIN64
        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrGetVulkanInstanceExtensionsKHR
        XrResult xrGetVulkanInstanceExtensionsKHR(XrInstance instance,
                                                  XrSystemId systemId,
                                                  uint32_t bufferCapacityInput,
                                                  uint32_t* bufferCountOutput,
                                                  char* buffer) override {
            TraceLoggingWrite(g_traceProvider,
                              "xrGetVulkanInstanceExtensionsKHR",
                              TLXArg(instance, "Instance"),
                              TLArg((int)systemId, "SystemId"),
                              TLArg(bufferCapacityInput, "BufferCapacityInput"));

            if (!isRenderingNeeded()) {
                return OpenXrApi::xrGetVulkanInstanceExtensionsKHR(
                    instance, systemId, bufferCapacityInput, bufferCountOutput, buffer);
            }

            return getVulkanExtensions(
                [&](uint32_t capacity, uint32_t* count, char* extensions) {
                    return OpenXrApi::xrGetVulkanInstanceExtensionsKHR(instance, systemId, capacity, count, extensions);
                },
                {VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME},
                bufferCapacityInput,
                bufferCountOutput,
                buffer);
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrGetVulkanGraphicsDeviceKHR
        XrResult xrGetVulkanGraphicsDeviceKHR(XrInstance instance,
                                              XrSystemId systemId,
                                              VkInstance vkInstance,
                                              VkPhysicalDevice* vkPhysicalDevice) override {
            const XrResult result =
                OpenXrApi::xrGetVulkanGraphicsDeviceKHR(instance, systemId, vkInstance, vkPhysicalDevice);

            m_vulkanDeviceExtensions.clear();
            if (XR_SUCCEEDED(result) && isRenderingNeeded()) {
                // Resolve these now, since xrGetVulkanDeviceExtensionsKHR() does not specify the physical device.
                const auto getInstanceProcAddr = vulkan::getLoaderInstanceProcAddr();
                const bool isSupported = getInstanceProcAddr && vulkan::supportsRequiredFeatures(
                                                                    vkInstance, getInstanceProcAddr, *vkPhysicalDevice);
                TraceLoggingWrite(g_traceProvider, "xrGetVulkanGraphicsDeviceKHR", TLArg(isSupported, "IsSupported"));
                if (isSupported) {
                    const auto supportedExtensions =
                        vulkan::getSupportedExtensions(vkInstance, getInstanceProcAddr, *vkPhysicalDevice);
                    for (const char* extension : vulkan::RequiredDeviceExtensions) {
                        if (supportedExtensions.count(extension)) {
                            m_vulkanDeviceExtensions.push_back(extension);
                        }
                    }
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrGetVulkanDeviceExtensionsKHR
        XrResult xrGetVulkanDeviceExtensionsKHR(XrInstance instance,
                                                XrSystemId systemId,
                                                uint32_t bufferCapacityInput,
                                                uint32_t* bufferCountOutput,
                                                char* buffer) override {
            TraceLoggingWrite(g_traceProvider,
                              "xrGetVulkanDeviceExtensionsKHR",
                              TLXArg(instance, "Instance"),
                              TLArg((int)systemId, "SystemId"),
                              TLArg(bufferCapacityInput, "BufferCapacityInput"));

            if (!isRenderingNeeded()) {
                return OpenXrApi::xrGetVulkanDeviceExtensionsKHR(
                    instance, systemId, bufferCapacityInput, bufferCountOutput, buffer);
            }

            return getVulkanExtensions(
                [&](uint32_t capacity, uint32_t* count, char* extensions) {
                    return OpenXrApi::xrGetVulkanDeviceExtensionsKHR(instance, systemId, capacity, count, extensions);
                },
                m_vulkanDeviceExtensions,
                bufferCapacityInput,
                bufferCountOutput,
                buffer);
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrCreateVulkanInstanceKHR
        XrResult xrCreateVulkanInstanceKHR(XrInstance instance,
                                           const XrVulkanInstanceCreateInfoKHR* createInfo,
                                           VkInstance* vulkanInstance,
                                           VkResult* vulkanResult) override {
            if (createInfo->type != XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            const VkInstanceCreateInfo& vulkanCreateInfo = *createInfo->vulkanCreateInfo;
            TraceLoggingWrite(
                g_traceProvider,
                "xrCreateVulkanInstanceKHR",
                TLArg(vulkanCreateInfo.pApplicationInfo ? vulkanCreateInfo.pApplicationInfo->apiVersion : 0,
                      "ApiVersion"));

            if (!isRenderingNeeded()) {
                return OpenXrApi::xrCreateVulkanInstanceKHR(instance, createInfo, vulkanInstance, vulkanResult);
            }

            std::vector<const char*> extensions(vulkanCreateInfo.ppEnabledExtensionNames,
                                                vulkanCreateInfo.ppEnabledExtensionNames +
                                                    vulkanCreateInfo.enabledExtensionCount);
            // NVRHI requires this extension to query the physical device properties.
            vulkan::addExtension(extensions, VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);

            VkInstanceCreateInfo chainVulkanCreateInfo = vulkanCreateInfo;
            chainVulkanCreateInfo.enabledExtensionCount = (uint32_t)extensions.size();
            chainVulkanCreateInfo.ppEnabledExtensionNames = extensions.data();
            XrVulkanInstanceCreateInfoKHR chainCreateInfo = *createInfo;
            chainCreateInfo.vulkanCreateInfo = &chainVulkanCreateInfo;

            const XrResult result =
                OpenXrApi::xrCreateVulkanInstanceKHR(instance, &chainCreateInfo, vulkanInstance, vulkanResult);

            if (XR_FAILED(result) || *vulkanResult != VK_SUCCESS) {
                Log("Failed to create the Vulkan instance with the necessary extensions\n");
                return OpenXrApi::xrCreateVulkanInstanceKHR(instance, createInfo, vulkanInstance, vulkanResult);
            }

            m_vulkanInstance = *vulkanInstance;

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrCreateVulkanDeviceKHR
        XrResult xrCreateVulkanDeviceKHR(XrInstance instance,
                                         const XrVulkanDeviceCreateInfoKHR* createInfo,
                                         VkDevice* vulkanDevice,
                                         VkResult* vulkanResult) override {
            if (createInfo->type != XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            const bool isSupported = isRenderingNeeded() && m_vulkanInstance &&
                                     vulkan::supportsRequiredFeatures(m_vulkanInstance,
                                                                      createInfo->pfnGetInstanceProcAddr,
                                                                      createInfo->vulkanPhysicalDevice);
            TraceLoggingWrite(g_traceProvider, "xrCreateVulkanDeviceKHR", TLArg(isSupported, "IsSupported"));
            if (!isSupported) {
                return OpenXrApi::xrCreateVulkanDeviceKHR(instance, createInfo, vulkanDevice, vulkanResult);
            }

            // NVRHI requires VK_KHR_timeline_semaphore, VK_KHR_synchronization2 and VK_KHR_dynamic_rendering (and their
            // dependencies).
            std::optional<vulkan::DeviceCreateInfo> vulkanCreateInfo;
            vulkanCreateInfo.emplace(*createInfo->vulkanCreateInfo,
                                     vulkan::getSupportedExtensions(m_vulkanInstance,
                                                                    createInfo->pfnGetInstanceProcAddr,
                                                                    createInfo->vulkanPhysicalDevice));
            XrVulkanDeviceCreateInfoKHR chainCreateInfo = *createInfo;
            chainCreateInfo.vulkanCreateInfo = vulkanCreateInfo->get();

            const XrResult result =
                OpenXrApi::xrCreateVulkanDeviceKHR(instance, &chainCreateInfo, vulkanDevice, vulkanResult);

            // Restore the application's structures.
            vulkanCreateInfo.reset();

            if (XR_FAILED(result) || *vulkanResult != VK_SUCCESS) {
                Log("Failed to create the Vulkan device with the necessary features\n");
                return OpenXrApi::xrCreateVulkanDeviceKHR(instance, createInfo, vulkanDevice, vulkanResult);
            }

            m_vulkanDevice = *vulkanDevice;
            m_vulkanGetInstanceProcAddr = createInfo->pfnGetInstanceProcAddr;

            return result;
        }
#endif

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrCreateSession
        XrResult xrCreateSession(XrInstance instance,
                                 const XrSessionCreateInfo* createInfo,
                                 XrSession* session) override {
            if (createInfo->type != XR_TYPE_SESSION_CREATE_INFO) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            TraceLoggingWrite(g_traceProvider,
                              "xrCreateSession",
                              TLXArg(instance, "Instance"),
                              TLArg((int)createInfo->systemId, "SystemId"),
                              TLArg(createInfo->createFlags, "CreateFlags"));

            const XrResult result = OpenXrApi::xrCreateSession(instance, createInfo, session);

            if (XR_SUCCEEDED(result)) {
                TraceLoggingWrite(g_traceProvider, "xrCreateSession", TLXArg(*session, "Session"));

                if (isSystemHandled(createInfo->systemId)) {
                    // Applications that do not use our views must not see our work on their device.
                    const bool needRendering = isRenderingNeeded();

                    // Initialize the minimal resources for the rendering code.
                    const XrBaseInStructure* entry = reinterpret_cast<const XrBaseInStructure*>(createInfo->next);
                    while (entry) {
                        if (m_requestedD3D11 && entry->type == XR_TYPE_GRAPHICS_BINDING_D3D11_KHR) {
                            const XrGraphicsBindingD3D11KHR* d3dBindings =
                                reinterpret_cast<const XrGraphicsBindingD3D11KHR*>(entry);
#ifndef LAYER_EMBED
                            m_createAppGpuTimer = [device = ComPtr<ID3D11Device>(d3dBindings->device)] {
                                return D3D11GpuTimer::Create(device.Get());
                            };
#endif
                            if (!needRendering) {
                                Log("Session is using Direct3D 11\n");
                                break;
                            }

                            nvrhi::d3d11::DeviceDesc deviceDesc;
                            deviceDesc.messageCallback = &g_nvrhiMessageCallback;
                            ComPtr<ID3D11DeviceContext> context;
                            d3dBindings->device->GetImmediateContext(context.ReleaseAndGetAddressOf());
                            deviceDesc.context = context.Get();
                            m_applicationDevice = nvrhi::d3d11::createDevice(deviceDesc);
                            initializeD3D11LayerContext(d3dBindings->device);
                            Log("Session is using Direct3D 11\n");
                            m_isSupportedGraphicsApi = true;
                            break;
                        }
#ifdef _WIN64
                        if (m_requestedD3D12 && entry->type == XR_TYPE_GRAPHICS_BINDING_D3D12_KHR) {
                            const XrGraphicsBindingD3D12KHR* d3dBindings =
                                reinterpret_cast<const XrGraphicsBindingD3D12KHR*>(entry);
#ifndef LAYER_EMBED
                            m_createAppGpuTimer = [device = ComPtr<ID3D12Device>(d3dBindings->device),
                                                   queue = ComPtr<ID3D12CommandQueue>(d3dBindings->queue)] {
                                return D3D12GpuTimer::Create(device.Get(), queue.Get());
                            };
#endif
                            if (!needRendering) {
                                Log("Session is using Direct3D 12\n");
                                break;
                            }

                            // The layer submits its work on the application's queue, which orders it after the
                            // application's rendering and before the runtime consumes the swapchain images.
                            nvrhi::d3d12::DeviceDesc deviceDesc;
                            deviceDesc.errorCB = &g_nvrhiMessageCallback;
                            deviceDesc.pDevice = d3dBindings->device;
                            deviceDesc.pGraphicsCommandQueue = d3dBindings->queue;
                            // The application and the runtime use the legacy resource states for the swapchain images.
                            deviceDesc.enableEnhancedBarriers = false;
                            m_applicationDevice = nvrhi::d3d12::createDevice(deviceDesc);
                            Log("Session is using Direct3D 12\n");
                            m_isSupportedGraphicsApi = true;
                            break;
                        }
                        if (m_requestedVulkan && entry->type == XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR) {
                            const XrGraphicsBindingVulkan2KHR* vkBindings =
                                reinterpret_cast<const XrGraphicsBindingVulkan2KHR*>(entry);
                            if (!needRendering) {
#ifndef LAYER_EMBED
                                m_createAppGpuTimer = [binding = *vkBindings]() -> std::unique_ptr<IGpuTimer> {
                                    // Without our rendering, the dispatcher is not initialized yet.
                                    const auto getInstanceProcAddr = vulkan::getLoaderInstanceProcAddr();
                                    if (!getInstanceProcAddr) {
                                        return {};
                                    }
                                    auto& dispatcher = VULKAN_HPP_DEFAULT_DISPATCHER;
                                    dispatcher.init(binding.instance, getInstanceProcAddr);
                                    dispatcher.init(binding.instance,
                                                    getInstanceProcAddr,
                                                    binding.device,
                                                    dispatcher.vkGetDeviceProcAddr);
                                    return VulkanGpuTimer::Create(binding);
                                };
#endif
                                Log("Session is using Vulkan\n");
                                break;
                            }

                            // With XR_KHR_vulkan_enable, the application creates the device. We cannot enable the
                            // features needed by NVRHI, but fortunately drivers seem to be lenient as long as we
                            // enabled the extensions. This will cause validation layer warnings, but that is
                            // unavoidable :(
                            const bool isOurDevice = m_vulkanDevice && vkBindings->device == m_vulkanDevice;
                            const auto getInstanceProcAddr =
                                isOurDevice ? m_vulkanGetInstanceProcAddr : vulkan::getLoaderInstanceProcAddr();
                            if (!isOurDevice &&
                                (!getInstanceProcAddr ||
                                 !vulkan::supportsRequiredFeatures(
                                     vkBindings->instance, getInstanceProcAddr, vkBindings->physicalDevice))) {
                                Log("Vulkan device does not support the necessary features\n");
                                break;
                            }

                            auto& dispatcher = VULKAN_HPP_DEFAULT_DISPATCHER;
                            dispatcher.init(vkBindings->instance, getInstanceProcAddr);
                            dispatcher.init(vkBindings->instance,
                                            getInstanceProcAddr,
                                            vkBindings->device,
                                            dispatcher.vkGetDeviceProcAddr);
                            if (!dispatcher.vkCmdBeginRendering || !dispatcher.vkCmdEndRendering ||
                                !dispatcher.vkCmdPipelineBarrier2 || !dispatcher.vkGetSemaphoreCounterValue ||
                                !dispatcher.vkWaitSemaphores) {
                                Log("Vulkan device does not have the necessary extensions\n");
                                break;
                            }

                            // The layer submits its work on the application's queue, which orders it after the
                            // application's rendering and before the runtime consumes the swapchain images.
                            nvrhi::vulkan::DeviceDesc deviceDesc{};
                            deviceDesc.errorCB = &g_nvrhiMessageCallback;
                            deviceDesc.instance = vkBindings->instance;
                            deviceDesc.physicalDevice = vkBindings->physicalDevice;
                            deviceDesc.device = vkBindings->device;
                            dispatcher.vkGetDeviceQueue(vkBindings->device,
                                                        vkBindings->queueFamilyIndex,
                                                        vkBindings->queueIndex,
                                                        &deviceDesc.graphicsQueue);
                            deviceDesc.graphicsQueueIndex = vkBindings->queueFamilyIndex;
                            m_applicationDevice = nvrhi::vulkan::createDevice(deviceDesc);
#ifndef LAYER_EMBED
                            m_createAppGpuTimer = [binding = *vkBindings] { return VulkanGpuTimer::Create(binding); };
#endif
                            Log("Session is using Vulkan\n");
                            m_isSupportedGraphicsApi = true;
                            break;
                        }
#endif
                        entry = entry->next;
                    }

#ifndef LAYER_EMBED
                    // For statistics.
                    m_appFrameCpuTimer = std::make_unique<CpuTimer>();
                    m_appRenderCpuTimer = std::make_unique<CpuTimer>();
#endif
                    if (!m_isSupportedGraphicsApi && needRendering) {
                        Log("Session is using an unsupported graphics API\n");
                    }

                    // Initialize the resources for the eye tracker.
                    if (m_trackerType != Tracker::None) {
                        switch (m_trackerType) {
                        case Tracker::EyeGazeInteraction:
                            initializeEyeGazeInteraction(*session);
                            break;
                        }

                        XrReferenceSpaceCreateInfo spaceCreateInfo{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
                        spaceCreateInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
                        spaceCreateInfo.poseInReferenceSpace = Pose::Identity();
                        CHECK_XRCMD(OpenXrApi::xrCreateReferenceSpace(*session, &spaceCreateInfo, &m_viewSpace));
                    }

                    m_needPollEvent = m_needAttachActionSets = m_needSyncActions = true;

                    m_session = *session;
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrDestroySession
        XrResult xrDestroySession(XrSession session) override {
            TraceLoggingWrite(g_traceProvider, "xrDestroySession", TLXArg(session, "Session"));

#if !defined(LAYER_EMBED) && defined(_WIN64)
            if (isSessionHandled(session) && m_useUnityFocusViews) {
                m_unityDisplay->disableFocusViews();
                m_useUnityFocusViews = false;
            }
#endif

#ifndef LAYER_EMBED
            // Wait for deferred frames to finish before teardown.
            if (isSessionHandled(session) && m_asyncWaitPromise.valid()) {
                TraceLocalActivity(local);

                TraceLoggingWriteStart(local, "xrDestroySession_AsyncWaitNow");
                const bool ready = m_asyncWaitPromise.wait_for(5s) == std::future_status::ready;
                TraceLoggingWriteStop(local, "xrDestroySession_AsyncWaitNow", TLArg(ready, "Ready"));

                m_asyncWaitPromise = {};
            }
            if (isSessionHandled(session)) {
                m_appFramesInFlight = 0;
                m_realWaitsNotBegun = 0;
                m_isFrameBegun = false;
            }
#endif

            // Wait for the layer's GPU work to complete before its resources (and the swapchains) are released.
            if (isSessionHandled(session) && m_applicationDevice) {
                m_applicationDevice->waitForIdle();
            }

            const XrResult result = OpenXrApi::xrDestroySession(session);

            if (XR_SUCCEEDED(result)) {
                if (isSessionHandled(session)) {
#ifndef LAYER_EMBED
                    for (uint32_t i = 0; i < std::size(m_compositionTimer); i++) {
                        m_compositionTimer[i].Reset();
                        m_compositionTimerInFlight[i] = false;
                    }
                    m_appFrameCpuTimer.reset();
                    m_appRenderCpuTimer.reset();
                    for (auto& timer : m_appGpuTimer) {
                        timer.reset();
                    }
                    m_createAppGpuTimer = nullptr;
                    m_pendingVisibilityMaskEvents.clear();
                    m_isAppGpuTimerRunning = false;
                    m_appFrameBeginTime.reset();
#endif
                    m_commandList.Reset();
                    m_d3d11ContextState.Reset();
                    m_linearClampSampler.Reset();
                    m_projectionRenderState = {};
                    m_projectionVSConstants.Reset();
                    m_projectionPSConstants.Reset();
                    m_projectionVS.Reset();
                    m_projectionPS.Reset();
                    m_projectionBindingLayout.Reset();
                    m_projectionPSO.Reset();
                    m_blankTexture.Reset();
                    m_depthProbeConstants.Reset();
                    m_depthProbePS.Reset();
                    m_depthProbeBindingLayout.Reset();
                    m_depthProbePSO.Reset();
                    m_depthProbeTarget.Reset();
                    m_depthProbeFramebuffer.Reset();
                    for (auto& probe : m_depthProbes) {
                        probe = {};
                    }
                    m_convergenceDiopters = DefaultConvergenceDiopters;
                    m_lastDepthProbeTime = 0;

                    // The swapchains hold resources from the device.
                    m_swapchains.clear();
                    for (auto& focusSwapchain : m_unityFocusSwapchains) {
                        focusSwapchain = {};
                    }

                    m_applicationDevice.Reset();
                    m_d3d11RenderContext.Reset();

                    m_gazeSpaces.clear();

                    m_quadViewsSignal.set(false);

                    m_session = XR_NULL_HANDLE;
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrBeginSession
        XrResult xrBeginSession(XrSession session, const XrSessionBeginInfo* beginInfo) override {
            if (beginInfo->type != XR_TYPE_SESSION_BEGIN_INFO) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            TraceLoggingWrite(
                g_traceProvider,
                "xrBeginSession",
                TLXArg(session, "Session"),
                TLArg(xr::ToCString(beginInfo->primaryViewConfigurationType), "PrimaryViewConfigurationType"));

            // We will implement quad views on top of stereo.
            XrSessionBeginInfo chainBeginInfo = *beginInfo;
            if (isSessionHandled(session) && m_requestedQuadViews &&
                beginInfo->primaryViewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO) {
                // The concept of enumerating view configuration types and graphics API are decoupled.
                // We try to fail as gracefully as possible when we cannot support the configuration.
                if (!m_isSupportedGraphicsApi) {
                    ErrorLog("Session is using an unsupported graphics API\n");
                    return XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
                }

                Log("Session is using quad views\n");
                m_useQuadViews = true;
                chainBeginInfo.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
            } else {
                // The concept of enumerating view configuration types and graphics API are decoupled.
                // We try to fail as gracefully as possible when we cannot support the configuration.
                if (m_useFovTangent && !m_isSupportedGraphicsApi) {
                    ErrorLog("Session is using an unsupported graphics API\n");
                    return XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
                }

                Log("Session is not using quad views\n");
                if (isSessionHandled(session)) {
                    m_useQuadViews = false;
                }
            }

            if (isSessionHandled(session)) {
                // Must be done first, because we submit frames ourselves below.
                m_quadViewsSignal.set(m_useQuadViews || (m_applicationDevice && canUseUnityFocusViews()));
            }

            const XrResult result = OpenXrApi::xrBeginSession(session, &chainBeginInfo);

            if (XR_SUCCEEDED(result)) {
                if (isSessionHandled(session)) {
                    // Applications that do not use our views must see their frames untouched.
                    const bool needFovTables = isRenderingNeeded();

                    // Make sure we have the prerequisite data to compute the views in subsequent calls.
                    if (needFovTables) {
                        populateFovTables(m_systemId, session);
                    }

#if !defined(LAYER_EMBED) && defined(_WIN64)
                    m_useUnityFocusViews = !m_useQuadViews && m_applicationDevice && canUseUnityFocusViews();
                    if (m_useUnityFocusViews) {
                        Log("Session is using Unity focus views\n");
                        m_unityDisplay->enableFocusViews(
                            {m_cachedEyeFov[xr::QuadView::FocusLeft], m_cachedEyeFov[xr::QuadView::FocusRight]},
                            getUnityFocusResolution(m_fullFovResolution));
                    }
#endif

#ifndef LAYER_EMBED
                    m_applicationPublisher.setViewConfiguration(m_useQuadViews || m_useUnityFocusViews
                                                                    ? ipc::ViewConfiguration::QuadViews
                                                                    : ipc::ViewConfiguration::Stereo,
                                                                m_stereoView);
#endif

                    if (m_useQuadViews || m_useUnityFocusViews) {
                        if (m_smoothenFocusViewEdges) {
                            Log(fmt::format("Edge smoothing: {:.2f}\n", m_smoothenFocusViewEdges));
                        } else {
                            Log("Edge smoothing: Disabled\n");
                        }
                        if (m_sharpenFocusView) {
                            Log(fmt::format("Sharpening: {:.2f}\n", m_sharpenFocusView));
                        } else {
                            Log("Sharpening: Disabled\n");
                        }
#ifndef LAYER_EMBED
                        Log(fmt::format("Turbo: {}\n", m_useTurboMode ? "Enabled" : "Disabled"));
#endif
                    }

                    m_lastGoodEyeTrackingData = std::chrono::steady_clock::now();
                    m_lastGoodEyeGaze.reset();
                    m_loggedEyeTrackingWarning = false;
                    m_framesElapsed = 0;

                    // HACK: The Oculus runtime hangs upon the first xrWaitFrame() following a session restart. Add a
                    // call to unblock their state machine.
                    if (needFovTables) {
                        TraceLocalActivity(local);
                        TraceLoggingWriteStart(local, "xrBeginSession_StaleBeginFrame");
                        const XrResult result2 = OpenXrApi::xrBeginFrame(session, nullptr);

                        // Never leave a frame open, or the application's first frame would be discarded.
                        XrResult result3 = XR_SUCCESS;
                        if (XR_SUCCEEDED(result2)) {
                            result3 = endEmptyFrame(session, std::max(m_waitedFrameTime, (XrTime)1));
                        }
                        TraceLoggingWriteStop(local,
                                              "xrBeginSession_StaleBeginFrame",
                                              TLArg(xr::ToCString(result2), "Result"),
                                              TLArg(xr::ToCString(result3), "EndFrameResult"));
                    }
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrAttachSessionActionSets
        XrResult xrAttachSessionActionSets(XrSession session, const XrSessionActionSetsAttachInfo* attachInfo) {
            if (attachInfo->type != XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            TraceLoggingWrite(g_traceProvider, "xrAttachSessionActionSets", TLXArg(session, "Session"));
            for (uint32_t i = 0; i < attachInfo->countActionSets; i++) {
                TraceLoggingWrite(
                    g_traceProvider, "xrAttachSessionActionSets", TLXArg(attachInfo->actionSets[i], "ActionSet"));
            }

            XrSessionActionSetsAttachInfo chainAttachInfo = *attachInfo;
            std::vector<XrActionSet> actionSets;
            if (isSessionHandled(session) && m_eyeTrackerActionSet != XR_NULL_HANDLE) {
                // Suggest the bindings for the eye tracker. A suggestion replaces the previous one for the profile, so
                // include the application's own bindings. Applications cannot suggest bindings once attached.
                XrActionSuggestedBinding binding;
                binding.action = m_eyeGazeAction;
                CHECK_XRCMD(
                    OpenXrApi::xrStringToPath(GetXrInstance(), "/user/eyes_ext/input/gaze_ext/pose", &binding.binding));
                std::vector<XrActionSuggestedBinding> bindings = m_appEyeGazeBindings;
                bindings.push_back(binding);

                XrInteractionProfileSuggestedBinding suggestedBindings{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING,
                                                                       nullptr};
                suggestedBindings.interactionProfile = getEyeGazeProfilePath();
                suggestedBindings.suggestedBindings = bindings.data();
                suggestedBindings.countSuggestedBindings = (uint32_t)bindings.size();
                const XrResult suggestResult =
                    OpenXrApi::xrSuggestInteractionProfileBindings(GetXrInstance(), &suggestedBindings);
                TraceLoggingWrite(g_traceProvider,
                                  "EyeGazeInteraction_SuggestBindings",
                                  TLArg(m_appEyeGazeBindings.size(), "ApplicationBindings"),
                                  TLArg(xr::ToCString(suggestResult), "Result"));
                CHECK_XRCMD(suggestResult);

                // Inject our actionset.
                actionSets.assign(chainAttachInfo.actionSets,
                                  chainAttachInfo.actionSets + chainAttachInfo.countActionSets);
                actionSets.push_back(m_eyeTrackerActionSet);
                TraceLoggingWrite(
                    g_traceProvider, "xrAttachSessionActionSets", TLXArg(m_eyeTrackerActionSet, "EyeTrackerActionSet"));

                chainAttachInfo.actionSets = actionSets.data();
                chainAttachInfo.countActionSets = static_cast<uint32_t>(actionSets.size());
            }

            const XrResult result = OpenXrApi::xrAttachSessionActionSets(session, &chainAttachInfo);

            m_needAttachActionSets = false;

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrSuggestInteractionProfileBindings
        XrResult xrSuggestInteractionProfileBindings(
            XrInstance instance, const XrInteractionProfileSuggestedBinding* suggestedBindings) override {
            if (suggestedBindings->type != XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            TraceLoggingWrite(g_traceProvider,
                              "xrSuggestInteractionProfileBindings",
                              TLXArg(instance, "Instance"),
                              TLArg(suggestedBindings->interactionProfile, "InteractionProfile"),
                              TLArg(suggestedBindings->countSuggestedBindings, "CountSuggestedBindings"));

            const XrResult result = OpenXrApi::xrSuggestInteractionProfileBindings(instance, suggestedBindings);

            // Remember the application's eye gaze bindings, to suggest them again with ours.
            if (XR_SUCCEEDED(result) && instance == GetXrInstance() &&
                suggestedBindings->interactionProfile == getEyeGazeProfilePath()) {
                m_appEyeGazeBindings.assign(suggestedBindings->suggestedBindings,
                                            suggestedBindings->suggestedBindings +
                                                suggestedBindings->countSuggestedBindings);
            }

            TraceLoggingWrite(
                g_traceProvider, "xrSuggestInteractionProfileBindings", TLArg(xr::ToCString(result), "Result"));

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrLocateViews
        XrResult xrLocateViews(XrSession session,
                               const XrViewLocateInfo* viewLocateInfo,
                               XrViewState* viewState,
                               uint32_t viewCapacityInput,
                               uint32_t* viewCountOutput,
                               XrView* views) override {
            if (viewLocateInfo->type != XR_TYPE_VIEW_LOCATE_INFO) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            TraceLoggingWrite(g_traceProvider,
                              "xrLocateViews",
                              TLXArg(session, "Session"),
                              TLArg(xr::ToCString(viewLocateInfo->viewConfigurationType), "ViewConfigurationType"),
                              TLArg(viewLocateInfo->displayTime, "DisplayTime"),
                              TLXArg(viewLocateInfo->space, "Space"),
                              TLArg(viewCapacityInput, "ViewCapacityInput"));

            XrResult result = XR_ERROR_RUNTIME_FAILURE;
            if (isSessionHandled(session)) {
                // Quirk for Unity: the session may begin with stereo even though the application then uses quad views.
                if (!m_useQuadViews && m_requestedQuadViews && m_isSupportedGraphicsApi &&
                    viewLocateInfo->viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO) {
                    Log("Session began with stereo but is using quad views\n");
                    m_useQuadViews = true;
                    m_quadViewsSignal.set(true);
#ifndef LAYER_EMBED
                    m_applicationPublisher.setViewConfiguration(ipc::ViewConfiguration::QuadViews, m_stereoView);
#endif
                }

                if ((m_useQuadViews &&
                     viewLocateInfo->viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO) ||
                    (m_useFovTangent &&
                     viewLocateInfo->viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO)) {
                    const uint32_t viewCount =
                        viewLocateInfo->viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO
                            ? xr::StereoView::Count
                            : xr::QuadView::Count;

                    XrViewLocateInfo chainViewLocateInfo = *viewLocateInfo;
                    chainViewLocateInfo.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;

                    if (viewCapacityInput) {
                        if (viewCapacityInput >= viewCount) {
                            result = OpenXrApi::xrLocateViews(session,
                                                              &chainViewLocateInfo,
                                                              viewState,
                                                              xr::StereoView::Count,
                                                              viewCountOutput,
                                                              views);
                        } else {
                            result = XR_ERROR_SIZE_INSUFFICIENT;
                        }

                        if (XR_SUCCEEDED(result)) {
                            *viewCountOutput = viewCount;

                            for (uint32_t i = 0; i < *viewCountOutput; i++) {
                                if (views[i].type != XR_TYPE_VIEW) {
                                    return XR_ERROR_VALIDATION_FAILURE;
                                }
                            }

                            if (viewState->viewStateFlags &
                                (XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT)) {
                                // Override default to specify whether foveated rendering is desired when the
                                // application does not specify.
                                bool foveatedRenderingActive =
                                    m_trackerType != Tracker::None && m_preferFoveatedRendering;

                                if (m_requestedFoveatedRendering) {
                                    const XrViewLocateFoveatedRenderingVARJO* foveatedLocate =
                                        reinterpret_cast<const XrViewLocateFoveatedRenderingVARJO*>(
                                            viewLocateInfo->next);
                                    while (foveatedLocate) {
                                        if (foveatedLocate->type == XR_TYPE_VIEW_LOCATE_FOVEATED_RENDERING_VARJO) {
                                            foveatedRenderingActive = foveatedLocate->foveatedRenderingActive;
                                            break;
                                        }
                                        foveatedLocate = reinterpret_cast<const XrViewLocateFoveatedRenderingVARJO*>(
                                            foveatedLocate->next);
                                    }

                                    TraceLoggingWrite(g_traceProvider,
                                                      "xrLocateViews",
                                                      TLArg(foveatedRenderingActive, "FoveatedRenderingActive"));
                                }

#ifndef LAYER_EMBED
                                // Ignore whether the gaze is valid, which changes when removing the headset.
                                if (viewLocateInfo->viewConfigurationType ==
                                    XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO) {
                                    m_applicationPublisher.setEyeTrackingActive(m_trackerType != Tracker::None &&
                                                                                foveatedRenderingActive);
                                }
#endif

                                // Query the eye tracker if needed.
                                bool isGazeValid = false;
                                XrVector3f gazeUnitVector{};
                                if (foveatedRenderingActive) {
                                    isGazeValid = getEyeGaze(
                                        viewLocateInfo->displayTime, false /* getStateOnly */, gazeUnitVector);
                                }

                                // Set up the focus view or FOV tangent.
                                for (uint32_t i = viewLocateInfo->viewConfigurationType ==
                                                          XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO
                                                      ? 0
                                                      : xr::StereoView::Count;
                                     i < *viewCountOutput;
                                     i++) {
                                    const uint32_t stereoViewIndex = viewLocateInfo->viewConfigurationType ==
                                                                             XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO
                                                                         ? i
                                                                         : (i - xr::StereoView::Count);

                                    views[i].pose = views[stereoViewIndex].pose;

                                    views[i].fov = computeFocusFov(
                                        stereoViewIndex, views[stereoViewIndex].fov, isGazeValid, gazeUnitVector);

                                    if (m_needFovSignQuirk) {
                                        views[i].fov.angleLeft = std::min(views[i].fov.angleLeft, 0.f);
                                        views[i].fov.angleDown = std::min(views[i].fov.angleDown, 0.f);
                                    }
                                }

#ifndef LAYER_EMBED
                                // Quirk for DCS World: the application does not pass the correct FOV for the focus
                                // views in xrEndFrame(). We must keep track of the correct values for each frame.
                                if (m_useQuadViews && m_needFocusFovCorrectionQuirk) {
                                    TraceLocalActivity(local);
                                    TraceLoggingWriteStart(local, "xrLocateViews_StoreFovForQuirk");
                                    std::unique_lock lock(m_focusFovMutex);

                                    m_focusFovForDisplayTime.insert_or_assign(
                                        viewLocateInfo->displayTime,
                                        std::make_pair(views[xr::QuadView::FocusLeft].fov,
                                                       views[xr::QuadView::FocusRight].fov));
                                    TraceLoggingWriteStop(local, "xrLocateViews_StoreFovForQuirk");
                                }
#endif
                            }
                        }
                    } else {
                        result = OpenXrApi::xrLocateViews(
                            session, &chainViewLocateInfo, viewState, 0, viewCountOutput, nullptr);
                        if (XR_SUCCEEDED(result)) {
                            *viewCountOutput = viewCount;
                        }
                    }
                } else {
                    result = OpenXrApi::xrLocateViews(
                        session, viewLocateInfo, viewState, viewCapacityInput, viewCountOutput, views);
#if !defined(LAYER_EMBED) && defined(_WIN64)
                    if (XR_SUCCEEDED(result) && m_useUnityFocusViews &&
                        viewLocateInfo->viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO &&
                        viewCapacityInput >= xr::StereoView::Count &&
                        (viewState->viewStateFlags &
                         (XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT))) {
                        updateUnityFocusFov(viewLocateInfo->displayTime, views);
                    }
#endif
                }
            } else {
                result = OpenXrApi::xrLocateViews(
                    session, viewLocateInfo, viewState, viewCapacityInput, viewCountOutput, views);
            }

            if (XR_SUCCEEDED(result)) {
                TraceLoggingWrite(g_traceProvider, "xrLocateViews", TLArg(*viewCountOutput, "ViewCountOutput"));

                if (viewCapacityInput && views) {
                    for (uint32_t i = 0; i < *viewCountOutput; i++) {
                        TraceLoggingWrite(g_traceProvider,
                                          "xrLocateViews",
                                          TLArg(i, "ViewIndex"),
                                          TLArg(xr::ToString(views[i].pose).c_str(), "Pose"),
                                          TLArg(xr::ToString(views[i].fov).c_str(), "Fov"));
                    }
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrCreateSwapchain
        XrResult xrCreateSwapchain(XrSession session,
                                   const XrSwapchainCreateInfo* createInfo,
                                   XrSwapchain* swapchain) override {
            if (createInfo->type != XR_TYPE_SWAPCHAIN_CREATE_INFO) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            TraceLoggingWrite(g_traceProvider,
                              "xrCreateSwapchain",
                              TLXArg(session, "Session"),
                              TLArg(createInfo->arraySize, "ArraySize"),
                              TLArg(createInfo->width, "Width"),
                              TLArg(createInfo->height, "Height"),
                              TLArg(createInfo->createFlags, "CreateFlags"),
                              TLArg(createInfo->format, "Format"),
                              TLArg(createInfo->faceCount, "FaceCount"),
                              TLArg(createInfo->mipCount, "MipCount"),
                              TLArg(createInfo->sampleCount, "SampleCount"),
                              TLArg(createInfo->usageFlags, "UsageFlags"));

            const bool isDepth = createInfo->usageFlags & XR_SWAPCHAIN_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
            XrSwapchainCreateInfo chainCreateInfo = *createInfo;
            if (isSessionHandled(session) && m_applicationDevice &&
                m_applicationDevice->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN && !isDepth) {
                // Vulkan requires this in order to copy from the swapchain.
                chainCreateInfo.usageFlags |= XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT;
            }
            if (isSessionHandled(session) && isDepth && m_requestedDepthSubmission) {
                // The depth probe samples the depth buffer.
                chainCreateInfo.usageFlags |= XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
            }

            XrResult result = OpenXrApi::xrCreateSwapchain(session, &chainCreateInfo, swapchain);
            if (XR_FAILED(result) && isDepth && chainCreateInfo.usageFlags != createInfo->usageFlags) {
                chainCreateInfo.usageFlags = createInfo->usageFlags;
                result = OpenXrApi::xrCreateSwapchain(session, &chainCreateInfo, swapchain);
            }

            if (XR_SUCCEEDED(result)) {
                TraceLoggingWrite(g_traceProvider, "xrCreateSwapchain", TLXArg(*swapchain, "Swapchain"));

                if (isSessionHandled(session)) {
                    std::unique_lock lock(m_swapchainsMutex);
                    Swapchain newEntry{};
                    newEntry.createInfo = *createInfo;
                    // The chained structures are only valid during this call.
                    newEntry.createInfo.next = nullptr;
                    if (isDepth) {
                        newEntry.createInfo.usageFlags = chainCreateInfo.usageFlags;
                    }
                    m_swapchains.insert_or_assign(*swapchain, std::move(newEntry));
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrDestroySwapchain
        XrResult xrDestroySwapchain(XrSwapchain swapchain) override {
            TraceLoggingWrite(g_traceProvider, "xrDestroySwapchain", TLXArg(swapchain, "Swapchain"));

#ifndef LAYER_EMBED
            // In Turbo Mode, make sure there is no pending frame that may potentially hold onto the swapchain.
            {
                std::unique_lock lock(m_frameMutex);

                if (m_asyncWaitPromise.valid()) {
                    TraceLocalActivity(local);

                    TraceLoggingWriteStart(local, "xrDestroySwapchain_AsyncWaitNow");
                    m_asyncWaitPromise.wait();
                    TraceLoggingWriteStop(local, "xrDestroySwapchain_AsyncWaitNow");
                }
            }
#endif

            if (m_applicationDevice && m_applicationDevice->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN) {
                // Vulkan does not keep the images alive until the layer's GPU work completes.
                const nvrhi::EventQueryHandle query = m_applicationDevice->createEventQuery();
                m_applicationDevice->setEventQuery(query, nvrhi::CommandQueue::Graphics);
                m_applicationDevice->waitEventQuery(query);
            }

            const XrResult result = OpenXrApi::xrDestroySwapchain(swapchain);

            if (XR_SUCCEEDED(result)) {
                std::unique_lock lock(m_swapchainsMutex);

                auto it = m_swapchains.find(swapchain);
                if (it != m_swapchains.end()) {
                    Swapchain& entry = it->second;
                    for (uint32_t i = 0; i < xr::StereoView::Count; i++) {
                        if (entry.fullFovSwapchain[i] != XR_NULL_HANDLE) {
                            OpenXrApi::xrDestroySwapchain(entry.fullFovSwapchain[i]);
                        }
                    }
                    m_swapchains.erase(it);
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrAcquireSwapchainImage
        XrResult xrAcquireSwapchainImage(XrSwapchain swapchain,
                                         const XrSwapchainImageAcquireInfo* acquireInfo,
                                         uint32_t* index) override {
            TraceLoggingWrite(g_traceProvider, "xrAcquireSwapchainImage", TLXArg(swapchain, "Swapchain"));

            if (needComposition() && m_needDeferredSwapchainReleaseQuirk) {
                std::unique_lock lock(m_swapchainsMutex);

                auto it = m_swapchains.find(swapchain);
                if (it != m_swapchains.end()) {
                    if (it->second.deferredRelease) {
                        // Release the previous image before acquiring a new one.
                        TraceLoggingWrite(g_traceProvider,
                                          "xrAcquireSwapchainImage_DeferredSwapchainRelease",
                                          TLXArg(swapchain, "Swapchain"));
                        CHECK_XRCMD(OpenXrApi::xrReleaseSwapchainImage(swapchain, nullptr));
                        it->second.deferredRelease = false;
                    }
                }
            }

            const XrResult result = OpenXrApi::xrAcquireSwapchainImage(swapchain, acquireInfo, index);

            if (XR_SUCCEEDED(result)) {
                TraceLoggingWrite(g_traceProvider, "xrAcquireSwapchainImage", TLArg(*index, "Index"));

                std::unique_lock lock(m_swapchainsMutex);

                auto it = m_swapchains.find(swapchain);
                if (it != m_swapchains.end()) {
                    Swapchain& entry = it->second;
                    entry.acquiredIndex.push_back(*index);
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrReleaseSwapchainImage
        XrResult xrReleaseSwapchainImage(XrSwapchain swapchain,
                                         const XrSwapchainImageReleaseInfo* releaseInfo) override {
            TraceLoggingWrite(g_traceProvider, "xrReleaseSwapchainImage", TLXArg(swapchain, "Swapchain"));

            bool deferRelease = false;
            if (needComposition() && m_needDeferredSwapchainReleaseQuirk) {
                std::unique_lock lock(m_swapchainsMutex);

                auto it = m_swapchains.find(swapchain);
                if (it != m_swapchains.end()) {
                    // Defer release to ensure that xrEndFrame() can sample the image written by the application.
                    deferRelease = it->second.deferredRelease = true;
                }
            }

            XrResult result = XR_ERROR_RUNTIME_FAILURE;
            if (!deferRelease) {
                result = OpenXrApi::xrReleaseSwapchainImage(swapchain, releaseInfo);
            } else {
                TraceLoggingWrite(g_traceProvider, "xrReleaseSwapchainImage_Defer");
                result = XR_SUCCESS;
            }

            if (XR_SUCCEEDED(result)) {
                std::unique_lock lock(m_swapchainsMutex);

                auto it = m_swapchains.find(swapchain);
                if (it != m_swapchains.end()) {
                    Swapchain& entry = it->second;
                    entry.lastReleasedIndex = entry.acquiredIndex.front();
                    entry.acquiredIndex.pop_front();
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrWaitFrame
        XrResult xrWaitFrame(XrSession session,
                             const XrFrameWaitInfo* frameWaitInfo,
                             XrFrameState* frameState) override {
            TraceLoggingWrite(g_traceProvider, "xrWaitFrame", TLXArg(session, "Session"));

            XrResult result = XR_ERROR_RUNTIME_FAILURE;

            if (isSessionHandled(session)) {
                {
                    std::unique_lock lock(m_frameMutex);

#ifndef LAYER_EMBED
                    // Roundup frame statistics.
                    if (IsTraceEnabled() && m_appFrameCpuTimer) {
                        m_appFrameCpuTimer->stop();

                        TraceLoggingWrite(g_traceProvider,
                                          "AppStatistics",
                                          TLArg(m_frameTimes.size(), "Fps"),
                                          TLArg(m_appFrameCpuTimer->query(), "AppCpuTime"),
                                          TLArg(m_lastAppRenderCpuTime, "RenderCpuTime"));
                    }

                    if (m_asyncWaitPromise.valid()) {
                        // In Turbo mode, we accept pipelining of exactly one frame.
                        const bool isAsyncWaitFrame = !m_asyncWaitPolled;
                        m_appFramesInFlight++;
                        if (!isAsyncWaitFrame) {
                            TraceLocalActivity(local);

                            // On second frame poll, we must wait. Another thread may need to begin a frame for the
                            // wait to complete.
                            TraceLoggingWriteStart(local, "xrWaitFrame_AsyncWaitNow");
                            const auto asyncWait = m_asyncWaitPromise;
                            lock.unlock();
                            asyncWait.wait();
                            lock.lock();
                            TraceLoggingWriteStop(local, "xrWaitFrame_AsyncWaitNow");
                        }
                        m_asyncWaitPolled = true;

                        // In Turbo mode, we don't actually wait, we make up a predicted time.
                        bool isAsyncWaitCompleted;
                        {
                            std::unique_lock lock(m_asyncWaitMutex);

                            isAsyncWaitCompleted = m_asyncWaitCompleted;

                            // The background wait predicts its own frame, and the next one is one period later.
                            frameState->predictedDisplayTime =
                                m_lastPredictedDisplayTime +
                                (isAsyncWaitFrame && m_asyncWaitCompleted ? 0 : m_lastPredictedDisplayPeriod);
                            frameState->predictedDisplayPeriod = m_lastPredictedDisplayPeriod;
                        }
                        frameState->shouldRender = m_lastShouldRender ? XR_TRUE : XR_FALSE;

                        result = XR_SUCCESS;
                        TraceLoggingWrite(g_traceProvider,
                                          "xrWaitFrame_AsyncWaitMode",
                                          TLArg(isAsyncWaitFrame, "IsAsyncWaitFrame"),
                                          TLArg(isAsyncWaitCompleted, "AsyncWaitCompleted"),
                                          TLArg(m_appFramesInFlight, "AppFramesInFlight"),
                                          TLArg(m_realWaitsNotBegun, "RealWaitsNotBegun"));

                    } else
#endif
                    {
#ifndef LAYER_EMBED
                        {
                            std::unique_lock lock(m_asyncWaitMutex);
                            m_isRealWaitInProgress = true;
                        }
#endif
                        lock.unlock();
                        {
                            TraceLocalActivity(local);
                            TraceLoggingWriteStart(local, "xrWaitFrame_WaitFrame");
                            result = OpenXrApi::xrWaitFrame(session, frameWaitInfo, frameState);
                            TraceLoggingWriteStop(local, "xrWaitFrame_WaitFrame");
                        }
                        lock.lock();
#ifndef LAYER_EMBED
                        {
                            std::unique_lock lock(m_asyncWaitMutex);
                            m_isRealWaitInProgress = false;
                        }
                        m_realWaitDone.notify_all();
#endif

#ifndef LAYER_EMBED
                        if (XR_SUCCEEDED(result)) {
                            // We must always store those values to properly handle transitions into Turbo Mode.
                            m_lastPredictedDisplayTime = frameState->predictedDisplayTime;
                            m_lastPredictedDisplayPeriod = frameState->predictedDisplayPeriod;
                            m_lastShouldRender = frameState->shouldRender;
                            m_appFramesInFlight++;
                            m_realWaitsNotBegun++;
                        }
#endif
                    }
                }
            } else {
                result = OpenXrApi::xrWaitFrame(session, frameWaitInfo, frameState);
            }

            if (XR_SUCCEEDED(result)) {
                // Per OpenXR spec, the predicted display must increase monotonically.
                if (isSessionHandled(session) && (m_useQuadViews || m_useFovTangent)) {
                    frameState->predictedDisplayTime =
                        std::max(frameState->predictedDisplayTime, m_waitedFrameTime + 1);
                }

                TraceLoggingWrite(g_traceProvider,
                                  "xrWaitFrame",
                                  TLArg(!!frameState->shouldRender, "ShouldRender"),
                                  TLArg(frameState->predictedDisplayTime, "PredictedDisplayTime"),
                                  TLArg(frameState->predictedDisplayPeriod, "PredictedDisplayPeriod"));

                if (isSessionHandled(session)) {
                    // Record the predicted display time.
                    m_waitedFrameTime = frameState->predictedDisplayTime;

#ifndef LAYER_EMBED
                    // Start app timers.
                    {
                        std::unique_lock lock(m_frameMutex);

                        if (IsTraceEnabled() && m_appFrameCpuTimer) {
                            m_appFrameCpuTimer->start();
                        }
                    }
#endif
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrBeginFrame
        XrResult xrBeginFrame(XrSession session, const XrFrameBeginInfo* frameBeginInfo) override {
            TraceLoggingWrite(g_traceProvider, "xrBeginFrame", TLXArg(session, "Session"));

            XrResult result = XR_ERROR_RUNTIME_FAILURE;
            if (isSessionHandled(session)) {
                std::unique_lock lock(m_frameMutex);

#ifndef LAYER_EMBED
                if (m_asyncWaitPromise.valid() && !m_realWaitsNotBegun) {
                    // In turbo mode, we do nothing here.
                    TraceLoggingWrite(
                        g_traceProvider, "xrBeginFrame_AsyncWaitMode", TLArg(m_appFramesInFlight, "AppFramesInFlight"));
                    result = XR_SUCCESS;
                } else
#endif
                {
                    TraceLocalActivity(local);
                    TraceLoggingWriteStart(local, "xrBeginFrame_BeginFrame");
                    result = OpenXrApi::xrBeginFrame(session, frameBeginInfo);
                    TraceLoggingWriteStop(local, "xrBeginFrame_BeginFrame");
#ifndef LAYER_EMBED
                    if (XR_SUCCEEDED(result) && m_realWaitsNotBegun) {
                        m_realWaitsNotBegun--;
                        m_isFrameBegun = true;
                    }
                    TraceLoggingWrite(g_traceProvider,
                                      "xrBeginFrame_TurboState",
                                      TLArg(m_asyncWaitPromise.valid(), "AsyncWaitPending"),
                                      TLArg(m_appFramesInFlight, "AppFramesInFlight"),
                                      TLArg(m_realWaitsNotBegun, "RealWaitsNotBegun"),
                                      TLArg(m_isFrameBegun, "IsFrameBegun"));
#endif
                }
            } else {
                result = OpenXrApi::xrBeginFrame(session, frameBeginInfo);
            }

            if (XR_SUCCEEDED(result)) {
                if (isSessionHandled(session)) {
                    if ((m_useQuadViews || m_useUnityFocusViews) && m_trackerType == Tracker::EyeGazeInteraction) {
                        // Give the app 100 frames to tell us what it intends to do regarding the action system.
                        if (m_framesElapsed > 100) {
                            // Some applications may not advance the instance event state machine (via
                            // xrPollEvent()), which causes actions to always return an inactive state. Force
                            // xrPollEvent() here if needed.
                            if (m_needPollEvent) {
                                TraceLocalActivity(local);
                                TraceLoggingWriteStart(local, "xrBeginFrame_PollEvent");
                                XrEventDataBuffer buf{XR_TYPE_EVENT_DATA_BUFFER};
                                OpenXrApi::xrPollEvent(GetXrInstance(), &buf);
                                TraceLoggingWriteStop(local, "xrBeginFrame_PollEvent");
                            }

                            if (m_needAttachActionSets) {
                                // This will clear the m_needAttachActionSets flag.
                                TraceLocalActivity(local);
                                TraceLoggingWriteStart(local, "xrBeginFrame_AttachSessionActionSets");
                                XrSessionActionSetsAttachInfo attachInfo{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
                                CHECK_XRCMD(xrAttachSessionActionSets(session, &attachInfo));
                                TraceLoggingWriteStop(local, "xrBeginFrame_AttachSessionActionSets");
                            }

                            // If an application does not use motion controllers, it is not calling xrSyncActions().
                            // Make a call here in order to synchronize our action set.
                            if (m_needSyncActions) {
                                XrActionsSyncInfo syncInfo{XR_TYPE_ACTIONS_SYNC_INFO};
                                XrActiveActionSet actionSet{};
                                actionSet.actionSet = m_eyeTrackerActionSet;
                                syncInfo.activeActionSets = &actionSet;
                                syncInfo.countActiveActionSets = 1;
                                {
                                    TraceLocalActivity(local);
                                    TraceLoggingWriteStart(local, "xrBeginFrame_SyncActions");
                                    CHECK_XRCMD(OpenXrApi::xrSyncActions(session, &syncInfo));
                                    TraceLoggingWriteStop(local, "xrBeginFrame_SyncActions");
                                }
                            }
                        }
                    }

                    // Issue a warning if eye tracking was expected but does not seem functional.
                    if (m_trackerType != Tracker::None && !m_loggedEyeTrackingWarning &&
                        (std::chrono::steady_clock::now() - m_lastGoodEyeTrackingData).count() > 60'000'000'000) {
                        Log("No data received from the eye tracker in 60 seconds! Image quality may be "
                            "degraded.\n");
                        m_loggedEyeTrackingWarning = true;
                    }

#ifndef LAYER_EMBED
                    // Start app timers.
                    {
                        std::unique_lock lock(m_frameMutex);

                        if (IsTraceEnabled() && m_appFrameCpuTimer) {
                            m_appRenderCpuTimer->start();
                        }
                        beginPerformanceMeasurement();
                    }
#endif
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrEndFrame
        XrResult xrEndFrame(XrSession session, const XrFrameEndInfo* frameEndInfo) override {
            if (frameEndInfo->type != XR_TYPE_FRAME_END_INFO) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            TraceLoggingWrite(g_traceProvider,
                              "xrEndFrame",
                              TLXArg(session, "Session"),
                              TLArg(frameEndInfo->displayTime, "DisplayTime"),
                              TLArg(xr::ToCString(frameEndInfo->environmentBlendMode), "EnvironmentBlendMode"));

            if (isSessionHandled(session)) {
                std::unique_lock lock(m_frameMutex);

#ifndef LAYER_EMBED
                if (m_appFramesInFlight) {
                    m_appFramesInFlight--;
                }

                // Stop app timers.
                if (IsTraceEnabled() && m_appFrameCpuTimer) {
                    m_appRenderCpuTimer->stop();
                    m_lastAppRenderCpuTime = m_appRenderCpuTimer->query();
                }

                const auto now = std::chrono::steady_clock::now();
                endPerformanceMeasurement(now);

                m_frameTimes.push_back(now);
                while ((now - m_frameTimes.front()).count() >= 1'000'000'000) {
                    m_frameTimes.pop_front();
                }
#endif

                handleDebugKeys();
#ifndef LAYER_EMBED
                applyLiveSettings();
#endif
            }

            // We will allocate structures to pass to the real xrEndFrame().
            std::vector<XrCompositionLayerProjection> projectionAllocator;
            std::vector<std::array<XrCompositionLayerProjectionView, xr::StereoView::Count>> projectionViewAllocator;
            std::vector<const XrCompositionLayerBaseHeader*> layers;

            // Ensure pointers within the collections remain stable.
            projectionAllocator.reserve(frameEndInfo->layerCount);
            projectionViewAllocator.reserve(frameEndInfo->layerCount);

            XrFrameEndInfo chainFrameEndInfo = *frameEndInfo;

            XrResult result = XR_ERROR_RUNTIME_FAILURE;
            if (isSessionHandled(session)) {
                if (needComposition()) {
                    ComPtr<ID3DDeviceContextState> applicationContextState;
                    if (m_d3d11RenderContext) {
                        TraceLocalActivity(local);
                        TraceLoggingWriteStart(local, "xrEndFrame_SwapDeviceContextState");
                        // Save the application context state.
                        m_d3d11RenderContext->SwapDeviceContextState(m_d3d11ContextState.Get(),
                                                                     applicationContextState.ReleaseAndGetAddressOf());
                        m_d3d11RenderContext->ClearState();
                        TraceLoggingWriteStop(local, "xrEndFrame_SwapDeviceContextState");
                    }

                    // Restore the application context state upon leaving this scope.
                    auto scopeGuard = MakeScopeGuard([&] {
                        if (m_d3d11RenderContext) {
                            TraceLocalActivity(local);
                            TraceLoggingWriteStart(local, "xrEndFrame_SwapDeviceContextState");
                            m_d3d11RenderContext->SwapDeviceContextState(applicationContextState.Get(), nullptr);
                            TraceLoggingWriteStop(local, "xrEndFrame_SwapDeviceContextState");
                        }
                    });

                    std::set<XrSwapchain> swapchainsToRelease;
                    bool hasProbedDepth = false;

#if !defined(LAYER_EMBED) && defined(_WIN64)
                    unity::FocusView unityFocusViews[xr::StereoView::Count];
                    bool hasUnityFocusViews = m_useUnityFocusViews && m_unityDisplay->getFocusViews(unityFocusViews);
#endif

                    for (uint32_t i = 0; i < frameEndInfo->layerCount; i++) {
                        if (!frameEndInfo->layers[i]) {
                            return XR_ERROR_LAYER_INVALID;
                        }

                        if (frameEndInfo->layers[i]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
                            const XrCompositionLayerProjection* proj =
                                reinterpret_cast<const XrCompositionLayerProjection*>(frameEndInfo->layers[i]);

                            TraceLoggingWrite(g_traceProvider,
                                              "xrEndFrame_Layer",
                                              TLArg(xr::ToCString(proj->type), "Type"),
                                              TLArg(proj->layerFlags, "Flags"),
                                              TLXArg(proj->space, "Space"));

                            if (proj->viewCount != (m_useQuadViews ? xr::QuadView::Count : xr::StereoView::Count)) {
                                return XR_ERROR_VALIDATION_FAILURE;
                            }

#if !defined(LAYER_EMBED) && defined(_WIN64)
                            if (m_useUnityFocusViews) {
                                // Unity only renders the focus views for the first projection layer.
                                if (!std::exchange(hasUnityFocusViews, false)) {
                                    std::unique_lock lock(m_swapchainsMutex);
                                    for (auto& [handle, swapchain] : m_swapchains) {
                                        if (std::exchange(swapchain.deferredRelease, false)) {
                                            swapchainsToRelease.insert(handle);
                                        }
                                    }
                                    layers.push_back(frameEndInfo->layers[i]);
                                    continue;
                                }
                            }
#endif

                            projectionViewAllocator.push_back(
                                {proj->views[xr::StereoView::Left], proj->views[xr::StereoView::Right]});

                            for (uint32_t viewIndex = 0; viewIndex < xr::StereoView::Count; viewIndex++) {
                                if (m_useQuadViews) {
                                    for (uint32_t i = viewIndex; i < xr::QuadView::Count; i += xr::StereoView::Count) {
                                        TraceLoggingWrite(
                                            g_traceProvider,
                                            "xrEndFrame_View",
                                            TLArg("Color", "Type"),
                                            TLArg(i, "ViewIndex"),
                                            TLXArg(proj->views[i].subImage.swapchain, "Swapchain"),
                                            TLArg(proj->views[i].subImage.imageArrayIndex, "ImageArrayIndex"),
                                            TLArg(xr::ToString(proj->views[i].subImage.imageRect).c_str(), "ImageRect"),
                                            TLArg(xr::ToString(proj->views[i].pose).c_str(), "Pose"),
                                            TLArg(xr::ToString(proj->views[i].fov).c_str(), "Fov"));
                                    }
                                }

                                const uint32_t focusViewIndex =
                                    m_useQuadViews ? (viewIndex + xr::StereoView::Count) : viewIndex;

                                std::unique_lock lock(m_swapchainsMutex);

                                const auto it = m_swapchains.find(proj->views[viewIndex].subImage.swapchain);
                                const auto it2 = m_swapchains.find(proj->views[focusViewIndex].subImage.swapchain);
                                if (it == m_swapchains.end() || it2 == m_swapchains.end()) {
                                    return XR_ERROR_HANDLE_INVALID;
                                }

                                Swapchain& swapchainForStereoView = it->second;
#if !defined(LAYER_EMBED) && defined(_WIN64)
                                Swapchain& swapchainForFocusView =
                                    m_useUnityFocusViews ? m_unityFocusSwapchains[viewIndex] : it2->second;
#else
                                Swapchain& swapchainForFocusView = it2->second;
#endif

                                if (swapchainForStereoView.deferredRelease) {
                                    swapchainsToRelease.insert(proj->views[viewIndex].subImage.swapchain);
                                    swapchainForStereoView.deferredRelease = false;
                                }
                                if (swapchainForFocusView.deferredRelease) {
                                    swapchainsToRelease.insert(proj->views[focusViewIndex].subImage.swapchain);
                                    swapchainForFocusView.deferredRelease = false;
                                }

                                // Allocate a destination swapchain.
                                if (swapchainForStereoView.fullFovSwapchain[viewIndex] == XR_NULL_HANDLE) {
                                    const XrSwapchainCreateInfo createInfo =
                                        getFullFovSwapchainCreateInfo(swapchainForStereoView);
                                    TraceLoggingWrite(g_traceProvider,
                                                      "xrEndFrame_CreateSwapchain",
                                                      TLArg(m_fullFovResolution.width, "Width"),
                                                      TLArg(m_fullFovResolution.height, "Height"));
                                    CHECK_XRCMD(OpenXrApi::xrCreateSwapchain(
                                        session, &createInfo, &swapchainForStereoView.fullFovSwapchain[viewIndex]));
                                }

                                XrCompositionLayerProjectionView focusView = proj->views[focusViewIndex];
#ifndef LAYER_EMBED
                                if (m_useQuadViews && m_needFocusFovCorrectionQuirk) {
                                    // Quirk for DCS World: the application does not pass the correct FOV for the
                                    // focus views in xrEndFrame(). We must keep track of the correct values for
                                    // each frame.
                                    TraceLocalActivity(local);
                                    TraceLoggingWriteStart(local, "xrEndFrame_LookupFovForQuirk");
                                    std::unique_lock lock(m_focusFovMutex);

                                    bool found = false;
                                    const auto& cit = m_focusFovForDisplayTime.find(frameEndInfo->displayTime);
                                    if (cit != m_focusFovForDisplayTime.cend()) {
                                        focusView.fov = focusViewIndex == xr::QuadView::FocusLeft ? cit->second.first
                                                                                                  : cit->second.second;
                                        found = true;
                                    }
                                    TraceLoggingWriteStop(local, "xrEndFrame_LookupFovForQuirk", TLArg(found, "Found"));
                                }
#endif

#if !defined(LAYER_EMBED) && defined(_WIN64)
                                if (m_useUnityFocusViews) {
                                    updateUnityFocusSwapchain(swapchainForFocusView,
                                                              unityFocusViews[viewIndex].texture.Get(),
                                                              swapchainForStereoView.createInfo.format);
                                    const nvrhi::TextureDesc& desc = swapchainForFocusView.images[0]->getDesc();
                                    focusView.fov = unityFocusViews[viewIndex].fov;
                                    focusView.subImage.imageArrayIndex = unityFocusViews[viewIndex].arraySlice;
                                    focusView.subImage.imageRect = {{0, 0},
                                                                    {(int32_t)desc.width,
                                                                     (int32_t)desc.height }};
                                }
#endif

                                // Composite the focus view and the stereo view together into a single stereo view.
                                compositeViewContent(viewIndex,
                                                     proj->views[viewIndex],
                                                     swapchainForStereoView,
                                                     focusView,
                                                     swapchainForFocusView,
                                                     proj->layerFlags);

                                if (viewIndex == xr::StereoView::Left && !hasProbedDepth) {
                                    const XrCompositionLayerDepthInfoKHR* depthInfo =
                                        FindDepthInfo(proj->views[viewIndex]);
#ifndef LAYER_EMBED
                                    if (depthInfo && !m_isDepthSubmitted) {
                                        m_isDepthSubmitted = true;
                                        m_applicationPublisher.setDepthSubmitted(true);
                                    }
#endif
                                    if (depthInfo && isDepthProbeNeeded()) {
                                        const auto it = m_swapchains.find(depthInfo->subImage.swapchain);
                                        if (it != m_swapchains.end()) {
                                            probeDepth(proj->views[viewIndex],
                                                       *depthInfo,
                                                       it->second,
                                                       frameEndInfo->displayTime);
                                            hasProbedDepth = true;
                                        }
                                    }
                                }

                                // Patch the view to reference the new swapchain at full FOV.
                                XrCompositionLayerProjectionView& patchedView =
                                    projectionViewAllocator.back()[viewIndex];
                                patchedView.fov = m_cachedEyeFov[viewIndex];
                                patchedView.subImage.swapchain = swapchainForStereoView.fullFovSwapchain[viewIndex];
                                patchedView.subImage.imageArrayIndex = 0;
                                patchedView.subImage.imageRect.offset = {0, 0};
                                patchedView.subImage.imageRect.extent = m_fullFovResolution;

                                if (m_requestedDepthSubmission && m_needDeferredSwapchainReleaseQuirk) {
                                    const XrBaseInStructure* entry =
                                        reinterpret_cast<const XrBaseInStructure*>(proj->views[viewIndex].next);
                                    while (entry) {
                                        if (entry->type == XR_TYPE_COMPOSITION_LAYER_DEPTH_INFO_KHR) {
                                            const XrCompositionLayerDepthInfoKHR* depth =
                                                reinterpret_cast<const XrCompositionLayerDepthInfoKHR*>(entry);

                                            TraceLoggingWrite(
                                                g_traceProvider,
                                                "xrEndFrame_View",
                                                TLArg("Depth", "Type"),
                                                TLArg(viewIndex, "ViewIndex"),
                                                TLXArg(depth->subImage.swapchain, "Swapchain"),
                                                TLArg(depth->subImage.imageArrayIndex, "ImageArrayIndex"),
                                                TLArg(xr::ToString(depth->subImage.imageRect).c_str(), "ImageRect"),
                                                TLArg(depth->nearZ, "Near"),
                                                TLArg(depth->farZ, "Far"),
                                                TLArg(depth->minDepth, "MinDepth"),
                                                TLArg(depth->maxDepth, "MaxDepth"));

                                            const auto it = m_swapchains.find(depth->subImage.swapchain);
                                            if (it == m_swapchains.end()) {
                                                return XR_ERROR_HANDLE_INVALID;
                                            }

                                            Swapchain& swapchainForDepthInfo = it->second;

                                            if (swapchainForDepthInfo.deferredRelease) {
                                                swapchainsToRelease.insert(depth->subImage.swapchain);
                                                swapchainForDepthInfo.deferredRelease = false;
                                            }
                                        }
                                        entry = entry->next;
                                    }
                                }
                            }

                            // Note: if a depth buffer was attached, we will use it as-is (per copy of the proj
                            // struct below, and therefore its entire chain of next structs). This is good: we will
                            // submit a depth that matches the composited view, but that is lower resolution.

                            projectionAllocator.push_back(*proj);
                            // Our shader always premultiplies the alpha channel.
                            projectionAllocator.back().layerFlags &= ~XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT;
                            projectionAllocator.back().views = projectionViewAllocator.back().data();
                            projectionAllocator.back().viewCount = xr::StereoView::Count;
                            layers.push_back(
                                reinterpret_cast<XrCompositionLayerBaseHeader*>(&projectionAllocator.back()));

                        } else {
                            if (m_needDeferredSwapchainReleaseQuirk) {
                                if (frameEndInfo->layers[i]->type == XR_TYPE_COMPOSITION_LAYER_QUAD) {
                                    const XrCompositionLayerQuad* quad =
                                        reinterpret_cast<const XrCompositionLayerQuad*>(frameEndInfo->layers[i]);

                                    std::unique_lock lock(m_swapchainsMutex);

                                    const auto it = m_swapchains.find(quad->subImage.swapchain);
                                    if (it != m_swapchains.end() && it->second.deferredRelease) {
                                        swapchainsToRelease.insert(quad->subImage.swapchain);
                                        it->second.deferredRelease = false;
                                    }
                                }
                                // TODO: We need to handle all other types of composition layers in order to mark
                                // the swapchains for deferred release. Luckily we only need this quirk on Varjo and
                                // the runtime does not support any other type of composition layers.
                            }

                            TraceLoggingWrite(g_traceProvider,
                                              "xrEndFrame_Layer",
                                              TLArg(xr::ToCString(frameEndInfo->layers[i]->type), "Type"));
                            layers.push_back(frameEndInfo->layers[i]);
                        }
                    }

                    chainFrameEndInfo.layers = layers.data();
                    chainFrameEndInfo.layerCount = (uint32_t)layers.size();

#ifndef LAYER_EMBED
                    if (m_needFocusFovCorrectionQuirk) {
                        TraceLocalActivity(local);
                        TraceLoggingWriteStart(local, "xrEndFrame_AgeFovForQuirk");
                        std::unique_lock lock(m_focusFovMutex);

                        // Delete all entries older than 1s.
                        while (!m_focusFovForDisplayTime.empty() &&
                               m_focusFovForDisplayTime.cbegin()->first < frameEndInfo->displayTime - 1'000'000'000) {
                            m_focusFovForDisplayTime.erase(m_focusFovForDisplayTime.begin());
                        }
                        TraceLoggingWriteStop(local,
                                              "xrEndFrame_AgeFovForQuirk",
                                              TLArg(m_focusFovForDisplayTime.size(), "DictionarySize"));
                    }
#endif

                    // Perform deferred swapchains release now.
                    for (auto swapchain : swapchainsToRelease) {
                        TraceLoggingWrite(
                            g_traceProvider, "xrEndFrame_DeferredSwapchainRelease", TLXArg(swapchain, "Swapchain"));

                        CHECK_XRCMD(OpenXrApi::xrReleaseSwapchainImage(swapchain, nullptr));
                    }

                    // Release the resources from previous frames that the GPU is done with (needed with D3D12).
                    if (m_applicationDevice) {
                        m_applicationDevice->runGarbageCollection();
                    }
                }

                {
                    std::unique_lock lock(m_frameMutex);

                    result = XR_SUCCESS;
#ifndef LAYER_EMBED
                    const bool isFrameBegun = std::exchange(m_isFrameBegun, false);
                    TraceLoggingWrite(g_traceProvider,
                                      "xrEndFrame_TurboState",
                                      TLArg(m_asyncWaitPromise.valid(), "AsyncWaitPending"),
                                      TLArg(m_appFramesInFlight, "AppFramesInFlight"),
                                      TLArg(m_realWaitsNotBegun, "RealWaitsNotBegun"),
                                      TLArg(isFrameBegun, "IsFrameBegun"));
                    if (m_asyncWaitPromise.valid() && !isFrameBegun) {
                        {
                            TraceLocalActivity(local);

                            // This is the latest point we must have fully waited a frame before proceeding.
                            //
                            // Note: we should not wait infinitely here, however certain patterns of engine calls
                            // may cause us to attempt a "double xrWaitFrame" when turning on Turbo. Use a timeout
                            // to detect that, and refrain from enqueing a second wait further down. This isn't a
                            // pretty solution, but it is simple and it seems to work effectively (minus the 1s
                            // freeze observed in-game).
                            TraceLoggingWriteStart(local, "xrEndFrame_AsyncWaitNow");
                            const auto ready = m_asyncWaitPromise.wait_for(1s) == std::future_status::ready;
                            TraceLoggingWriteStop(local, "xrEndFrame_AsyncWaitNow", TLArg(ready, "Ready"));
                            if (ready) {
                                m_asyncWaitPromise = {};
                            }
                        }

                        {
                            TraceLocalActivity(local);
                            TraceLoggingWriteStart(local, "xrEndFrame_BeginFrame");
                            result = OpenXrApi::xrBeginFrame(session, nullptr);
                            // Passthrough errors (eg: XR_ERROR_SESSION_NOT_RUNNING) in case the session state
                            // machine advanced.
                            if (XR_FAILED(result)) {
                                ErrorLog(fmt::format("xrEndFrame: deferred xrBeginFrame failed with {}\n",
                                                     xr::ToCString(result)));
                            }
                            TraceLoggingWriteStop(
                                local, "xrEndFrame_BeginFrame", TLArg(xr::ToCString(result), "Result"));
                        }
                    }
#endif

                    if (XR_SUCCEEDED(result)) {
                        TraceLocalActivity(local);
                        TraceLoggingWriteStart(local, "xrEndFrame_EndFrame");
                        result = OpenXrApi::xrEndFrame(session, &chainFrameEndInfo);
                        TraceLoggingWriteStop(local, "xrEndFrame_EndFrame");
                    }

#ifndef LAYER_EMBED
                    if (XR_SUCCEEDED(result)) {
                        if (m_useTurboMode && m_useQuadViews && !m_asyncWaitPromise.valid()) {
                            // A pipelining application may already have the predicted time of the frame we wait.
                            m_asyncWaitPolled = m_appFramesInFlight > m_realWaitsNotBegun;
                            m_asyncWaitCompleted = false;

                            // In Turbo mode, we kick off a wait thread immediately.
                            TraceLoggingWrite(g_traceProvider,
                                              "xrEndFrame_AsyncWaitStart",
                                              TLArg(m_asyncWaitPolled, "AsyncWaitPolled"),
                                              TLArg(m_appFramesInFlight, "AppFramesInFlight"),
                                              TLArg(m_realWaitsNotBegun, "RealWaitsNotBegun"));
                            m_asyncWaitPromise = std::async(std::launch::async, [&, session] {
                                TraceLocalActivity(local);

                                // The runtime must not see two xrWaitFrame() at once.
                                {
                                    std::unique_lock lock(m_asyncWaitMutex);
                                    if (m_isRealWaitInProgress) {
                                        TraceLocalActivity(local);
                                        TraceLoggingWriteStart(local, "AsyncWaitFrame_WaitRealWait");
                                        m_realWaitDone.wait(lock, [&] { return !m_isRealWaitInProgress; });
                                        TraceLoggingWriteStop(local, "AsyncWaitFrame_WaitRealWait");
                                    }
                                }

                                XrFrameState frameState{XR_TYPE_FRAME_STATE};
                                TraceLoggingWriteStart(local, "AsyncWaitFrame");
                                const XrResult result = OpenXrApi::xrWaitFrame(session, nullptr, &frameState);
                                TraceLoggingWriteStop(
                                    local,
                                    "AsyncWaitFrame",
                                    TLArg(xr::ToCString(result), "Result"),
                                    TLArg(!!frameState.shouldRender, "ShouldRender"),
                                    TLArg(frameState.predictedDisplayTime, "PredictedDisplayTime"),
                                    TLArg(frameState.predictedDisplayPeriod, "PredictedDisplayPeriod"));
                                if (XR_FAILED(result)) {
                                    return;
                                }
                                {
                                    std::unique_lock lock(m_asyncWaitMutex);

                                    m_lastPredictedDisplayTime = frameState.predictedDisplayTime;
                                    m_lastPredictedDisplayPeriod = frameState.predictedDisplayPeriod;
                                    m_lastShouldRender = frameState.shouldRender;

                                    m_asyncWaitCompleted = true;
                                }
                            });
                        }
                    }
#endif
                }

#ifndef LAYER_EMBED
                if (XR_SUCCEEDED(result)) {
                    m_applicationPublisher.addSubmittedFrame();
                }
#endif

                m_framesElapsed++;
            } else {
                result = OpenXrApi::xrEndFrame(session, frameEndInfo);
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrCreateReferenceSpace
        XrResult xrCreateReferenceSpace(XrSession session,
                                        const XrReferenceSpaceCreateInfo* createInfo,
                                        XrSpace* space) override {
            if (createInfo->type != XR_TYPE_REFERENCE_SPACE_CREATE_INFO) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            TraceLoggingWrite(g_traceProvider,
                              "xrCreateReferenceSpace",
                              TLXArg(session, "Session"),
                              TLArg(xr::ToCString(createInfo->referenceSpaceType), "ReferenceSpaceType"),
                              TLArg(xr::ToString(createInfo->poseInReferenceSpace).c_str(), "PoseInReferenceSpace"));

            XrReferenceSpaceCreateInfo chainCreateInfo = *createInfo;

            const bool isVarjoCombinedEyeSpace =
                isSessionHandled(session) && m_requestedFoveatedRendering &&
                createInfo->referenceSpaceType == XR_REFERENCE_SPACE_TYPE_COMBINED_EYE_VARJO;
            if (isVarjoCombinedEyeSpace) {
                // Create a dummy space, we will keep track of those handles below.
                chainCreateInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
            }

            const XrResult result = OpenXrApi::xrCreateReferenceSpace(session, &chainCreateInfo, space);

            if (XR_SUCCEEDED(result)) {
                TraceLoggingWrite(g_traceProvider, "xrCreateReferenceSpace", TLXArg(*space, "Space"));

                if (isVarjoCombinedEyeSpace) {
                    std::unique_lock lock(m_spacesMutex);

                    m_gazeSpaces.insert(*space);
                }
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrDestroySpace
        XrResult xrDestroySpace(XrSpace space) override {
            TraceLoggingWrite(g_traceProvider, "xrDestroySpace", TLXArg(space, "Space"));

            const XrResult result = OpenXrApi::xrDestroySpace(space);

            if (XR_SUCCEEDED(result)) {
                std::unique_lock lock(m_spacesMutex);

                m_gazeSpaces.erase(space);
            }

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrLocateSpace
        XrResult xrLocateSpace(XrSpace space, XrSpace baseSpace, XrTime time, XrSpaceLocation* location) override {
            TraceLoggingWrite(g_traceProvider,
                              "xrLocateSpace",
                              TLXArg(space, "Space"),
                              TLXArg(baseSpace, "BaseSpace"),
                              TLArg(time, "Time"));

            std::unique_lock lock(m_spacesMutex);

            XrResult result = XR_ERROR_RUNTIME_FAILURE;
            if (m_gazeSpaces.count(space)) {
                if (location->type != XR_TYPE_SPACE_LOCATION) {
                    return XR_ERROR_VALIDATION_FAILURE;
                }

                if (time <= 0) {
                    return XR_ERROR_TIME_INVALID;
                }

                XrVector3f dummyVector{};
                if (getEyeGaze(time, true, dummyVector)) {
                    location->locationFlags = XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
                } else {
                    location->locationFlags = 0;
                }
                location->pose = Pose::Identity();

                result = XR_SUCCESS;
            } else {
                result = OpenXrApi::xrLocateSpace(space, baseSpace, time, location);
            }

            if (XR_SUCCEEDED(result)) {
                TraceLoggingWrite(g_traceProvider,
                                  "xrLocateSpace",
                                  TLArg(location->locationFlags, "LocationFlags"),
                                  TLArg(xr::ToString(location->pose).c_str(), "Pose"));
            }

            return result;
        }

        // https://registry.khronos.org/OpenXR/specs/1.1/html/xrspec.html#xrLocateSpaces
        XrResult xrLocateSpaces(XrSession session,
                                const XrSpacesLocateInfo* locateInfo,
                                XrSpaceLocations* spaceLocations) override {
            return locateSpaces(session, locateInfo, spaceLocations, false);
        }

        // https://registry.khronos.org/OpenXR/specs/1.1/html/xrspec.html#xrLocateSpacesKHR
        XrResult xrLocateSpacesKHR(XrSession session,
                                   const XrSpacesLocateInfo* locateInfo,
                                   XrSpaceLocations* spaceLocations) override {
            return locateSpaces(session, locateInfo, spaceLocations, true);
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrSyncActions
        XrResult xrSyncActions(XrSession session, const XrActionsSyncInfo* syncInfo) override {
            if (syncInfo->type != XR_TYPE_ACTIONS_SYNC_INFO) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            TraceLoggingWrite(g_traceProvider, "xrSyncActions", TLXArg(session, "Session"));
            for (uint32_t i = 0; i < syncInfo->countActiveActionSets; i++) {
                TraceLoggingWrite(
                    g_traceProvider,
                    "xrSyncActions",
                    TLXArg(syncInfo->activeActionSets[i].actionSet, "ActionSet"),
                    TLArg(getXrPath(syncInfo->activeActionSets[i].subactionPath).c_str(), "SubactionPath"));
            }

            std::vector<XrActiveActionSet> activeActionSets;
            XrActionsSyncInfo chainSyncInfo = *syncInfo;
            // Inject our own actionset if needed.
            if ((m_useQuadViews || m_useUnityFocusViews) && m_trackerType == Tracker::EyeGazeInteraction) {
                activeActionSets.assign(chainSyncInfo.activeActionSets,
                                        chainSyncInfo.activeActionSets + chainSyncInfo.countActiveActionSets);
                activeActionSets.push_back({m_eyeTrackerActionSet, XR_NULL_PATH});
                TraceLoggingWrite(
                    g_traceProvider, "xrSyncActions", TLXArg(m_eyeTrackerActionSet, "EyeTrackerActionSet"));

                chainSyncInfo.activeActionSets = activeActionSets.data();
                chainSyncInfo.countActiveActionSets = (uint32_t)activeActionSets.size();
            }

            const XrResult result = OpenXrApi::xrSyncActions(session, &chainSyncInfo);

            m_needSyncActions = false;

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrPollEvent
        XrResult xrPollEvent(XrInstance instance, XrEventDataBuffer* eventData) override {
            TraceLoggingWrite(g_traceProvider, "xrPollEvent", TLXArg(instance, "Instance"));

            XrResult result = XR_SUCCESS;
            if (!m_pendingVisibilityMaskEvents.empty()) {
                *reinterpret_cast<XrEventDataVisibilityMaskChangedKHR*>(eventData) =
                    m_pendingVisibilityMaskEvents.front();
                m_pendingVisibilityMaskEvents.pop_front();
            } else {
                result = OpenXrApi::xrPollEvent(instance, eventData);

                // We implement quad views on top of stereo: a change of the stereo mask is also a change of the mask
                // of the peripheral views.
                if (result == XR_SUCCESS && eventData->type == XR_TYPE_EVENT_DATA_VISIBILITY_MASK_CHANGED_KHR &&
                    m_requestedQuadViews) {
                    XrEventDataVisibilityMaskChangedKHR event =
                        *reinterpret_cast<const XrEventDataVisibilityMaskChangedKHR*>(eventData);
                    if (event.viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO) {
                        event.next = nullptr;
                        event.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO;
                        m_pendingVisibilityMaskEvents.push_back(event);
                    }
                }
            }

            if (result == XR_SUCCESS) {
                TraceLoggingWrite(g_traceProvider, "xrPollEvent", TLArg(xr::ToCString(eventData->type), "EventType"));
            }

            m_needPollEvent = false;

            return result;
        }

        // https://www.khronos.org/registry/OpenXR/specs/1.0/html/xrspec.html#xrGetVisibilityMaskKHR
        XrResult xrGetVisibilityMaskKHR(XrSession session,
                                        XrViewConfigurationType viewConfigurationType,
                                        uint32_t viewIndex,
                                        XrVisibilityMaskTypeKHR visibilityMaskType,
                                        XrVisibilityMaskKHR* visibilityMask) override {
            if (visibilityMask->type != XR_TYPE_VISIBILITY_MASK_KHR) {
                return XR_ERROR_VALIDATION_FAILURE;
            }

            TraceLoggingWrite(g_traceProvider,
                              "xrGetVisibilityMaskKHR",
                              TLXArg(session, "Session"),
                              TLArg(xr::ToCString(viewConfigurationType), "ViewConfigurationType"),
                              TLArg(viewIndex, "ViewIndex"),
                              TLArg(xr::ToCString(visibilityMaskType), "VisibilityMaskType"),
                              TLArg(visibilityMask->vertexCapacityInput, "VertexCapacityInput"),
                              TLArg(visibilityMask->indexCapacityInput, "IndexCapacityInput"));

            XrResult result = XR_ERROR_RUNTIME_FAILURE;
            if (isSessionHandled(session)) {
                if (m_requestedQuadViews && viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO &&
                    viewIndex >= xr::StereoView::Count) {
                    // The application may query the masks before beginning the session.
                    if (m_isSupportedGraphicsApi) {
                        if (viewIndex == xr::QuadView::FocusLeft || viewIndex == xr::QuadView::FocusRight) {
                            // Some applications do not handle an empty mask. Return an "all visible" mask large enough
                            // for any view with a hidden ring outside.
                            constexpr float Inner = 10.f;
                            constexpr float Outer = 20.f;
                            static const XrVector2f vertices[] = {{-Inner, -Inner},
                                                                  {Inner, -Inner},
                                                                  {Inner, Inner},
                                                                  {-Inner, Inner},
                                                                  {-Outer, -Outer},
                                                                  {Outer, -Outer},
                                                                  {Outer, Outer},
                                                                  {-Outer, Outer}};
                            static const uint32_t visibleIndices[] = {0, 1, 2, 0, 2, 3};
                            static const uint32_t hiddenIndices[] = {4, 5, 1, 4, 1, 0, 5, 6, 2, 5, 2, 1,
                                                                     6, 7, 3, 6, 3, 2, 7, 4, 0, 7, 0, 3};
                            static const uint32_t lineLoopIndices[] = {0, 1, 2, 3};

                            const uint32_t* indices = nullptr;
                            uint32_t indexCount = 0;
                            uint32_t vertexCount = 4;
                            switch (visibilityMaskType) {
                            case XR_VISIBILITY_MASK_TYPE_HIDDEN_TRIANGLE_MESH_KHR:
                                indices = hiddenIndices;
                                indexCount = (uint32_t)std::size(hiddenIndices);
                                vertexCount = (uint32_t)std::size(vertices);
                                break;
                            case XR_VISIBILITY_MASK_TYPE_VISIBLE_TRIANGLE_MESH_KHR:
                                indices = visibleIndices;
                                indexCount = (uint32_t)std::size(visibleIndices);
                                break;
                            case XR_VISIBILITY_MASK_TYPE_LINE_LOOP_KHR:
                                indices = lineLoopIndices;
                                indexCount = (uint32_t)std::size(lineLoopIndices);
                                break;
                            default:
                                break;
                            }

                            if (!indices) {
                                result = XR_ERROR_VALIDATION_FAILURE;
                            } else {
                                visibilityMask->vertexCountOutput = vertexCount;
                                visibilityMask->indexCountOutput = indexCount;
                                if (!visibilityMask->vertexCapacityInput && !visibilityMask->indexCapacityInput) {
                                    result = XR_SUCCESS;
                                } else if (visibilityMask->vertexCapacityInput < vertexCount ||
                                           visibilityMask->indexCapacityInput < indexCount) {
                                    result = XR_ERROR_SIZE_INSUFFICIENT;
                                } else if (!visibilityMask->vertices || !visibilityMask->indices) {
                                    result = XR_ERROR_VALIDATION_FAILURE;
                                } else {
                                    std::copy_n(vertices, vertexCount, visibilityMask->vertices);
                                    std::copy_n(indices, indexCount, visibilityMask->indices);
                                    result = XR_SUCCESS;
                                }
                            }
                        } else {
                            result = XR_ERROR_VALIDATION_FAILURE;
                        }
                    } else {
                        result = XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
                    }
                } else {
                    // We will implement quad views on top of stereo. Use the regular mask for the peripheral view.
                    if (m_requestedQuadViews &&
                        viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_QUAD_VARJO) {
                        if (m_isSupportedGraphicsApi) {
                            result = OpenXrApi::xrGetVisibilityMaskKHR(session,
                                                                       XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                                                       viewIndex,
                                                                       visibilityMaskType,
                                                                       visibilityMask);
                        } else {
                            result = XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
                        }
                    } else if (m_useFovTangent && viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO) {
                        // No mask when FOV tangent is used.
                        visibilityMask->vertexCountOutput = 0;
                        visibilityMask->indexCountOutput = 0;

                        result = XR_SUCCESS;
                    } else {
                        result = OpenXrApi::xrGetVisibilityMaskKHR(
                            session, viewConfigurationType, viewIndex, visibilityMaskType, visibilityMask);
                    }
                }
            } else {
                result = OpenXrApi::xrGetVisibilityMaskKHR(
                    session, viewConfigurationType, viewIndex, visibilityMaskType, visibilityMask);
            }

            return result;
        }

      private:
        struct Swapchain {
            std::deque<uint32_t> acquiredIndex;
            uint32_t lastReleasedIndex{0};
            bool deferredRelease{false};

            XrSwapchainCreateInfo createInfo{};
            XrSwapchain fullFovSwapchain[xr::StereoView::Count]{XR_NULL_HANDLE, XR_NULL_HANDLE};
            nvrhi::TextureHandle flatImage[xr::QuadView::Count];

            std::vector<nvrhi::TextureHandle> images;
            std::vector<nvrhi::TextureHandle> fullFovSwapchainImages[xr::StereoView::Count];
            std::vector<nvrhi::FramebufferHandle> fullFovSwapchainFramebuffers[xr::StereoView::Count];
        };

        void initializeEyeGazeInteraction(XrSession session) {
            if (m_eyeTrackerActionSet == XR_NULL_HANDLE) {
                XrActionSetCreateInfo actionSetCreateInfo{XR_TYPE_ACTION_SET_CREATE_INFO, nullptr};
                strcpy_s(actionSetCreateInfo.actionSetName, "quad_views_foveated_eye_tracker");
                strcpy_s(actionSetCreateInfo.localizedActionSetName, "Quad-Views-Foveated Eye Tracker");
                actionSetCreateInfo.priority = 0;
                CHECK_XRCMD(
                    OpenXrApi::xrCreateActionSet(GetXrInstance(), &actionSetCreateInfo, &m_eyeTrackerActionSet));

                XrActionCreateInfo actionCreateInfo{XR_TYPE_ACTION_CREATE_INFO, nullptr};
                strcpy_s(actionCreateInfo.actionName, "quad_views_foveated_eye_tracker");
                strcpy_s(actionCreateInfo.localizedActionName, "Quad-Views-Foveated Eye Tracker");
                actionCreateInfo.actionType = XR_ACTION_TYPE_POSE_INPUT;
                actionCreateInfo.countSubactionPaths = 0;
                CHECK_XRCMD(OpenXrApi::xrCreateAction(m_eyeTrackerActionSet, &actionCreateInfo, &m_eyeGazeAction));
            }

            XrActionSpaceCreateInfo actionSpaceCreateInfo{XR_TYPE_ACTION_SPACE_CREATE_INFO, nullptr};
            actionSpaceCreateInfo.action = m_eyeGazeAction;
            actionSpaceCreateInfo.subactionPath = XR_NULL_PATH;
            actionSpaceCreateInfo.poseInActionSpace = Pose::Identity();
            CHECK_XRCMD(OpenXrApi::xrCreateActionSpace(session, &actionSpaceCreateInfo, &m_eyeSpace));

            TraceLoggingWrite(g_traceProvider,
                              "EyeGazeInteraction",
                              TLXArg(m_eyeTrackerActionSet, "ActionSet"),
                              TLXArg(m_eyeGazeAction, "Action"),
                              TLXArg(m_eyeSpace, "ActionSpace"));
        }

        bool getSimulatedTracking(XrTime time, bool getStateOnly, XrVector3f& unitVector) {
            // Use the mouse to simulate eye tracking.
            if (!getStateOnly) {
                RECT rect;
                rect.left = 1;
                rect.right = 999;
                rect.top = 1;
                rect.bottom = 999;
                ClipCursor(&rect);

                POINT cursor{};
                GetCursorPos(&cursor);

                XrVector2f point = {(float)cursor.x / 1000.f, (float)cursor.y / 1000.f};
                unitVector = Normalize({point.x - 0.5f, 0.5f - point.y, -0.35f});
            }

            return true;
        }

        bool getEyeGazeInteraction(XrTime time, bool getStateOnly, XrVector3f& unitVector) {
            XrActionStatePose actionStatePose{XR_TYPE_ACTION_STATE_POSE, nullptr};
            XrActionStateGetInfo getInfo{XR_TYPE_ACTION_STATE_GET_INFO, nullptr};
            getInfo.action = m_eyeGazeAction;
            const XrResult result = OpenXrApi::xrGetActionStatePose(m_session, &getInfo, &actionStatePose);
            TraceLoggingWrite(g_traceProvider,
                              "EyeGazeInteraction",
                              TLArg(xr::ToCString(result), "Result"),
                              TLArg(!!actionStatePose.isActive, "Active"));

            if (XR_FAILED(result) || !actionStatePose.isActive) {
                return false;
            }

            XrSpaceLocation location{XR_TYPE_SPACE_LOCATION, nullptr};
            CHECK_XRCMD(OpenXrApi::xrLocateSpace(m_eyeSpace, m_viewSpace, time, &location));
            TraceLoggingWrite(g_traceProvider, "EyeGazeInteraction", TLArg(location.locationFlags, "LocationFlags"));

            if (!Pose::IsPoseValid(location.locationFlags)) {
                return false;
            }

            if (!getStateOnly) {
                const auto gaze = LoadXrPose(location.pose);
                const auto gazeProjectedPoint =
                    DirectX::XMVector3Transform(DirectX::XMVectorSet(0.f, 0.f, 1.f, 1.f), gaze);

                unitVector = Normalize(
                    {gazeProjectedPoint.m128_f32[0], gazeProjectedPoint.m128_f32[1], gazeProjectedPoint.m128_f32[2]});
            }

            return true;
        }

        XrResult locateSpaces(XrSession session,
                              const XrSpacesLocateInfo* locateInfo,
                              XrSpaceLocations* spaceLocations,
                              bool isKHR) {
            const char* const functionName = isKHR ? "xrLocateSpacesKHR" : "xrLocateSpaces";
            TraceLoggingWrite(g_traceProvider,
                              "xrLocateSpaces",
                              TLArg(functionName, "Function"),
                              TLXArg(session, "Session"),
                              TLXArg(locateInfo->baseSpace, "BaseSpace"),
                              TLArg(locateInfo->time, "Time"),
                              TLArg(locateInfo->spaceCount, "SpaceCount"));

            std::unique_lock lock(m_spacesMutex);

            // The gaze spaces are dummy LOCAL spaces: let the runtime validate the call and locate all the spaces, then
            // override the gaze spaces below, like xrLocateSpace() does.
            const XrResult result = isKHR ? OpenXrApi::xrLocateSpacesKHR(session, locateInfo, spaceLocations)
                                          : OpenXrApi::xrLocateSpaces(session, locateInfo, spaceLocations);

            if (XR_SUCCEEDED(result) && !m_gazeSpaces.empty()) {
                XrSpaceVelocities* velocities = nullptr;
                for (XrBaseOutStructure* entry = reinterpret_cast<XrBaseOutStructure*>(spaceLocations->next); entry;
                     entry = entry->next) {
                    if (entry->type == XR_TYPE_SPACE_VELOCITIES) {
                        velocities = reinterpret_cast<XrSpaceVelocities*>(entry);
                        break;
                    }
                }

                std::optional<bool> isGazeValid;
                for (uint32_t i = 0; i < locateInfo->spaceCount; i++) {
                    if (!m_gazeSpaces.count(locateInfo->spaces[i])) {
                        continue;
                    }

                    if (!isGazeValid) {
                        XrVector3f dummyVector{};
                        isGazeValid = getEyeGaze(locateInfo->time, true, dummyVector);
                    }

                    spaceLocations->locations[i].locationFlags =
                        isGazeValid.value() ? XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT : 0;
                    spaceLocations->locations[i].pose = Pose::Identity();
                    if (velocities) {
                        velocities->velocities[i] = {};
                    }
                }
            }

            if (XR_SUCCEEDED(result)) {
                for (uint32_t i = 0; i < locateInfo->spaceCount; i++) {
                    TraceLoggingWrite(g_traceProvider,
                                      "xrLocateSpaces",
                                      TLXArg(locateInfo->spaces[i], "Space"),
                                      TLArg(spaceLocations->locations[i].locationFlags, "LocationFlags"),
                                      TLArg(xr::ToString(spaceLocations->locations[i].pose).c_str(), "Pose"));
                }
            }

            return result;
        }

        bool getEyeGaze(XrTime time, bool getStateOnly, XrVector3f& unitVector) {
            // Clear the cache.
            const auto now = std::chrono::steady_clock::now();
            if ((now - m_lastGoodEyeTrackingData).count() >= 600'000'000) {
                m_lastGoodEyeGaze.reset();
            }

            bool result = false;
            switch (m_trackerType) {
            case Tracker::SimulatedTracking:
                result = getSimulatedTracking(time, getStateOnly, unitVector);
                break;

            case Tracker::EyeGazeInteraction:
                result = getEyeGazeInteraction(time, getStateOnly, unitVector);
                break;
            }

            if (result) {
                m_lastGoodEyeTrackingData = now;
                if (!getStateOnly) {
                    m_lastGoodEyeGaze = unitVector;
                }
                m_loggedEyeTrackingWarning = false;
            }

            // To avoid warping during blinking, we use a reasonably recent cached gaze vector.
            bool useCache = false;
            if (!result && m_lastGoodEyeGaze) {
                unitVector = m_lastGoodEyeGaze.value();
                result = useCache = true;
            }

            TraceLoggingWrite(g_traceProvider,
                              "EyeGaze",
                              TLArg(result, "Valid"),
                              TLArg(useCache, "UsingCache"),
                              TLArg(xr::ToString(unitVector).c_str(), "GazeUnitVector"));

            return result;
        }

#ifdef _WIN64
        XrResult getVulkanExtensions(const std::function<XrResult(uint32_t, uint32_t*, char*)>& getRuntimeExtensions,
                                     const std::vector<const char*>& ourExtensions,
                                     uint32_t bufferCapacityInput,
                                     uint32_t* bufferCountOutput,
                                     char* buffer) const {
            uint32_t count = 0;
            XrResult result = getRuntimeExtensions(0, &count, nullptr);
            if (XR_FAILED(result)) {
                return result;
            }

            std::vector<char> runtimeExtensions(count + 1);
            result = getRuntimeExtensions((uint32_t)runtimeExtensions.size(), &count, runtimeExtensions.data());
            if (XR_FAILED(result)) {
                return result;
            }

            std::string extensions(runtimeExtensions.data());
            vulkan::appendExtensions(extensions, ourExtensions);
            TraceLoggingWrite(g_traceProvider, "GetVulkanExtensions", TLArg(extensions.c_str(), "Extensions"));

            *bufferCountOutput = (uint32_t)extensions.size() + 1;
            if (bufferCapacityInput == 0) {
                return XR_SUCCESS;
            }

            if (bufferCapacityInput < *bufferCountOutput) {
                return XR_ERROR_SIZE_INSUFFICIENT;
            }

            memcpy(buffer, extensions.c_str(), *bufferCountOutput);
            return XR_SUCCESS;
        }
#endif

        XrSwapchainCreateInfo getFullFovSwapchainCreateInfo(const Swapchain& swapchainForStereoView) const {
            XrSwapchainCreateInfo createInfo = swapchainForStereoView.createInfo;
            createInfo.arraySize = 1;
            createInfo.width = m_fullFovResolution.width;
            createInfo.height = m_fullFovResolution.height;
            // We will use a Pixel Shader for rendering into this swapchain.
            createInfo.usageFlags |= XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
            return createInfo;
        }

        void populateSwapchainImagesCache(std::vector<nvrhi::TextureHandle>& images,
                                          XrSwapchain swapchain,
                                          const XrSwapchainCreateInfo& createInfo) {
            if (!images.empty()) {
                return;
            }

            TraceLocalActivity(local);
            TraceLoggingWriteStart(
                local, "xrEndFrame_GatherInputOutput_PopulateImagesCache", TLXArg(swapchain, "Swapchain"));
            uint32_t count;
            CHECK_XRCMD(OpenXrApi::xrEnumerateSwapchainImages(swapchain, 0, &count, nullptr));
            if (m_applicationDevice->getGraphicsAPI() == nvrhi::GraphicsAPI::D3D11) {
                std::vector<XrSwapchainImageD3D11KHR> d3d11Images(count, {XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
                CHECK_XRCMD(OpenXrApi::xrEnumerateSwapchainImages(
                    swapchain, count, &count, reinterpret_cast<XrSwapchainImageBaseHeader*>(d3d11Images.data())));
                for (uint32_t i = 0; i < count; i++) {
                    TraceLoggingWriteTagged(local,
                                            "xrEndFrame_GatherInputOutput_PopulateImagesCache",
                                            TLArg(i, "Index"),
                                            TLPArg(d3d11Images[i].texture, "Texture"));
                    images.push_back(wrapSwapchainImage(d3d11Images[i].texture, createInfo.format));
                }
            }
#ifdef _WIN64
            else if (m_applicationDevice->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN) {
                std::vector<XrSwapchainImageVulkan2KHR> vkImages(count, {XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR});
                CHECK_XRCMD(OpenXrApi::xrEnumerateSwapchainImages(
                    swapchain, count, &count, reinterpret_cast<XrSwapchainImageBaseHeader*>(vkImages.data())));
                for (uint32_t i = 0; i < count; i++) {
                    TraceLoggingWriteTagged(local,
                                            "xrEndFrame_GatherInputOutput_PopulateImagesCache",
                                            TLArg(i, "Index"),
                                            TLPArg(vkImages[i].image, "Texture"));
                    images.push_back(wrapSwapchainImage(vkImages[i].image, createInfo));
                }
            } else {
                std::vector<XrSwapchainImageD3D12KHR> d3d12Images(count, {XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR});
                CHECK_XRCMD(OpenXrApi::xrEnumerateSwapchainImages(
                    swapchain, count, &count, reinterpret_cast<XrSwapchainImageBaseHeader*>(d3d12Images.data())));
                for (uint32_t i = 0; i < count; i++) {
                    TraceLoggingWriteTagged(local,
                                            "xrEndFrame_GatherInputOutput_PopulateImagesCache",
                                            TLArg(i, "Index"),
                                            TLPArg(d3d12Images[i].texture, "Texture"));
                    images.push_back(wrapSwapchainImage(d3d12Images[i].texture, createInfo.format));
                }
            }
#endif
            TraceLoggingWriteStop(local, "xrEndFrame_GatherInputOutput_PopulateImagesCache");
        }

        void compositeViewContent(uint32_t viewIndex,
                                  const XrCompositionLayerProjectionView& stereoView,
                                  Swapchain& swapchainForStereoView,
                                  const XrCompositionLayerProjectionView& focusView,
                                  Swapchain& swapchainForFocusView,
                                  XrCompositionLayerFlags layerFlags) {
            const bool hasFocusView = m_useQuadViews || m_useUnityFocusViews;

            // Lazy initialization of the composition resources.
            if (!m_projectionPS) {
                initializeCompositionResources();
            }

            nvrhi::ITexture* sourceImage = nullptr;
            nvrhi::ITexture* sourceFocusImage;
            nvrhi::ITexture* destinationImage;
            nvrhi::IFramebuffer* destinationFramebuffer;
            {
                TraceLocalActivity(local);
                TraceLoggingWriteStart(local, "xrEndFrame_GatherInputOutput");

                // Grab the input textures.
                if (hasFocusView) {
                    populateSwapchainImagesCache(swapchainForStereoView.images,
                                                 stereoView.subImage.swapchain,
                                                 swapchainForStereoView.createInfo);
                    sourceImage = swapchainForStereoView.images[swapchainForStereoView.lastReleasedIndex];
                }
                populateSwapchainImagesCache(
                    swapchainForFocusView.images, focusView.subImage.swapchain, swapchainForFocusView.createInfo);
                sourceFocusImage = swapchainForFocusView.images[swapchainForFocusView.lastReleasedIndex];

                // Grab the output texture.
                {
                    TraceLoggingWriteTagged(local,
                                            "xrEndFrame_GatherInputOutput_AcquireOutput",
                                            TLXArg(swapchainForStereoView.fullFovSwapchain[viewIndex], "Swapchain"));
                    uint32_t acquiredImageIndex;
                    CHECK_XRCMD(OpenXrApi::xrAcquireSwapchainImage(
                        swapchainForStereoView.fullFovSwapchain[viewIndex], nullptr, &acquiredImageIndex));
                    XrSwapchainImageWaitInfo waitInfo{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
                    waitInfo.timeout = 10000000000;
                    TraceLoggingWriteTagged(local,
                                            "xrEndFrame_GatherInputOutput_WaitOutput",
                                            TLXArg(swapchainForStereoView.fullFovSwapchain[viewIndex], "Swapchain"));
                    CHECK_XRCMD(
                        OpenXrApi::xrWaitSwapchainImage(swapchainForStereoView.fullFovSwapchain[viewIndex], &waitInfo));

                    populateSwapchainImagesCache(swapchainForStereoView.fullFovSwapchainImages[viewIndex],
                                                 swapchainForStereoView.fullFovSwapchain[viewIndex],
                                                 getFullFovSwapchainCreateInfo(swapchainForStereoView));
                    destinationImage = swapchainForStereoView.fullFovSwapchainImages[viewIndex][acquiredImageIndex];

                    auto& framebuffers = swapchainForStereoView.fullFovSwapchainFramebuffers[viewIndex];
                    framebuffers.resize(swapchainForStereoView.fullFovSwapchainImages[viewIndex].size());
                    if (!framebuffers[acquiredImageIndex]) {
                        framebuffers[acquiredImageIndex] = m_applicationDevice->createFramebuffer(
                            nvrhi::FramebufferDesc().addColorAttachment(destinationImage));
                    }
                    destinationFramebuffer = framebuffers[acquiredImageIndex];
                }

                TraceLoggingWriteStop(local, "xrEndFrame_GatherInputOutput");
            }

            m_commandList->open();

            // NVRHI's Vulkan backend assumes that the content of external images is undefined, unless told otherwise.
            for (nvrhi::ITexture* image : {sourceImage, sourceFocusImage, destinationImage}) {
                if (image) {
                    m_commandList->beginTrackingTextureState(
                        image, nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
                }
            }

#ifndef LAYER_EMBED
            std::optional<uint32_t> compositionTimerIndex;
            if (IsTraceEnabled()) {
                m_compositionTimerIndex = (m_compositionTimerIndex + 1) % std::size(m_compositionTimer);
                nvrhi::ITimerQuery* timer = m_compositionTimer[m_compositionTimerIndex];
                bool& inFlight = m_compositionTimerInFlight[m_compositionTimerIndex];

                // Latency is 3 frames. Never wait for a result: skip the sample if it is not available yet.
                if (inFlight && m_applicationDevice->pollTimerQuery(timer)) {
                    TraceLoggingWrite(g_traceProvider,
                                      "CompositionPerf",
                                      TLArg(static_cast<uint64_t>(m_applicationDevice->getTimerQueryTime(timer) * 1e6),
                                            "CompositionGpuTime"));
                    m_applicationDevice->resetTimerQuery(timer);
                    inFlight = false;
                }
                if (!inFlight) {
                    m_commandList->beginTimerQuery(timer);
                    inFlight = true;
                    compositionTimerIndex = m_compositionTimerIndex;
                }
            }
#endif

            // Copy to a flat texture for sampling.
            {
                TraceLocalActivity(local);
                TraceLoggingWriteStart(local, "xrEndFrame_Flatten");

                const auto flattenSourceImage = [&](nvrhi::ITexture* image,
                                                    const XrCompositionLayerProjectionView& view,
                                                    Swapchain& swapchain,
                                                    uint32_t startSlot) {
                    nvrhi::TextureHandle& flatImage = swapchain.flatImage[startSlot + viewIndex];
                    if (!flatImage || flatImage->getDesc().width != view.subImage.imageRect.extent.width ||
                        flatImage->getDesc().height != view.subImage.imageRect.extent.height) {
                        nvrhi::TextureDesc desc;
                        desc.width = view.subImage.imageRect.extent.width;
                        desc.height = view.subImage.imageRect.extent.height;
                        desc.format =
                            fromSwapchainFormat(m_applicationDevice->getGraphicsAPI(), swapchain.createInfo.format);
                        desc.debugName = "Flat Image";
                        desc.initialState = nvrhi::ResourceStates::ShaderResource;
                        desc.keepInitialState = true;
                        flatImage = m_applicationDevice->createTexture(desc);
                    }
                    m_commandList->copyTexture(
                        flatImage,
                        nvrhi::TextureSlice(),
                        image,
                        nvrhi::TextureSlice()
                            .setOrigin(view.subImage.imageRect.offset.x, view.subImage.imageRect.offset.y)
                            .setWidth(view.subImage.imageRect.extent.width)
                            .setHeight(view.subImage.imageRect.extent.height)
                            .setArraySlice(view.subImage.imageArrayIndex));
                };
                // TODO: We could reduce overhead by avoiding these 2 copies and modifying sampling in our shader to
                // consider the offset.
                if (hasFocusView) {
                    flattenSourceImage(sourceImage, stereoView, swapchainForStereoView, 0);
                }
                flattenSourceImage(sourceFocusImage, focusView, swapchainForFocusView, xr::StereoView::Count);

                TraceLoggingWriteStop(local, "xrEndFrame_Flatten");
            }

            {
                TraceLocalActivity(local);
                TraceLoggingWriteStart(local, "xrEndFrame_Composite");

                nvrhi::ITexture* textureForStereoView =
                    hasFocusView ? swapchainForStereoView.flatImage[viewIndex].Get() : m_blankTexture.Get();
                nvrhi::ITexture* textureForFocusView =
                    swapchainForFocusView.flatImage[xr::StereoView::Count + viewIndex];

                // Compute the projection.
                ProjectionVSConstants projection;
                {
                    const DirectX::XMMATRIX baseLayerViewProjection =
                        ComposeProjectionMatrix(m_cachedEyeFov[viewIndex], NearFar{0.1f, 20.f});
                    const DirectX::XMMATRIX layerViewProjection =
                        ComposeProjectionMatrix(focusView.fov, NearFar{0.1f, 20.f});

                    DirectX::XMStoreFloat4x4(
                        &projection.focusProjection,
                        DirectX::XMMatrixTranspose(DirectX::XMMatrixInverse(nullptr, baseLayerViewProjection) *
                                                   layerViewProjection));
                }
                m_commandList->writeBuffer(m_projectionVSConstants, &projection, sizeof(projection));

                ProjectionPSConstants drawing{};
                if (hasFocusView) {
                    drawing.smoothingArea = m_smoothenFocusViewEdges;
                    drawing.focusMargin[0] = FocusViewDiscardedPixels / focusView.subImage.imageRect.extent.width;
                    drawing.focusMargin[1] = FocusViewDiscardedPixels / focusView.subImage.imageRect.extent.height;
                }
                drawing.ignoreAlpha = !(layerFlags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT);
                drawing.isUnpremultipliedAlpha = layerFlags & XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT;
                drawing.debugFocusView = m_debugFocusView;
                if (m_debugEyeGaze) {
                    drawing.debugEyeGaze = true;
                    drawing.eyeGazePosition[0] = m_fullFovResolution.width * (m_eyeGaze[viewIndex].x + 1.f) / 2.f;
                    drawing.eyeGazePosition[1] = m_fullFovResolution.height * (1.f - m_eyeGaze[viewIndex].y) / 2.f;
                }
                if (m_sharpenFocusView) {
                    uint32_t unusedConst0[4];
                    CasSetup(unusedConst0,
                             drawing.sharpeningConst1,
                             std::clamp(m_sharpenFocusView, 0.f, 1.f),
                             (AF1)focusView.subImage.imageRect.extent.width,
                             (AF1)focusView.subImage.imageRect.extent.height,
                             (AF1)focusView.subImage.imageRect.extent.width,
                             (AF1)focusView.subImage.imageRect.extent.height);
                    drawing.sharpenFocusView = true;
                }
                m_commandList->writeBuffer(m_projectionPSConstants, &drawing, sizeof(drawing));

                // The pipeline depends on the destination format: (re)create it when needed.
                const nvrhi::FramebufferInfo& framebufferInfo = destinationFramebuffer->getFramebufferInfo();
                if (!m_projectionPSO || !(m_projectionPSO->getFramebufferInfo() == framebufferInfo)) {
                    nvrhi::GraphicsPipelineDesc desc;
                    desc.setPrimType(nvrhi::PrimitiveType::TriangleStrip)
                        .setVertexShader(m_projectionVS)
                        .setPixelShader(m_projectionPS)
                        .setRenderState(m_projectionRenderState)
                        .addBindingLayout(m_projectionBindingLayout);
                    m_projectionPSO = m_applicationDevice->createGraphicsPipeline(desc, framebufferInfo);
                }

                nvrhi::BindingSetDesc bindings;
                bindings.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_projectionVSConstants))
                    .addItem(nvrhi::BindingSetItem::ConstantBuffer(1, m_projectionPSConstants))
                    .addItem(nvrhi::BindingSetItem::Sampler(0, m_linearClampSampler))
                    .addItem(nvrhi::BindingSetItem::Texture_SRV(0, textureForStereoView))
                    .addItem(nvrhi::BindingSetItem::Texture_SRV(1, textureForFocusView));

                const nvrhi::BindingSetHandle bindingSet =
                    m_applicationDevice->createBindingSet(bindings, m_projectionBindingLayout);

                // Dispatch the composition shader.
                nvrhi::GraphicsState state;
                state.setPipeline(m_projectionPSO)
                    .setFramebuffer(destinationFramebuffer)
                    .setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport((float)m_fullFovResolution.width, (float)m_fullFovResolution.height)))
                    .addBindingSet(bindingSet);
                m_commandList->setGraphicsState(state);
                m_commandList->draw(nvrhi::DrawArguments().setVertexCount(3));

                TraceLoggingWriteStop(local, "xrEndFrame_Composite");
            }

#ifndef LAYER_EMBED
            if (compositionTimerIndex) {
                m_commandList->endTimerQuery(m_compositionTimer[*compositionTimerIndex]);
            }
#endif

            // Submit before handing the destination image back to the runtime.
            m_commandList->close();
            m_applicationDevice->executeCommandList(m_commandList);

            {
                TraceLocalActivity(local);
                TraceLoggingWriteStart(local, "xrEndFrame_CommitOutput");
                CHECK_XRCMD(
                    OpenXrApi::xrReleaseSwapchainImage(swapchainForStereoView.fullFovSwapchain[viewIndex], nullptr));
                TraceLoggingWriteStop(local, "xrEndFrame_CommitOutput");
            }
        }

        void setDepthConvergence(bool enabled) {
            if (enabled != m_useDepthConvergence) {
                m_useDepthConvergence = enabled;
                for (auto& probe : m_depthProbes) {
                    probe.inFlight = false;
                }
                m_convergenceDiopters = DefaultConvergenceDiopters;
                m_lastDepthProbeTime = 0;
                TraceLoggingWrite(g_traceProvider, "DepthConvergence", TLArg(enabled, "Enabled"));
            }
        }

        bool isDepthProbeNeeded() const {
            return m_useDepthConvergence && m_requestedDepthSubmission && m_trackerType != Tracker::None &&
                   m_preferFoveatedRendering;
        }

        static const XrCompositionLayerDepthInfoKHR* FindDepthInfo(const XrCompositionLayerProjectionView& view) {
            const XrBaseInStructure* entry = reinterpret_cast<const XrBaseInStructure*>(view.next);
            while (entry) {
                if (entry->type == XR_TYPE_COMPOSITION_LAYER_DEPTH_INFO_KHR) {
                    return reinterpret_cast<const XrCompositionLayerDepthInfoKHR*>(entry);
                }
                entry = entry->next;
            }
            return nullptr;
        }

        // Sample the depth buffer around the eye gaze. The GPU result is read a few frames later, without waiting.
        void probeDepth(const XrCompositionLayerProjectionView& view,
                        const XrCompositionLayerDepthInfoKHR& depthInfo,
                        Swapchain& swapchainForDepth,
                        XrTime displayTime) {
            TraceLoggingWrite(g_traceProvider,
                              "ProbeDepth",
                              TLXArg(depthInfo.subImage.swapchain, "Swapchain"),
                              TLArg(displayTime, "DisplayTime"));

            readDepthProbes();

            DepthProbe& probe = m_depthProbes[m_depthProbeIndex];
            if (probe.inFlight || swapchainForDepth.createInfo.sampleCount > 1 ||
                !(swapchainForDepth.createInfo.usageFlags & XR_SWAPCHAIN_USAGE_SAMPLED_BIT) ||
                depthInfo.maxDepth <= depthInfo.minDepth) {
                TraceLoggingWrite(g_traceProvider, "ProbeDepth", TLArg(false, "Probed"));
                return;
            }

            // The eye gaze is in the full FOV of the eye, the depth is in the submitted view.
            const XrFovf& eyeFov = m_cachedEyeFov[xr::StereoView::Left];
            const XrVector2f& gaze = m_projectedGaze[xr::StereoView::Left];
            const float tanX = std::tan(eyeFov.angleLeft) +
                               (gaze.x + 1.f) / 2.f * (std::tan(eyeFov.angleRight) - std::tan(eyeFov.angleLeft));
            const float tanY = std::tan(eyeFov.angleDown) +
                               (gaze.y + 1.f) / 2.f * (std::tan(eyeFov.angleUp) - std::tan(eyeFov.angleDown));
            const float u =
                (tanX - std::tan(view.fov.angleLeft)) / (std::tan(view.fov.angleRight) - std::tan(view.fov.angleLeft));
            const float v =
                (std::tan(view.fov.angleUp) - tanY) / (std::tan(view.fov.angleUp) - std::tan(view.fov.angleDown));
            if (!(u >= 0.f && u <= 1.f && v >= 0.f && v <= 1.f)) {
                TraceLoggingWrite(g_traceProvider, "ProbeDepth", TLArg(false, "Probed"));
                return;
            }

            if (!m_depthProbePS) {
                initializeDepthProbeResources();
            }

            populateSwapchainImagesCache(
                swapchainForDepth.images, depthInfo.subImage.swapchain, swapchainForDepth.createInfo);
            nvrhi::ITexture* depthImage = swapchainForDepth.images[swapchainForDepth.lastReleasedIndex];

            const XrRect2Di& rect = depthInfo.subImage.imageRect;
            DepthProbePSConstants constants{};
            constants.center[0] = rect.offset.x + (int32_t)(u * rect.extent.width);
            constants.center[1] = rect.offset.y + (int32_t)(v * rect.extent.height);
            constants.spacing[0] = std::max(1, rect.extent.width / 256);
            constants.spacing[1] = std::max(1, rect.extent.height / 256);
            constants.rectMin[0] = rect.offset.x;
            constants.rectMin[1] = rect.offset.y;
            constants.rectMax[0] = rect.offset.x + rect.extent.width - 1;
            constants.rectMax[1] = rect.offset.y + rect.extent.height - 1;

            m_commandList->open();
            m_commandList->beginTrackingTextureState(
                depthImage, nvrhi::AllSubresources, nvrhi::ResourceStates::DepthWrite);
            m_commandList->writeBuffer(m_depthProbeConstants, &constants, sizeof(constants));

            nvrhi::BindingSetDesc bindings;
            bindings.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_depthProbeConstants))
                .addItem(nvrhi::BindingSetItem::Texture_SRV(
                    0,
                    depthImage,
                    nvrhi::Format::UNKNOWN,
                    nvrhi::TextureSubresourceSet(0, 1, depthInfo.subImage.imageArrayIndex, 1),
                    nvrhi::TextureDimension::Texture2DArray));
            const nvrhi::BindingSetHandle bindingSet =
                m_applicationDevice->createBindingSet(bindings, m_depthProbeBindingLayout);

            nvrhi::GraphicsState state;
            state.setPipeline(m_depthProbePSO)
                .setFramebuffer(m_depthProbeFramebuffer)
                .setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                    nvrhi::Viewport((float)DepthProbeGridSize, (float)DepthProbeGridSize)))
                .addBindingSet(bindingSet);
            m_commandList->setGraphicsState(state);
            m_commandList->draw(nvrhi::DrawArguments().setVertexCount(3));
            m_commandList->copyTexture(
                probe.readback, nvrhi::TextureSlice(), m_depthProbeTarget, nvrhi::TextureSlice());

            m_commandList->close();
            m_applicationDevice->executeCommandList(m_commandList);
            m_applicationDevice->resetEventQuery(probe.query);
            m_applicationDevice->setEventQuery(probe.query, nvrhi::CommandQueue::Graphics);

            // Depth is linear in diopters: 1/distance goes from 1/nearZ to 1/farZ (0 when infinite).
            probe.inFlight = true;
            probe.displayTime = displayTime;
            probe.minDepth = depthInfo.minDepth;
            probe.maxDepth = depthInfo.maxDepth;
            probe.nearDiopters = 1.f / depthInfo.nearZ;
            probe.farDiopters = 1.f / depthInfo.farZ;
            // Distance along the gaze instead of along the view axis.
            probe.cosine = 1.f / std::sqrt(1.f + tanX * tanX + tanY * tanY);
            m_depthProbeIndex = (m_depthProbeIndex + 1) % (uint32_t)std::size(m_depthProbes);

            TraceLoggingWrite(g_traceProvider,
                              "ProbeDepth",
                              TLArg(true, "Probed"),
                              TLArg(constants.center[0], "X"),
                              TLArg(constants.center[1], "Y"));
        }

        void readDepthProbes() {
            for (uint32_t i = 0; i < std::size(m_depthProbes); i++) {
                // Oldest first.
                DepthProbe& probe = m_depthProbes[(m_depthProbeIndex + i) % std::size(m_depthProbes)];
                if (!probe.inFlight || !m_applicationDevice->pollEventQuery(probe.query)) {
                    continue;
                }
                probe.inFlight = false;

                size_t rowPitch = 0;
                const uint8_t* data = reinterpret_cast<const uint8_t*>(m_applicationDevice->mapStagingTexture(
                    probe.readback, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch));
                if (!data) {
                    continue;
                }
                float samples[DepthProbeGridSize * DepthProbeGridSize];
                uint32_t count = 0;
                for (uint32_t y = 0; y < DepthProbeGridSize; y++) {
                    const float* row = reinterpret_cast<const float*>(data + y * rowPitch);
                    for (uint32_t x = 0; x < DepthProbeGridSize; x++) {
                        const float t = (row[x] - probe.minDepth) / (probe.maxDepth - probe.minDepth);
                        const float diopters = ((1.f - t) * probe.nearDiopters + t * probe.farDiopters) * probe.cosine;
                        if (std::isfinite(diopters)) {
                            samples[count++] = std::clamp(diopters, 0.f, MaxConvergenceDiopters);
                        }
                    }
                }
                m_applicationDevice->unmapStagingTexture(probe.readback);
                if (!count) {
                    continue;
                }

                std::nth_element(samples, samples + count / 2, samples + count);
                const float measured = samples[count / 2];

                // Smooth over time.
                const float elapsed = m_lastDepthProbeTime ? (probe.displayTime - m_lastDepthProbeTime) / 1e9f : 1.f;
                m_lastDepthProbeTime = probe.displayTime;
                const float alpha = 1.f - std::exp(-std::max(elapsed, 0.f) / ConvergenceTimeConstant);
                const float convergence = m_convergenceDiopters + alpha * (measured - m_convergenceDiopters);
                m_convergenceDiopters = convergence;

                TraceLoggingWrite(g_traceProvider,
                                  "ReadDepthProbe",
                                  TLArg(probe.displayTime, "DisplayTime"),
                                  TLArg(measured, "MeasuredDiopters"),
                                  TLArg(convergence, "ConvergenceDiopters"));
            }
        }

        void initializeDepthProbeResources() {
            TraceLoggingWrite(g_traceProvider, "InitializeDepthProbeResources");

            {
                nvrhi::BufferDesc desc;
                desc.byteSize = sizeof(DepthProbePSConstants);
                desc.isConstantBuffer = true;
                desc.isVolatile = true;
                desc.maxVersions = MaxConstantBufferVersions;
                desc.cpuAccess = nvrhi::CpuAccessMode::Write;
                m_depthProbeConstants = m_applicationDevice->createBuffer(desc);
            }
            {
                const auto psDesc =
                    nvrhi::ShaderDesc().setShaderType(nvrhi::ShaderType::Pixel).setDebugName("DepthProbePS");
#ifdef _WIN64
                if (m_applicationDevice->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN) {
                    m_depthProbePS =
                        m_applicationDevice->createShader(psDesc, g_DepthProbePS_SPIRV, sizeof(g_DepthProbePS_SPIRV));
                } else
#endif
                {
                    m_depthProbePS = m_applicationDevice->createShader(psDesc, g_DepthProbePS, sizeof(g_DepthProbePS));
                }
            }
            {
                nvrhi::BindingLayoutDesc desc;
                desc.setVisibility(nvrhi::ShaderType::Vertex | nvrhi::ShaderType::Pixel)
                    .addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0))
                    .addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
                m_depthProbeBindingLayout = m_applicationDevice->createBindingLayout(desc);
            }
            {
                nvrhi::TextureDesc desc;
                desc.width = desc.height = DepthProbeGridSize;
                desc.format = nvrhi::Format::R32_FLOAT;
                desc.isRenderTarget = true;
                desc.debugName = "Depth Probe";
                desc.initialState = nvrhi::ResourceStates::RenderTarget;
                desc.keepInitialState = true;
                m_depthProbeTarget = m_applicationDevice->createTexture(desc);
                m_depthProbeFramebuffer = m_applicationDevice->createFramebuffer(
                    nvrhi::FramebufferDesc().addColorAttachment(m_depthProbeTarget));

                for (auto& probe : m_depthProbes) {
                    probe.readback = m_applicationDevice->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
                    probe.query = m_applicationDevice->createEventQuery();
                }
            }
            {
                nvrhi::GraphicsPipelineDesc desc;
                desc.setPrimType(nvrhi::PrimitiveType::TriangleStrip)
                    .setVertexShader(m_projectionVS)
                    .setPixelShader(m_depthProbePS)
                    .setRenderState(m_projectionRenderState)
                    .addBindingLayout(m_depthProbeBindingLayout);
                m_depthProbePSO =
                    m_applicationDevice->createGraphicsPipeline(desc, m_depthProbeFramebuffer->getFramebufferInfo());
            }
        }

        nvrhi::TextureDesc makeSwapchainImageDesc(uint32_t width,
                                                  uint32_t height,
                                                  uint32_t arraySize,
                                                  uint32_t mipLevels,
                                                  uint32_t sampleCount,
                                                  int64_t format) const {
            nvrhi::TextureDesc desc;
            desc.width = width;
            desc.height = height;
            desc.arraySize = arraySize;
            desc.mipLevels = mipLevels;
            desc.sampleCount = sampleCount;
            if (desc.sampleCount > 1) {
                desc.dimension = desc.arraySize > 1 ? nvrhi::TextureDimension::Texture2DMSArray
                                                    : nvrhi::TextureDimension::Texture2DMS;
            } else {
                desc.dimension =
                    desc.arraySize > 1 ? nvrhi::TextureDimension::Texture2DArray : nvrhi::TextureDimension::Texture2D;
            }
            // Use the swapchain format: the texture itself may be typeless.
            desc.format = fromSwapchainFormat(m_applicationDevice->getGraphicsAPI(), format);
            desc.debugName = "Swapchain Image";
            // Swapchain images are in the attachment state while the application or the layer holds them.
            desc.initialState = nvrhi::getFormatInfo(desc.format).hasDepth ? nvrhi::ResourceStates::DepthWrite
                                                                           : nvrhi::ResourceStates::RenderTarget;
            desc.keepInitialState = true;
            return desc;
        }

        nvrhi::TextureHandle wrapSwapchainImage(ID3D11Texture2D* texture, int64_t format) {
            D3D11_TEXTURE2D_DESC nativeDesc{};
            texture->GetDesc(&nativeDesc);

            nvrhi::TextureDesc desc = makeSwapchainImageDesc(nativeDesc.Width,
                                                             nativeDesc.Height,
                                                             nativeDesc.ArraySize,
                                                             nativeDesc.MipLevels,
                                                             nativeDesc.SampleDesc.Count,
                                                             format);
            desc.isShaderResource = nativeDesc.BindFlags & D3D11_BIND_SHADER_RESOURCE;
            desc.isRenderTarget = nativeDesc.BindFlags & D3D11_BIND_RENDER_TARGET;
            desc.isUAV = nativeDesc.BindFlags & D3D11_BIND_UNORDERED_ACCESS;

            return m_applicationDevice->createHandleForNativeTexture(nvrhi::ObjectTypes::D3D11_Resource, texture, desc);
        }

#ifdef _WIN64
        nvrhi::TextureHandle wrapSwapchainImage(ID3D12Resource* texture, int64_t format) {
            const D3D12_RESOURCE_DESC nativeDesc = texture->GetDesc();

            nvrhi::TextureDesc desc = makeSwapchainImageDesc((uint32_t)nativeDesc.Width,
                                                             nativeDesc.Height,
                                                             nativeDesc.DepthOrArraySize,
                                                             nativeDesc.MipLevels,
                                                             nativeDesc.SampleDesc.Count,
                                                             format);
            desc.isShaderResource = !(nativeDesc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE);
            desc.isRenderTarget = nativeDesc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            desc.isUAV = nativeDesc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

            return m_applicationDevice->createHandleForNativeTexture(nvrhi::ObjectTypes::D3D12_Resource, texture, desc);
        }

        nvrhi::TextureHandle wrapSwapchainImage(VkImage image, const XrSwapchainCreateInfo& createInfo) {
            nvrhi::TextureDesc desc = makeSwapchainImageDesc(createInfo.width,
                                                             createInfo.height,
                                                             createInfo.arraySize,
                                                             createInfo.mipCount,
                                                             createInfo.sampleCount,
                                                             createInfo.format);
            desc.isShaderResource = createInfo.usageFlags & XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
            desc.isRenderTarget = createInfo.usageFlags & XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
            desc.isUAV = createInfo.usageFlags & XR_SWAPCHAIN_USAGE_UNORDERED_ACCESS_BIT;

            return m_applicationDevice->createHandleForNativeTexture(nvrhi::ObjectTypes::VK_Image, image, desc);
        }
#endif

        void initializeD3D11LayerContext(ID3D11Device* device) {
            UINT creationFlags = 0;
            if (device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) {
                creationFlags |= D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED;
            }
            const D3D_FEATURE_LEVEL featureLevel = device->GetFeatureLevel();

            ComPtr<ID3D11Device1> applicationDevice;
            CHECK_HRCMD(device->QueryInterface(applicationDevice.ReleaseAndGetAddressOf()));

            // Create a switchable context state for the API layer.
            CHECK_HRCMD(applicationDevice->CreateDeviceContextState(creationFlags,
                                                                    &featureLevel,
                                                                    1,
                                                                    D3D11_SDK_VERSION,
                                                                    __uuidof(ID3D11Device),
                                                                    nullptr,
                                                                    m_d3d11ContextState.ReleaseAndGetAddressOf()));

            ComPtr<ID3D11DeviceContext> context;
            applicationDevice->GetImmediateContext(context.ReleaseAndGetAddressOf());
            CHECK_HRCMD(context->QueryInterface(m_d3d11RenderContext.ReleaseAndGetAddressOf()));
        }

        void initializeCompositionResources() {
            TraceLoggingWrite(g_traceProvider, "InitializeCompositionResources");

            // For FOV projection.
            {
                nvrhi::SamplerDesc desc;
                m_linearClampSampler = m_applicationDevice->createSampler(desc);
            }
            {
                m_projectionRenderState.rasterState.setFillSolid().setCullNone().setFrontCounterClockwise(true);
                m_projectionRenderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
            }
            {
                nvrhi::BufferDesc desc;
                desc.byteSize = std::max((size_t)16, sizeof(ProjectionVSConstants));
                desc.isConstantBuffer = true;
                desc.isVolatile = true;
                desc.maxVersions = MaxConstantBufferVersions;
                desc.cpuAccess = nvrhi::CpuAccessMode::Write;
                m_projectionVSConstants = m_applicationDevice->createBuffer(desc);
            }
            {
                nvrhi::BufferDesc desc;
                desc.byteSize = std::max((size_t)16, sizeof(ProjectionPSConstants));
                desc.isConstantBuffer = true;
                desc.isVolatile = true;
                desc.maxVersions = MaxConstantBufferVersions;
                desc.cpuAccess = nvrhi::CpuAccessMode::Write;
                m_projectionPSConstants = m_applicationDevice->createBuffer(desc);
            }
            {
                const auto vsDesc =
                    nvrhi::ShaderDesc().setShaderType(nvrhi::ShaderType::Vertex).setDebugName("ProjectionVS");
                const auto psDesc =
                    nvrhi::ShaderDesc().setShaderType(nvrhi::ShaderType::Pixel).setDebugName("ProjectionPS");
#ifdef _WIN64
                if (m_applicationDevice->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN) {
                    m_projectionVS =
                        m_applicationDevice->createShader(vsDesc, g_ProjectionVS_SPIRV, sizeof(g_ProjectionVS_SPIRV));
                    m_projectionPS =
                        m_applicationDevice->createShader(psDesc, g_ProjectionPS_SPIRV, sizeof(g_ProjectionPS_SPIRV));
                } else
#endif
                {
                    m_projectionVS = m_applicationDevice->createShader(vsDesc, g_ProjectionVS, sizeof(g_ProjectionVS));
                    m_projectionPS = m_applicationDevice->createShader(psDesc, g_ProjectionPS, sizeof(g_ProjectionPS));
                }
            }
            {
                nvrhi::BindingLayoutDesc desc;
                desc.setVisibility(nvrhi::ShaderType::Vertex | nvrhi::ShaderType::Pixel)
                    .addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0))
                    .addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(1))
                    .addItem(nvrhi::BindingLayoutItem::Sampler(0))
                    .addItem(nvrhi::BindingLayoutItem::Texture_SRV(0))
                    .addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
                m_projectionBindingLayout = m_applicationDevice->createBindingLayout(desc);
            }

            // Blank texture for FOV tangent.
            {
                nvrhi::TextureDesc desc;
                desc.width = desc.height = 32;
                desc.format = nvrhi::Format::RGBA8_UNORM;
                desc.debugName = "Blank Texture";
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                m_blankTexture = m_applicationDevice->createTexture(desc);

                std::vector<uint32_t> blank(desc.width * desc.height, 0);
                nvrhi::CommandListHandle commandList = m_applicationDevice->createCommandList();
                commandList->open();
                commandList->writeTexture(m_blankTexture, 0, 0, blank.data(), desc.width * sizeof(uint32_t));
                commandList->close();
                m_applicationDevice->executeCommandList(commandList);
            }

#ifndef LAYER_EMBED
            // For statistics.
            for (uint32_t i = 0; i < std::size(m_compositionTimer); i++) {
                m_compositionTimer[i] = m_applicationDevice->createTimerQuery();
                m_compositionTimerInFlight[i] = false;
            }
#endif

            m_commandList = m_applicationDevice->createCommandList();
        }

        void populateFovTables(XrSystemId systemId, XrSession session) {
            if (!m_needComputeBaseFov) {
                return;
            }

            cacheStereoView(session);

            XrView view[xr::StereoView::Count]{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
            for (uint32_t eye = 0; eye < xr::StereoView::Count; eye++) {
                view[eye].fov = m_cachedEyeFov[eye];
                view[eye].pose = m_cachedEyePoses[eye];

                // Calculate the "resting" gaze position.
                XrVector2f projectedGaze{};
                ProjectPoint(view[eye], {0.f, 0.f, -1.f}, DefaultConvergenceDiopters, projectedGaze);
                m_centerOfFov[eye] = projectedGaze;
                m_projectedGaze[eye] = projectedGaze;
            }
            computeFixedFocusFov();

            {
                XrViewConfigurationView stereoViews[xr::StereoView::Count]{{XR_TYPE_VIEW_CONFIGURATION_VIEW},
                                                                           {XR_TYPE_VIEW_CONFIGURATION_VIEW}};
                uint32_t count;
                CHECK_XRCMD(OpenXrApi::xrEnumerateViewConfigurationViews(GetXrInstance(),
                                                                         systemId,
                                                                         XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                                                         xr::StereoView::Count,
                                                                         &count,
                                                                         stereoViews));
                m_fullFovResolution = getFullFovResolution(stereoViews[xr::StereoView::Left]);

#ifndef LAYER_EMBED
                m_stereoView.width = stereoViews[xr::StereoView::Left].recommendedImageRectWidth;
                m_stereoView.height = stereoViews[xr::StereoView::Left].recommendedImageRectHeight;
                m_stereoView.maxWidth = stereoViews[xr::StereoView::Left].maxImageRectWidth;
                m_stereoView.maxHeight = stereoViews[xr::StereoView::Left].maxImageRectHeight;
                m_stereoView.fov = m_cachedEyeFov[xr::StereoView::Left];
                m_stereoView.focusCenter =
                    m_centerOfFov[xr::StereoView::Left] +
                    XrVector2f{m_trackerType != Tracker::None && m_preferFoveatedRendering ? -m_horizontalFocusOffset
                                                                                           : -m_horizontalFixedOffset,
                               0.f};
#endif
            }

            m_needComputeBaseFov = false;
        }

        // Place the focus view when no eye tracking is used.
        void computeFixedFocusFov() {
            for (uint32_t eye = 0; eye < xr::StereoView::Count; eye++) {
                m_eyeGaze[eye] = m_centerOfFov[eye] + XrVector2f{eye == xr::StereoView::Left ? -m_horizontalFixedOffset
                                                                                             : m_horizontalFixedOffset,
                                                                 m_verticalFixedOffset};
                const XrVector2f min{std::clamp(m_eyeGaze[eye].x - m_horizontalFovSection[0], -1.f, 1.f),
                                     std::clamp(m_eyeGaze[eye].y - m_verticalFovSection[0], -1.f, 1.f)};
                const XrVector2f max{std::clamp(m_eyeGaze[eye].x + m_horizontalFovSection[0], -1.f, 1.f),
                                     std::clamp(m_eyeGaze[eye].y + m_verticalFovSection[0], -1.f, 1.f)};
                m_cachedEyeFov[eye + xr::StereoView::Count] =
                    xr::math::ComputeBoundingFov(m_cachedEyeFov[eye], min, max);
            }
        }

        XrResult endEmptyFrame(XrSession session, XrTime displayTime) {
            TraceLoggingWrite(g_traceProvider, "EndEmptyFrame", TLArg(displayTime, "DisplayTime"));

            uint32_t blendModeCount = 0;
            XrResult result = OpenXrApi::xrEnumerateEnvironmentBlendModes(
                GetXrInstance(), m_systemId, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &blendModeCount, nullptr);
            std::vector<XrEnvironmentBlendMode> blendModes(blendModeCount);
            if (XR_SUCCEEDED(result)) {
                result = OpenXrApi::xrEnumerateEnvironmentBlendModes(GetXrInstance(),
                                                                     m_systemId,
                                                                     XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                                                     blendModeCount,
                                                                     &blendModeCount,
                                                                     blendModes.data());
            }

            if (XR_SUCCEEDED(result)) {
                XrFrameEndInfo frameEndInfo{XR_TYPE_FRAME_END_INFO};
                frameEndInfo.displayTime = displayTime;
                frameEndInfo.environmentBlendMode = blendModeCount ? blendModes[0] : XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
                result = OpenXrApi::xrEndFrame(session, &frameEndInfo);
            }

            TraceLoggingWrite(g_traceProvider, "EndEmptyFrame", TLArg(xr::ToCString(result), "Result"));
            return result;
        }

        XrExtent2Di getFullFovResolution(const XrViewConfigurationView& stereoView) const {
            const float newWidth = m_focusPixelDensity * stereoView.recommendedImageRectWidth;
            const float ratio = (float)stereoView.recommendedImageRectHeight / stereoView.recommendedImageRectWidth;
            const float newHeight = newWidth * ratio;
            return {(int32_t)std::min((uint32_t)newWidth, stereoView.maxImageRectWidth),
                    (int32_t)std::min((uint32_t)newHeight, stereoView.maxImageRectHeight)};
        }

        bool canUseUnityFocusViews() const {
            if (!m_isUnityHooked) {
                return false;
            }
            // The resolution may be queried before creating the session.
            return m_applicationDevice ? m_applicationDevice->getGraphicsAPI() != nvrhi::GraphicsAPI::VULKAN
                                       : (m_requestedD3D11 || m_requestedD3D12) && !m_requestedVulkan;
        }

        // Shift the focus FOV according to the eye gaze. We also widen the FOV when near the edges of the headset to
        // make sure there's enough overlap between the two eyes.
        XrFovf computeFocusFov(uint32_t stereoViewIndex,
                               const XrFovf& stereoFov,
                               bool isGazeValid,
                               const XrVector3f& gazeUnitVector) {
            XrView viewForGazeProjection{};
            viewForGazeProjection.pose = m_cachedEyePoses[stereoViewIndex];
            viewForGazeProjection.fov = stereoFov;
            XrVector2f projectedGaze;
            if (!isGazeValid ||
                !ProjectPoint(viewForGazeProjection, gazeUnitVector, m_convergenceDiopters, projectedGaze)) {
                return m_cachedEyeFov[xr::StereoView::Count + stereoViewIndex];
            }

            TraceLoggingWrite(g_traceProvider,
                              "xrLocateViews",
                              TLArg(stereoViewIndex, "ViewIndex"),
                              TLArg(xr::ToString(projectedGaze).c_str(), "ProjectedGaze"));
            m_projectedGaze[stereoViewIndex] = projectedGaze;
            m_eyeGaze[stereoViewIndex] = projectedGaze;
            m_eyeGaze[stereoViewIndex] =
                m_eyeGaze[stereoViewIndex] +
                XrVector2f{stereoViewIndex == xr::StereoView::Left ? -m_horizontalFocusOffset : m_horizontalFocusOffset,
                           m_verticalFocusOffset};
            const XrVector2f v = m_eyeGaze[stereoViewIndex] - m_centerOfFov[stereoViewIndex];
            const float horizontalFovSection =
                m_horizontalFovSection[1] * (1.f + (std::clamp(abs(v.x) - m_focusWideningDeadzone, 0.f, 1.f) *
                                                    m_horizontalFocusWideningMultiplier));
            const float verticalFovSection =
                m_verticalFovSection[1] *
                (1.f + (std::clamp(abs(v.y) - m_focusWideningDeadzone, 0.f, 1.f) * m_verticalFocusWideningMultiplier));
            const XrVector2f min{std::clamp(m_eyeGaze[stereoViewIndex].x - horizontalFovSection, -1.f, 1.f),
                                 std::clamp(m_eyeGaze[stereoViewIndex].y - verticalFovSection, -1.f, 1.f)};
            const XrVector2f max{std::clamp(m_eyeGaze[stereoViewIndex].x + horizontalFovSection, -1.f, 1.f),
                                 std::clamp(m_eyeGaze[stereoViewIndex].y + verticalFovSection, -1.f, 1.f)};
            TraceLoggingWrite(g_traceProvider,
                              "xrLocateViews",
                              TLArg(stereoViewIndex, "ViewIndex"),
                              TLArg(xr::ToString(min).c_str(), "FocusTopLeft"),
                              TLArg(xr::ToString(max).c_str(), "FocusBottomRight"));
            return xr::math::ComputeBoundingFov(m_cachedEyeFov[stereoViewIndex], min, max);
        }

        XrExtent2Di getUnityFocusResolution(const XrExtent2Di& fullFovResolution) const {
            const int section = m_trackerType != Tracker::None && m_preferFoveatedRendering ? 1 : 0;
            return {(int32_t)AlignTo<2>((uint32_t)(m_horizontalFovSection[section] * fullFovResolution.width)),
                    (int32_t)AlignTo<2>((uint32_t)(m_verticalFovSection[section] * fullFovResolution.height))};
        }

#if !defined(LAYER_EMBED) && defined(_WIN64)
        // Unity locates the stereo views right before we add the focus views to its frame.
        void updateUnityFocusFov(XrTime displayTime, const XrView* views) {
            bool isGazeValid = false;
            XrVector3f gazeUnitVector{};
            if (m_trackerType != Tracker::None && m_preferFoveatedRendering) {
                isGazeValid = getEyeGaze(displayTime, false /* getStateOnly */, gazeUnitVector);
            }

            XrFovf fov[xr::StereoView::Count];
            for (uint32_t i = 0; i < xr::StereoView::Count; i++) {
                fov[i] = computeFocusFov(i, views[i].fov, isGazeValid, gazeUnitVector);
            }
            m_unityDisplay->setFocusFov(fov);
        }
#endif

        bool needComposition() const {
            return m_useQuadViews || m_useFovTangent || m_useUnityFocusViews;
        }

#if !defined(LAYER_EMBED) && defined(_WIN64)
        void updateUnityFocusSwapchain(Swapchain& swapchain, IUnknown* texture, int64_t format) {
            const bool isD3D12 = m_applicationDevice->getGraphicsAPI() == nvrhi::GraphicsAPI::D3D12;
            const nvrhi::ObjectType type =
                isD3D12 ? nvrhi::ObjectTypes::D3D12_Resource : nvrhi::ObjectTypes::D3D11_Resource;
            if (swapchain.images.empty() || swapchain.createInfo.format != format ||
                swapchain.images[0]->getNativeObject(type).pointer != texture) {
                swapchain = {};
                swapchain.createInfo.format = format;
                swapchain.images.push_back(isD3D12
                                               ? wrapSwapchainImage(static_cast<ID3D12Resource*>(texture), format)
                                               : wrapSwapchainImage(static_cast<ID3D11Texture2D*>(texture), format));
            }
        }
#endif

        void cacheStereoView(XrSession session) {
            XrReferenceSpaceCreateInfo spaceCreateInfo{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
            spaceCreateInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
            spaceCreateInfo.poseInReferenceSpace = Pose::Identity();

            XrSpace viewSpace;
            CHECK_XRCMD(OpenXrApi::xrCreateReferenceSpace(session, &spaceCreateInfo, &viewSpace));

            XrViewLocateInfo viewLocateInfo{XR_TYPE_VIEW_LOCATE_INFO};
            viewLocateInfo.space = viewSpace;
            viewLocateInfo.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;

            XrView view[xr::StereoView::Count]{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
            while (true) {
                XrFrameState frameState{XR_TYPE_FRAME_STATE};
                CHECK_XRCMD(OpenXrApi::xrWaitFrame(session, nullptr, &frameState));
                CHECK_XRCMD(OpenXrApi::xrBeginFrame(session, nullptr));

                viewLocateInfo.displayTime = frameState.predictedDisplayTime;

                XrViewState viewState{XR_TYPE_VIEW_STATE};
                uint32_t count;
                CHECK_XRCMD(OpenXrApi::xrLocateViews(session, &viewLocateInfo, &viewState, 2, &count, view));

                // The frames we use must be ended, or the application's first frame would be discarded.
                CHECK_XRCMD(endEmptyFrame(session, frameState.predictedDisplayTime));
                m_waitedFrameTime = std::max(m_waitedFrameTime, frameState.predictedDisplayTime);

                TraceLoggingWrite(g_traceProvider,
                                  "CacheStereoView",
                                  TLArg(frameState.predictedDisplayTime, "DisplayTime"),
                                  TLArg(viewState.viewStateFlags, "ViewStateFlags"));
                if (viewState.viewStateFlags &
                    (XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT)) {
                    break;
                }
            }

            OpenXrApi::xrDestroySpace(viewSpace);

            for (uint32_t eye = 0; eye < xr::StereoView::Count; eye++) {
                m_cachedEyeFov[eye] = view[eye].fov;
                m_cachedEyePoses[eye] = view[eye].pose;

                TraceLoggingWrite(g_traceProvider,
                                  "CacheStereoView",
                                  TLArg(eye, "ViewIndex"),
                                  TLArg(xr::ToString(m_cachedEyePoses[eye]).c_str(), "Pose"),
                                  TLArg(xr::ToString(m_cachedEyeFov[eye]).c_str(), "Fov"));
            }
        }

        static bool hasBrokenUnityQuadViews() {
            const HMODULE plugin = GetModuleHandleW(L"UnityOpenXR.dll");
            wchar_t path[MAX_PATH];
            const DWORD length = plugin ? GetModuleFileNameW(plugin, path, (DWORD)std::size(path)) : 0;
            if (!length || length == std::size(path)) {
                return false;
            }

            // The plugin is in <Game>_Data/Plugins, or in a subfolder for the architecture.
            const std::filesystem::path pluginsFolder = std::filesystem::path(path).parent_path();
            for (const auto& dataFolder : {pluginsFolder.parent_path(), pluginsFolder.parent_path().parent_path()}) {
                std::ifstream manifest(dataFolder / L"UnitySubsystems" / L"UnityOpenXR" /
                                       L"UnitySubsystemsManifest.json");
                const std::string content{std::istreambuf_iterator<char>(manifest), std::istreambuf_iterator<char>()};
                std::smatch match;
                if (!std::regex_search(
                        content, match, std::regex("\"version\"\\s*:\\s*\"((\\d{1,4})\\.(\\d{1,4})[^\"]*)\""))) {
                    continue;
                }

                // Versions before 1.17 seem to cause crashes.
                const bool isBroken = std::make_pair(std::stoi(match[2]), std::stoi(match[3])) < std::make_pair(1, 17);
                Log(fmt::format("Unity OpenXR plugin: {}\n", match[1].str()));
                return isBroken;
            }

            return false;
        }

        const std::string getXrPath(XrPath path) {
            if (path == XR_NULL_PATH) {
                return "";
            }

            char buf[XR_MAX_PATH_LENGTH];
            uint32_t count;
            CHECK_XRCMD(OpenXrApi::xrPathToString(GetXrInstance(), path, sizeof(buf), &count, buf));
            std::string str;
            str.assign(buf, count - 1);
            return str;
        }

#ifndef LAYER_EMBED
        void applyLiveSettings() {
            const auto settings = m_applicationPublisher.pollLiveSettings();
            if (!settings) {
                return;
            }

            // Turbo Mode is incompatible with deferred swapchain release.
            const bool useTurboMode = settings->turboMode && !m_needDeferredSwapchainReleaseQuirk;
            if (useTurboMode != m_useTurboMode) {
                m_useTurboMode = useTurboMode;
                if (m_useQuadViews) {
                    Log(fmt::format("Turbo: {}\n", m_useTurboMode ? "Enabled" : "Disabled"));
                }
            }
            m_sharpenFocusView = std::clamp(settings->sharpenFocusView, 0.f, 1.f);
            m_debugFocusView = settings->debugFocusView;
            setDepthConvergence(settings->depthConvergence);
            m_verticalFocusOffset = std::clamp(settings->verticalFocusOffset, -0.5f, 0.5f);
            const float verticalFixedOffset = std::clamp(settings->verticalFixedOffset, -0.5f, 0.5f);
            if (verticalFixedOffset != m_verticalFixedOffset) {
                m_verticalFixedOffset = verticalFixedOffset;
                if (!m_needComputeBaseFov) {
                    computeFixedFocusFov();
                }
            }
        }
#endif

        void handleDebugKeys() {
            if (m_debugKeys) {
                bool log = false;

#define DEBUG_ACTION(label, key, action)                                                                               \
    static bool wasCtrl##label##Pressed = false;                                                                       \
    const bool isCtrl##label##Pressed = GetAsyncKeyState(VK_CONTROL) < 0 && GetAsyncKeyState(key) < 0;                 \
    if (!wasCtrl##label##Pressed && isCtrl##label##Pressed) {                                                          \
        log = true;                                                                                                    \
        action;                                                                                                        \
    }                                                                                                                  \
    wasCtrl##label##Pressed = isCtrl##label##Pressed;

                DEBUG_ACTION(SharpenLess, 'J', {
                    if (!GetAsyncKeyState(VK_SHIFT)) {
                        m_sharpenFocusView = std::clamp(m_sharpenFocusView + 0.1f, 0.f, 1.f);
                    } else {
                        m_horizontalFocusWideningMultiplier =
                            std::clamp(m_horizontalFocusWideningMultiplier + 0.05f, 0.f, 2.f);
                    }
                });
                DEBUG_ACTION(SharpenMore, 'U', {
                    if (!GetAsyncKeyState(VK_SHIFT)) {
                        m_sharpenFocusView = std::clamp(m_sharpenFocusView - 0.1f, 0.f, 1.f);
                    } else {
                        m_horizontalFocusWideningMultiplier =
                            std::clamp(m_horizontalFocusWideningMultiplier - 0.05f, 0.f, 2.f);
                    }
                });
                DEBUG_ACTION(ToggleSharpen, 'N', {
                    static float lastSharpenFocusView = m_sharpenFocusView;
                    if (m_sharpenFocusView) {
                        lastSharpenFocusView = m_sharpenFocusView;
                        m_sharpenFocusView = 0;
                    } else {
                        m_sharpenFocusView = lastSharpenFocusView;
                    }
                });
                DEBUG_ACTION(SmoothenThicknessLess, 'I', {
                    if (!GetAsyncKeyState(VK_SHIFT)) {
                        m_smoothenFocusViewEdges = std::clamp(m_smoothenFocusViewEdges + 0.01f, 0.f, 1.f);
                    } else {
                        m_verticalFocusWideningMultiplier =
                            std::clamp(m_verticalFocusWideningMultiplier + 0.05f, 0.f, 2.f);
                    }
                });
                DEBUG_ACTION(SmoothenThicknessMore, 'K', {
                    if (!GetAsyncKeyState(VK_SHIFT)) {
                        m_smoothenFocusViewEdges = std::clamp(m_smoothenFocusViewEdges - 0.01f, 0.f, 1.f);
                    } else {
                        m_verticalFocusWideningMultiplier =
                            std::clamp(m_verticalFocusWideningMultiplier - 0.05f, 0.f, 2.f);
                    }
                });
                DEBUG_ACTION(ToggleSmoothen, 'M', {
                    static float lastSmoothenFocusViewEdges = m_smoothenFocusViewEdges;
                    if (m_smoothenFocusViewEdges) {
                        lastSmoothenFocusViewEdges = m_smoothenFocusViewEdges;
                        m_smoothenFocusViewEdges = 0;
                    } else {
                        m_smoothenFocusViewEdges = lastSmoothenFocusViewEdges;
                    }
                });
                DEBUG_ACTION(VerticalFocusOffsetUp, 'O', {
                    if (!GetAsyncKeyState(VK_SHIFT)) {
                        m_verticalFocusOffset = std::clamp(m_verticalFocusOffset + 0.01f, -1.f, 1.f);
                    } else {
                        m_horizontalFocusOffset = std::clamp(m_horizontalFocusOffset + 0.01f, -1.f, 1.f);
                    }
                });
                DEBUG_ACTION(VerticalFocusOffsetDown, 'L', {
                    if (!GetAsyncKeyState(VK_SHIFT)) {
                        m_verticalFocusOffset = std::clamp(m_verticalFocusOffset - 0.01f, -1.f, 1.f);
                    } else {
                        m_horizontalFocusOffset = std::clamp(m_horizontalFocusOffset - 0.01f, -1.f, 1.f);
                    }
                });

                if (log) {
                    Log(fmt::format("sharpen_focus_view={:.1f}\n", m_sharpenFocusView));
                    Log(fmt::format("smoothen_focus_view_edges={:.2f}\n", m_smoothenFocusViewEdges));
                    Log(fmt::format("horizontal_focus_offset={:.2f}\n", m_horizontalFocusOffset));
                    Log(fmt::format("vertical_focus_offset={:.2f}\n", m_verticalFocusOffset));
                    Log(fmt::format("focus_horizontal_widening_multiplier={:.2f}\n",
                                    m_horizontalFocusWideningMultiplier));
                    Log(fmt::format("focus_vertical_widening_multiplier={:.2f}\n", m_verticalFocusWideningMultiplier));
                }
            }
        }

        const std::string& GetApplicationExecutableName() const {
            return m_applicationExecutableName;
        }

#ifndef LAYER_EMBED
        void PublishDefaultSettings() {
            ipc::DefaultSettings settings{};
            settings.peripheralMultiplier = m_peripheralPixelDensity;
            settings.focusMultiplier = m_focusPixelDensity;
            settings.horizontalFixedSection = m_horizontalFovSection[0];
            settings.verticalFixedSection = m_verticalFovSection[0];
            settings.horizontalFocusSection = m_horizontalFovSection[1];
            settings.verticalFocusSection = m_verticalFovSection[1];
            settings.verticalFixedOffset = m_verticalFixedOffset;
            settings.verticalFocusOffset = m_verticalFocusOffset;
            settings.sharpenFocusView = m_sharpenFocusView;
            settings.turboMode = m_useTurboMode;
            settings.unadvertise = m_unadvertiseQuadViews;
            settings.debugFocusView = m_debugFocusView;
            settings.depthConvergence = m_useDepthConvergence;
            m_applicationPublisher.publishDefaultSettings(settings);
        }
#endif

        void LoadConfiguration(const std::filesystem::path& configPath, bool defaultsOnly = false) {
            // Look in %LocalAppData% first, then fallback to your installation folder.
            if (!defaultsOnly) {
                Log(fmt::format("Trying to locate configuration file at '{}'...\n", configPath.string()));
            }
            std::ifstream configFile;
            configFile.open(configPath);
            if (configFile.is_open()) {
                bool active = true;
                unsigned int lineNumber = 0;
                std::string line;
                while (std::getline(configFile, line)) {
                    lineNumber++;
                    active = ParseConfigurationStatement(line, lineNumber, active, defaultsOnly);
                }
                configFile.close();
            } else if (!defaultsOnly) {
                Log("Not found\n");
            }
        }

        // Only ignores the case of ASCII letters, since the names and the file can use different encodings.
        static bool ContainsIgnoreCase(std::string_view text, std::string_view substring) {
            const auto toLower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
            return substring.empty() ||
                   std::search(text.begin(), text.end(), substring.begin(), substring.end(), [&](char a, char b) {
                       return toLower(a) == toLower(b);
                   }) != text.end();
        }

        bool
        ParseConfigurationStatement(const std::string& line, unsigned int lineNumber, bool active, bool defaultsOnly) {
            try {
                if (line.empty()) {
                    return active;
                }

                // Handle comments.
                if ((line[0] == '/' && line.size() > 1 && line[1] == '/') || line[0] == '#') {
                    return active;
                }

                // Toggle active section.
                if (line[0] == '[' && line[line.size() - 1] == ']') {
                    if (line.substr(1, 4) == "app:") {
                        return ContainsIgnoreCase(GetApplicationName(), line.substr(5, line.size() - 6));
                    } else if (line.substr(1, 4) == "exe:") {
                        const std::string name = line.substr(5, line.size() - 6);
                        // A leading slash (not valid in a filename) requests a full.
                        if (!name.empty() && name[0] == '/') {
                            return !defaultsOnly &&
                                   CompareStringOrdinal(std::filesystem::path(name.substr(1)).c_str(),
                                                        -1,
                                                        std::filesystem::path(GetApplicationExecutableName()).c_str(),
                                                        -1,
                                                        TRUE) == CSTR_EQUAL;
                        }
                        return ContainsIgnoreCase(GetApplicationExecutableName(), name);
                    } else {
                        const std::string name = line.substr(1, line.size() - 2);
                        return ContainsIgnoreCase(m_runtimeName, name) || ContainsIgnoreCase(m_systemName, name);
                    }
                }

                // Skip sections not for the current runtime.
                if (!active) {
                    return active;
                }

                const auto offset = line.find('=');
                if (offset != std::string::npos) {
                    const std::string name = line.substr(0, offset);
                    const std::string value = line.substr(offset + 1);

                    bool parsed = false;
                    if (name == "peripheral_multiplier") {
                        m_peripheralPixelDensity = std::max(0.1f, std::stof(value));
                        parsed = true;
                    } else if (name == "focus_multiplier") {
                        m_focusPixelDensity = std::max(0.1f, std::stof(value));
                        parsed = true;
                    } else if (name == "horizontal_fixed_section") {
                        m_horizontalFovSection[0] = std::clamp(std::stof(value), 0.1f, 0.9f);
                        parsed = true;
                    } else if (name == "vertical_fixed_section") {
                        m_verticalFovSection[0] = std::clamp(std::stof(value), 0.1f, 0.9f);
                        parsed = true;
                    } else if (name == "horizontal_focus_section") {
                        m_horizontalFovSection[1] = std::clamp(std::stof(value), 0.1f, 0.9f);
                        parsed = true;
                    } else if (name == "vertical_focus_section") {
                        m_verticalFovSection[1] = std::clamp(std::stof(value), 0.1f, 0.9f);
                        parsed = true;
                    } else if (name == "horizontal_fixed_offset") {
                        m_horizontalFixedOffset = std::clamp(std::stof(value), -0.5f, 0.5f);
                        parsed = true;
                    } else if (name == "vertical_fixed_offset") {
                        m_verticalFixedOffset = std::clamp(std::stof(value), -0.5f, 0.5f);
                        parsed = true;
                    } else if (name == "horizontal_focus_offset") {
                        m_horizontalFocusOffset = std::clamp(std::stof(value), -0.5f, 0.5f);
                        parsed = true;
                    } else if (name == "vertical_focus_offset") {
                        m_verticalFocusOffset = std::clamp(std::stof(value), -0.5f, 0.5f);
                        parsed = true;
                    } else if (name == "horizontal_focus_widening_multiplier") {
                        m_horizontalFocusWideningMultiplier = std::clamp(std::stof(value), 0.f, 2.f);
                        parsed = true;
                    } else if (name == "vertical_focus_widening_multiplier") {
                        m_verticalFocusWideningMultiplier = std::clamp(std::stof(value), 0.f, 2.f);
                        parsed = true;
                    } else if (name == "focus_widening_deadzone") {
                        m_focusWideningDeadzone = std::clamp(std::stof(value), 0.f, 0.5f);
                        parsed = true;
                    } else if (name == "prefer_foveated_rendering") {
                        m_preferFoveatedRendering = std::stoi(value);
                        parsed = true;
                    } else if (name == "force_no_eye_tracking") {
                        m_forceNoEyeTracking = std::stoi(value);
                        parsed = true;
#ifndef LAYER_EMBED
                    } else if (name == "force_focus_fov_quirk") {
                        m_needFocusFovCorrectionQuirk = m_needFocusFovCorrectionQuirk || std::stoi(value);
                        parsed = true;
                    } else if (name == "force_unity_quad_views") {
                        m_forceUnityQuadViews = std::stoi(value);
                        parsed = true;
                    } else if (name == "unity_renderer") {
                        m_enableUnityRenderer = std::stoi(value);
                        parsed = true;
#endif
                    } else if (name == "smoothen_focus_view_edges") {
                        m_smoothenFocusViewEdges = std::clamp(std::stof(value), 0.f, 0.5f);
                        parsed = true;
                    } else if (name == "sharpen_focus_view") {
                        m_sharpenFocusView = std::clamp(std::stof(value), 0.f, 1.f);
                        parsed = true;
                    } else if (name == "fov_tangent_x") {
                        m_fovTangentX = std::clamp(std::stof(value), 0.1f, 1.f);
                        parsed = true;
                    } else if (name == "fov_tangent_y") {
                        m_fovTangentY = std::clamp(std::stof(value), 0.1f, 1.f);
                        parsed = true;
#ifndef LAYER_EMBED
                    } else if (name == "depth_convergence") {
                        m_useDepthConvergence = std::stoi(value);
                        parsed = true;
                    } else if (name == "turbo_mode") {
                        m_useTurboMode = std::stoi(value);
                        parsed = true;
#endif
                    } else if (name == "unadvertise") {
                        m_unadvertiseQuadViews = std::stoi(value);
                        parsed = true;
                    } else if (name == "debug_simulate_tracking") {
                        m_debugSimulateTracking = std::stoi(value);
                        parsed = true;
                    } else if (name == "debug_focus_view") {
                        m_debugFocusView = std::stoi(value);
                        parsed = true;
                    } else if (name == "debug_eye_gaze") {
                        m_debugEyeGaze = std::stoi(value);
                        parsed = true;
                    } else if (name == "debug_keys") {
                        m_debugKeys = std::stoi(value);
                        parsed = true;
                    } else if (!defaultsOnly) {
                        Log("L%u: Unrecognized option\n", lineNumber);
                    }

                    if (parsed && !defaultsOnly) {
                        Log(fmt::format("  Found option '{}={}'\n", name, value));
                    }
                } else if (!defaultsOnly) {
                    Log("L%u: Improperly formatted option\n", lineNumber);
                }
            } catch (...) {
                if (!defaultsOnly) {
                    Log("L%u: Parsing error\n", lineNumber);
                }
            }

            return active;
        }

#ifndef LAYER_EMBED
        void beginPerformanceMeasurement() {
            if (!m_isUiRunning) {
                return;
            }

            // The GPU timers only touch the application's device once the UI wants them.
            if (m_createAppGpuTimer) {
                createAppGpuTimers();
            }

            m_appFrameBeginTime = std::chrono::steady_clock::now();

            if (m_appGpuTimer[0]) {
                auto& timer = m_appGpuTimer[m_appGpuTimerIndex];
                if (m_isAppGpuTimerRunning) {
                    // The previous frame was never ended (discarded frame).
                    timer->stop();
                } else if (const uint64_t duration = timer->query()) {
                    // This is the oldest timer. Its result is lost if not available by now.
                    m_applicationPublisher.addGpuFrameTime(duration);
                }
                timer->start();
                m_isAppGpuTimerRunning = true;
            }
        }

        void createAppGpuTimers() {
            TraceLoggingWrite(g_traceProvider, "CreateAppGpuTimers");

            for (auto& timer : m_appGpuTimer) {
                timer = m_createAppGpuTimer();
            }
            m_createAppGpuTimer = nullptr;

            const bool success = std::all_of(
                std::begin(m_appGpuTimer), std::end(m_appGpuTimer), [](const auto& timer) { return !!timer; });
            if (!success) {
                for (auto& timer : m_appGpuTimer) {
                    timer.reset();
                }
                Log("Failed to create the GPU timers, GPU frame times will not be available\n");
            }

            TraceLoggingWrite(g_traceProvider, "CreateAppGpuTimers", TLArg(success, "Success"));
        }

        void endPerformanceMeasurement(std::chrono::time_point<std::chrono::steady_clock> now) {
            if (m_appFrameBeginTime) {
                m_applicationPublisher.addCpuFrameTime(
                    std::chrono::duration_cast<std::chrono::microseconds>(now - *m_appFrameBeginTime).count());
                m_appFrameBeginTime.reset();
            }
            if (m_isAppGpuTimerRunning) {
                m_appGpuTimer[m_appGpuTimerIndex]->stop();
                m_appGpuTimerIndex = (m_appGpuTimerIndex + 1) % std::size(m_appGpuTimer);
                m_isAppGpuTimerRunning = false;
            }

            if (now - m_lastUiCheck >= 1s) {
                m_isUiRunning = ipc::isUiRunning();
                m_lastUiCheck = now;
            }
        }
#endif

        bool isSystemHandled(XrSystemId systemId) const {
            return systemId == m_systemId;
        }

        bool isSessionHandled(XrSession session) const {
            return session == m_session;
        }

        XrPath getEyeGazeProfilePath() {
            if (m_eyeGazeProfilePath == XR_NULL_PATH) {
                CHECK_XRCMD(OpenXrApi::xrStringToPath(
                    GetXrInstance(), "/interaction_profiles/ext/eye_gaze_interaction", &m_eyeGazeProfilePath));
            }
            return m_eyeGazeProfilePath;
        }

        bool isRenderingNeeded() const {
            return m_requestedQuadViews || m_useFovTangent || canUseUnityFocusViews();
        }

        enum Tracker {
            None = 0,
            SimulatedTracking,
            EyeGazeInteraction,
        };

        std::string m_applicationExecutableName;
        bool m_bypassApiLayer{false};
        bool m_requestedQuadViews{false};
        bool m_useQuadViews{false};
        bool m_requestedFoveatedRendering{false};
        bool m_requestedDepthSubmission{false};
        bool m_requestedD3D11{false};
        bool m_requestedD3D12{false};
        bool m_requestedVulkan{false};
#ifdef _WIN64
        VkInstance m_vulkanInstance{VK_NULL_HANDLE};
        VkDevice m_vulkanDevice{VK_NULL_HANDLE};
        PFN_vkGetInstanceProcAddr m_vulkanGetInstanceProcAddr{nullptr};
        std::vector<const char*> m_vulkanDeviceExtensions;
#endif
        bool m_useFovTangent{false};
        bool m_isUnityHooked{false};
        bool m_useUnityFocusViews{false};
        ipc::QuadViewsSignal m_quadViewsSignal;
        std::string m_runtimeName;
        XrSystemId m_systemId{XR_NULL_SYSTEM_ID};
        std::string m_systemName;
        bool m_loggedResolution{false};
        Tracker m_trackerType{Tracker::None};

        float m_peripheralPixelDensity{0.4f};
        float m_focusPixelDensity{1.1f};
        // [0] = non-foveated, [1] = foveated
        float m_horizontalFovSection[2]{0.5f, 0.33f};
        float m_verticalFovSection[2]{0.45f, 0.31f};
        float m_horizontalFocusOffset{0.f};
        float m_verticalFocusOffset{-0.04f};
        float m_horizontalFixedOffset{0.f};
        float m_verticalFixedOffset{0.f};
        float m_horizontalFocusWideningMultiplier{0.5f};
        float m_verticalFocusWideningMultiplier{0.2f};
        float m_focusWideningDeadzone{0.15f};
        bool m_preferFoveatedRendering{true};
        bool m_forceNoEyeTracking{false};
        float m_smoothenFocusViewEdges{0.2f};
        float m_sharpenFocusView{0.2f};
        float m_fovTangentX{1.f};
        float m_fovTangentY{1.f};
#ifndef LAYER_EMBED
        bool m_useTurboMode{false};
        bool m_isDepthSubmitted{false};
#endif
        bool m_useDepthConvergence{true};
        bool m_unadvertiseQuadViews{false};
        bool m_hasBrokenUnityQuadViews{false};

        bool m_needComputeBaseFov{true};
        XrFovf m_cachedEyeFov[xr::QuadView::Count]{};
        XrPosef m_cachedEyePoses[xr::StereoView::Count]{};
        XrVector2f m_centerOfFov[xr::StereoView::Count]{};
        XrVector2f m_eyeGaze[xr::StereoView::Count]{};
        XrVector2f m_projectedGaze[xr::StereoView::Count]{};

        XrExtent2Di m_fullFovResolution{};
#ifndef LAYER_EMBED
        ipc::StereoView m_stereoView{};
#endif

        // IMPORTANT: Must be destroyed after all the resources below.
        nvrhi::DeviceHandle m_applicationDevice;

        std::mutex m_swapchainsMutex;
        std::unordered_map<XrSwapchain, Swapchain> m_swapchains;
        Swapchain m_unityFocusSwapchains[xr::StereoView::Count];

        std::mutex m_spacesMutex;
        std::set<XrSpace> m_gazeSpaces;

        XrSession m_session{XR_NULL_HANDLE};

        XrActionSet m_eyeTrackerActionSet{XR_NULL_HANDLE};
        XrPath m_eyeGazeProfilePath{XR_NULL_PATH};
        std::vector<XrActionSuggestedBinding> m_appEyeGazeBindings;
        std::deque<XrEventDataVisibilityMaskChangedKHR> m_pendingVisibilityMaskEvents;
        XrAction m_eyeGazeAction{XR_NULL_HANDLE};
        XrSpace m_eyeSpace{XR_NULL_HANDLE};
        XrSpace m_viewSpace{XR_NULL_HANDLE};

        bool m_needPollEvent{true};
        bool m_needAttachActionSets{true};
        bool m_needSyncActions{true};
        uint64_t m_framesElapsed{0};

        ComPtr<ID3D11DeviceContext1> m_d3d11RenderContext;
        ComPtr<ID3DDeviceContextState> m_d3d11ContextState;
        nvrhi::SamplerHandle m_linearClampSampler;
        nvrhi::RenderState m_projectionRenderState;
        nvrhi::BufferHandle m_projectionVSConstants;
        nvrhi::BufferHandle m_projectionPSConstants;
        nvrhi::ShaderHandle m_projectionVS;
        nvrhi::ShaderHandle m_projectionPS;
        nvrhi::BindingLayoutHandle m_projectionBindingLayout;
        nvrhi::GraphicsPipelineHandle m_projectionPSO;
        nvrhi::CommandListHandle m_commandList;
        nvrhi::TextureHandle m_blankTexture;

        struct DepthProbe {
            nvrhi::StagingTextureHandle readback;
            nvrhi::EventQueryHandle query;
            bool inFlight{false};
            XrTime displayTime{0};
            float minDepth{0.f};
            float maxDepth{1.f};
            float nearDiopters{0.f};
            float farDiopters{0.f};
            float cosine{1.f};
        };
        nvrhi::BufferHandle m_depthProbeConstants;
        nvrhi::ShaderHandle m_depthProbePS;
        nvrhi::BindingLayoutHandle m_depthProbeBindingLayout;
        nvrhi::GraphicsPipelineHandle m_depthProbePSO;
        nvrhi::TextureHandle m_depthProbeTarget;
        nvrhi::FramebufferHandle m_depthProbeFramebuffer;
        DepthProbe m_depthProbes[3];
        uint32_t m_depthProbeIndex{0};
        XrTime m_lastDepthProbeTime{0};
        std::atomic<float> m_convergenceDiopters{DefaultConvergenceDiopters};

        std::mutex m_frameMutex;
        XrTime m_waitedFrameTime{0};

#ifndef LAYER_EMBED
        // Turbo mode.
        std::mutex m_asyncWaitMutex;
        std::shared_future<void> m_asyncWaitPromise;
        XrTime m_lastPredictedDisplayTime{0};
        XrTime m_lastPredictedDisplayPeriod{0};
        bool m_lastShouldRender{true};
        bool m_asyncWaitPolled{false};
        bool m_asyncWaitCompleted{false};
        uint32_t m_appFramesInFlight{0};
        uint32_t m_realWaitsNotBegun{0};
        bool m_isFrameBegun{false};
        bool m_isRealWaitInProgress{false};
        std::condition_variable m_realWaitDone;
#endif

        bool m_needDeferredSwapchainReleaseQuirk{false};
        bool m_needFovSignQuirk{false};

#ifndef LAYER_EMBED
        // FOV submission quirk.
        bool m_needFocusFovCorrectionQuirk{false};
        bool m_forceUnityQuadViews{false};
        bool m_enableUnityRenderer{true};
#ifdef _WIN64
        unity::IDisplayHook* m_unityDisplay{nullptr};
#endif
        std::mutex m_focusFovMutex;
        std::map<XrTime, std::pair<XrFovf, XrFovf>> m_focusFovForDisplayTime;
#endif

        bool m_isSupportedGraphicsApi{false};

        // For logging useful warnings when eye tracking is not usable.
        std::chrono::time_point<std::chrono::steady_clock> m_lastGoodEyeTrackingData{};
        std::optional<XrVector3f> m_lastGoodEyeGaze;
        bool m_loggedEyeTrackingWarning{false};

        bool m_debugFocusView{false};
        bool m_debugEyeGaze{false};
        bool m_debugSimulateTracking{false};
        bool m_debugKeys{false};

#ifndef LAYER_EMBED
        std::unique_ptr<CpuTimer> m_appFrameCpuTimer;
        std::unique_ptr<CpuTimer> m_appRenderCpuTimer;

        uint64_t m_lastAppRenderCpuTime{0};
        std::deque<std::chrono::time_point<std::chrono::steady_clock>> m_frameTimes;

        nvrhi::TimerQueryHandle m_compositionTimer[3 * xr::StereoView::Count];
        bool m_compositionTimerInFlight[3 * xr::StereoView::Count]{};
        uint32_t m_compositionTimerIndex{0};

        // For the companion UI.
        ipc::ApplicationPublisher m_applicationPublisher;
        bool m_isUiRunning{false};
        std::chrono::time_point<std::chrono::steady_clock> m_lastUiCheck{};
        std::optional<std::chrono::time_point<std::chrono::steady_clock>> m_appFrameBeginTime;
        std::unique_ptr<IGpuTimer> m_appGpuTimer[3];
        std::function<std::unique_ptr<IGpuTimer>()> m_createAppGpuTimer;
        uint32_t m_appGpuTimerIndex{0};
        bool m_isAppGpuTimerRunning{false};
#endif
    };

    // This method is required by the framework to instantiate your OpenXrApi implementation.
    OpenXrApi* GetInstance() {
        if (!g_instance) {
            g_instance = std::make_unique<OpenXrLayer>();
        }
        return g_instance.get();
    }

} // namespace openxr_api_layer

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    switch (ul_reason_for_call) {
    case DLL_PROCESS_ATTACH:
        TraceLoggingRegister(openxr_api_layer::log::g_traceProvider);
        break;

    case DLL_PROCESS_DETACH:
        // On process termination, leak the layer: releasing GPU resources now could hang or crash.
        if (lpReserved) {
            (void)openxr_api_layer::g_instance.release();
        }
        TraceLoggingUnregister(openxr_api_layer::log::g_traceProvider);
        break;

    case DLL_THREAD_ATTACH:
    case DLL_THREAD_DETACH:
        break;
    }
    return TRUE;
}
