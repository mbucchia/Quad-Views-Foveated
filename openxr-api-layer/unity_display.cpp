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
#include "unity_display.h"
#include <log.h>
#include <util.h>

#if !defined(LAYER_EMBED) && defined(_WIN64)

#include <detours.h>

#include <IUnityInterface.h>
#include <XR/IUnityXRDisplay.h>

namespace {

    using namespace openxr_api_layer::log;

    // Most plugins use private versions of the display interface. Their layouts were found by inspection.
    enum class DisplayVersion { Unknown, V1, V2, V3 };

    // In the order that Unity requests them.
    struct DisplayInterface {
        UnityInterfaceGUID guid;
        DisplayVersion version;
    };
    const DisplayInterface DisplayInterfaces[] = {
        {{0xb779a824c3a04cbeULL, 0x8df24067ecaab7aaULL}, DisplayVersion::Unknown},
        {{0x7dee4aab20644831ULL, 0x92dddc65493b46bfULL}, DisplayVersion::V3},
        {{0xe0f8d3b3decc4ae3ULL, 0xabb9eaef54315fc4ULL}, DisplayVersion::V3},
        {{0xf65c21c8d94f48a6ULL, 0xb0fa3ac9639bc791ULL}, DisplayVersion::V2},
        {UNITY_GET_INTERFACE_GUID(IUnityXRDisplayInterface), DisplayVersion::V1},
    };

    // The V2 and V3 interfaces add shading rate (like UnityXRRenderTextureDesc in the plugin's C# API) and padding.
    struct UnityXRRenderTextureDescV2 {
        UnityXRRenderTextureFormat colorFormat;
        UnityXRTextureData color;
        void* unknown1;
        UnityXRDepthTextureFormat depthFormat;
        UnityXRTextureData depth;
        void* unknown2;
        int32_t shadingRateFormat;
        UnityXRTextureData shadingRate;
        void* unknown3;
        uint32_t width;
        uint32_t height;
        uint32_t textureArrayLength;
        uint32_t flags;
    };
    static_assert(sizeof(UnityXRRenderTextureDescV2) == 0x58);
    static_assert(offsetof(UnityXRRenderTextureDescV2, depth) == 0x20);
    static_assert(offsetof(UnityXRRenderTextureDescV2, width) == 0x48);

    using UnityXRRenderPass = UnityXRNextFrameDesc::UnityXRRenderPass;
    using UnityXRRenderParams = UnityXRRenderPass::UnityXRRenderParams;
    using UnityXRCullingPass = UnityXRNextFrameDesc::UnityXRCullingPass;

    // The V2 interface adds motion vectors.
    struct UnityXRRenderPassV2 {
        UnityXRRenderTextureId textureId;
        UnityXRRenderTextureId motionVectorTextureId;
        uint32_t cullingPassIndex;
        UnityXRRenderParams renderParams[kUnityXRMaxNumUnityXRRenderParams];
        int32_t renderParamsCount;
    };

    // The V3 interface adds a pointer, likely for foveation.
    struct UnityXRRenderPassV3 {
        UnityXRRenderTextureId textureId;
        UnityXRRenderTextureId motionVectorTextureId;
        uint32_t cullingPassIndex;
        void* unknown;
        UnityXRRenderParams renderParams[kUnityXRMaxNumUnityXRRenderParams];
        int32_t renderParamsCount;
    };

    template <typename RenderPass>
    struct UnityXRNextFrameDescT {
        RenderPass renderPasses[kUnityXRMaxNumRenderPasses];
        UnityXRCullingPass cullingPasses[kUnityXRMaxNumRenderPasses];
        int32_t renderPassesCount;
    };
    using UnityXRNextFrameDescV2 = UnityXRNextFrameDescT<UnityXRRenderPassV2>;
    using UnityXRNextFrameDescV3 = UnityXRNextFrameDescT<UnityXRRenderPassV3>;

    static_assert(sizeof(UnityXRRenderPass) == 0xfc);
    static_assert(offsetof(UnityXRNextFrameDesc, cullingPasses) == 0x3f0);
    static_assert(offsetof(UnityXRNextFrameDesc, renderPassesCount) == 0x580);
    static_assert(sizeof(UnityXRRenderPassV2) == 0x100);
    static_assert(offsetof(UnityXRNextFrameDescV2, cullingPasses) == 0x400);
    static_assert(offsetof(UnityXRNextFrameDescV2, renderPassesCount) == 0x590);
    static_assert(sizeof(UnityXRRenderPassV3) == 0x110);
    static_assert(offsetof(UnityXRRenderPassV3, renderParams) == 0x18);
    static_assert(offsetof(UnityXRNextFrameDescV3, cullingPasses) == 0x440);
    static_assert(offsetof(UnityXRNextFrameDescV3, renderPassesCount) == 0x5d0);

    using PFN_PopulateNextFrameDesc = decltype(UnityXRDisplayGraphicsThreadProvider::PopulateNextFrameDesc);

    struct CodeRange {
        const uint8_t* begin{nullptr};
        const uint8_t* end{nullptr};

        explicit CodeRange(HMODULE module) {
            const uint8_t* const base = reinterpret_cast<const uint8_t*>(module);
            const auto dosHeader = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            const auto ntHeaders = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dosHeader->e_lfanew);
            begin = base + ntHeaders->OptionalHeader.BaseOfCode;
            end = begin + ntHeaders->OptionalHeader.SizeOfCode;
        }

        bool contains(const void* address) const {
            return address >= begin && address < end;
        }

        bool references(uint64_t value) const {
            const uint8_t* const bytes = reinterpret_cast<const uint8_t*>(&value);
            return std::search(begin, end, bytes, bytes + sizeof(value)) != end;
        }
    };

    void* ReadPointer(const void* address) {
        void* value = nullptr;
        SIZE_T count = 0;
        return ReadProcessMemory(GetCurrentProcess(), address, &value, sizeof(value), &count) ? value : nullptr;
    }

    IUnityInterfaces* GetUnityInterfaces(const UnityXRDisplayGraphicsThreadProvider& provider,
                                         const CodeRange& playerCode) {
        TraceLoggingWrite(g_traceProvider, "Unity_GetUnityInterfaces", TLPArg(provider.userData, "UserData"));

        // The user data of the provider begins with a pointer to the Unity interfaces.
        void* const interfaces = provider.userData ? ReadPointer(provider.userData) : nullptr;
        IUnityInterfaces* const result = interfaces && playerCode.contains(ReadPointer(interfaces))
                                             ? static_cast<IUnityInterfaces*>(interfaces)
                                             : nullptr;
        TraceLoggingWrite(g_traceProvider, "Unity_GetUnityInterfaces", TLPArg(result, "Interfaces"));
        return result;
    }

    class IFocusTexture {
      public:
        virtual ~IFocusTexture() = default;

        virtual bool isCompatible(IUnknown* reference, const XrExtent2Di& resolution) const = 0;
        virtual IUnknown* getNative() const = 0;
    };

    class D3D11FocusTexture : public IFocusTexture {
      public:
        static std::unique_ptr<IFocusTexture> Create(ID3D11Texture2D* reference, const XrExtent2Di& resolution) {
            TraceLoggingWrite(g_traceProvider,
                              "Unity_D3D11FocusTexture_Create",
                              TLPArg(reference, "Reference"),
                              TLArg(resolution.width, "Width"),
                              TLArg(resolution.height, "Height"));

            ComPtr<ID3D11Device> device;
            reference->GetDevice(&device);
            const D3D11_TEXTURE2D_DESC desc = GetDesc(reference, resolution);

            ComPtr<ID3D11Texture2D> texture;
            const HRESULT hr = device->CreateTexture2D(&desc, nullptr, &texture);
            if (FAILED(hr)) {
                ErrorLog(fmt::format("Unity: failed to create the focus texture ({:08x})\n", (uint32_t)hr));
                TraceLoggingWrite(g_traceProvider, "Unity_D3D11FocusTexture_Create", TLPArg(nullptr, "Texture"));
                return {};
            }

            Log(fmt::format("Unity: created focus texture {}x{}x{} (format {}, Direct3D 11)\n",
                            desc.Width,
                            desc.Height,
                            desc.ArraySize,
                            (int)desc.Format));

            TraceLoggingWrite(g_traceProvider, "Unity_D3D11FocusTexture_Create", TLPArg(texture.Get(), "Texture"));

            return std::unique_ptr<IFocusTexture>(new D3D11FocusTexture(texture.Get()));
        }

        bool isCompatible(IUnknown* reference, const XrExtent2Di& resolution) const override {
            TraceLoggingWrite(g_traceProvider,
                              "Unity_D3D11FocusTexture_IsCompatible",
                              TLPArg(m_texture.Get(), "Texture"),
                              TLPArg(reference, "Reference"),
                              TLArg(resolution.width, "Width"),
                              TLArg(resolution.height, "Height"));

            ComPtr<ID3D11Texture2D> referenceTexture;
            if (FAILED(reference->QueryInterface(IID_PPV_ARGS(&referenceTexture)))) {
                TraceLoggingWrite(g_traceProvider, "Unity_D3D11FocusTexture_IsCompatible", TLArg(false, "Compatible"));
                return false;
            }

            ComPtr<ID3D11Device> referenceDevice;
            referenceTexture->GetDevice(&referenceDevice);
            ComPtr<ID3D11Device> device;
            m_texture->GetDevice(&device);

            const D3D11_TEXTURE2D_DESC expectedDesc = GetDesc(referenceTexture.Get(), resolution);
            D3D11_TEXTURE2D_DESC desc;
            m_texture->GetDesc(&desc);

            const bool compatible = device == referenceDevice && !memcmp(&desc, &expectedDesc, sizeof(desc));
            TraceLoggingWrite(g_traceProvider, "Unity_D3D11FocusTexture_IsCompatible", TLArg(compatible, "Compatible"));

            return compatible;
        }

        IUnknown* getNative() const override {
            return m_texture.Get();
        }

      private:
        explicit D3D11FocusTexture(ID3D11Texture2D* texture) : m_texture(texture) {
        }

        static D3D11_TEXTURE2D_DESC GetDesc(ID3D11Texture2D* reference, const XrExtent2Di& resolution) {
            TraceLoggingWrite(g_traceProvider,
                              "Unity_D3D11FocusTexture_GetDesc",
                              TLPArg(reference, "Reference"),
                              TLArg(resolution.width, "Width"),
                              TLArg(resolution.height, "Height"));

            D3D11_TEXTURE2D_DESC desc;
            reference->GetDesc(&desc);
            desc.Width = resolution.width;
            desc.Height = resolution.height;
            desc.MipLevels = 1;
            desc.MiscFlags = 0;
            TraceLoggingWrite(g_traceProvider,
                              "Unity_D3D11FocusTexture_GetDesc",
                              TLArg(desc.Width, "Width"),
                              TLArg(desc.Height, "Height"),
                              TLArg(desc.ArraySize, "ArraySize"),
                              TLArg((int)desc.Format, "Format"),
                              TLArg(desc.SampleDesc.Count, "SampleCount"),
                              TLArg(desc.BindFlags, "BindFlags"));

            return desc;
        }

        const ComPtr<ID3D11Texture2D> m_texture;
    };

    class D3D12FocusTexture : public IFocusTexture {
      public:
        static std::unique_ptr<IFocusTexture> Create(ID3D12Resource* reference, const XrExtent2Di& resolution) {
            TraceLoggingWrite(g_traceProvider,
                              "Unity_D3D12FocusTexture_Create",
                              TLPArg(reference, "Reference"),
                              TLArg(resolution.width, "Width"),
                              TLArg(resolution.height, "Height"));

            ComPtr<ID3D12Device> device;
            if (FAILED(reference->GetDevice(IID_PPV_ARGS(&device)))) {
                TraceLoggingWrite(g_traceProvider, "Unity_D3D12FocusTexture_Create", TLPArg(nullptr, "Texture"));
                return {};
            }

            const D3D12_RESOURCE_DESC desc = GetDesc(reference, resolution);
            // Like swapchain images, the texture is in the render target state outside of rendering.
            const D3D12_HEAP_PROPERTIES heapProperties{D3D12_HEAP_TYPE_DEFAULT};
            ComPtr<ID3D12Resource> texture;
            const HRESULT hr = device->CreateCommittedResource(&heapProperties,
                                                               D3D12_HEAP_FLAG_NONE,
                                                               &desc,
                                                               D3D12_RESOURCE_STATE_RENDER_TARGET,
                                                               nullptr,
                                                               IID_PPV_ARGS(&texture));
            if (FAILED(hr)) {
                ErrorLog(fmt::format("Unity: failed to create the focus texture ({:08x})\n", (uint32_t)hr));
                TraceLoggingWrite(g_traceProvider, "Unity_D3D12FocusTexture_Create", TLPArg(nullptr, "Texture"));
                return {};
            }

            Log(fmt::format("Unity: created focus texture {}x{}x{} (format {}, Direct3D 12)\n",
                            desc.Width,
                            desc.Height,
                            desc.DepthOrArraySize,
                            (int)desc.Format));

            TraceLoggingWrite(g_traceProvider, "Unity_D3D12FocusTexture_Create", TLPArg(texture.Get(), "Texture"));

            return std::unique_ptr<IFocusTexture>(new D3D12FocusTexture(texture.Get()));
        }

        bool isCompatible(IUnknown* reference, const XrExtent2Di& resolution) const override {
            TraceLoggingWrite(g_traceProvider,
                              "Unity_D3D12FocusTexture_IsCompatible",
                              TLPArg(m_texture.Get(), "Texture"),
                              TLPArg(reference, "Reference"),
                              TLArg(resolution.width, "Width"),
                              TLArg(resolution.height, "Height"));

            ComPtr<ID3D12Resource> referenceTexture;
            if (FAILED(reference->QueryInterface(IID_PPV_ARGS(&referenceTexture)))) {
                TraceLoggingWrite(g_traceProvider, "Unity_D3D12FocusTexture_IsCompatible", TLArg(false, "Compatible"));
                return false;
            }

            ComPtr<ID3D12Device> referenceDevice;
            referenceTexture->GetDevice(IID_PPV_ARGS(&referenceDevice));
            ComPtr<ID3D12Device> device;
            m_texture->GetDevice(IID_PPV_ARGS(&device));

            const D3D12_RESOURCE_DESC expectedDesc = GetDesc(referenceTexture.Get(), resolution);
            // The alignment may differ once the resource is created.
            const D3D12_RESOURCE_DESC desc = m_texture->GetDesc();
            const bool compatible =
                device == referenceDevice && desc.Width == expectedDesc.Width && desc.Height == expectedDesc.Height &&
                desc.DepthOrArraySize == expectedDesc.DepthOrArraySize && desc.Format == expectedDesc.Format &&
                desc.SampleDesc.Count == expectedDesc.SampleDesc.Count && desc.Flags == expectedDesc.Flags;
            TraceLoggingWrite(g_traceProvider, "Unity_D3D12FocusTexture_IsCompatible", TLArg(compatible, "Compatible"));

            return compatible;
        }

        IUnknown* getNative() const override {
            return m_texture.Get();
        }

      private:
        explicit D3D12FocusTexture(ID3D12Resource* texture) : m_texture(texture) {
        }

        static D3D12_RESOURCE_DESC GetDesc(ID3D12Resource* reference, const XrExtent2Di& resolution) {
            TraceLoggingWrite(g_traceProvider,
                              "Unity_D3D12FocusTexture_GetDesc",
                              TLPArg(reference, "Reference"),
                              TLArg(resolution.width, "Width"),
                              TLArg(resolution.height, "Height"));

            D3D12_RESOURCE_DESC desc = reference->GetDesc();
            desc.Width = resolution.width;
            desc.Height = resolution.height;
            desc.MipLevels = 1;
            TraceLoggingWrite(g_traceProvider,
                              "Unity_D3D12FocusTexture_GetDesc",
                              TLArg(desc.Width, "Width"),
                              TLArg(desc.Height, "Height"),
                              TLArg(desc.DepthOrArraySize, "ArraySize"),
                              TLArg((int)desc.Format, "Format"),
                              TLArg(desc.SampleDesc.Count, "SampleCount"),
                              TLArg((int)desc.Flags, "Flags"));

            return desc;
        }

        const ComPtr<ID3D12Resource> m_texture;
    };

    std::unique_ptr<IFocusTexture> CreateFocusTexture(IUnknown* reference, const XrExtent2Di& resolution) {
        TraceLoggingWrite(g_traceProvider,
                          "Unity_CreateFocusTexture",
                          TLPArg(reference, "Reference"),
                          TLArg(resolution.width, "Width"),
                          TLArg(resolution.height, "Height"));

        // Pick the right API by inspecting the underlying COM interface.
        ComPtr<ID3D11Texture2D> d3d11Reference;
        ComPtr<ID3D12Resource> d3d12Reference;
        if (SUCCEEDED(reference->QueryInterface(IID_PPV_ARGS(&d3d11Reference)))) {
            auto texture = D3D11FocusTexture::Create(d3d11Reference.Get(), resolution);
            TraceLoggingWrite(g_traceProvider, "Unity_CreateFocusTexture", TLPArg(texture->getNative(), "Texture"));
            return texture;
        } else if (SUCCEEDED(reference->QueryInterface(IID_PPV_ARGS(&d3d12Reference)))) {
            auto texture = D3D12FocusTexture::Create(d3d12Reference.Get(), resolution);
            TraceLoggingWrite(g_traceProvider, "Unity_CreateFocusTexture", TLPArg(texture->getNative(), "Texture"));
            return texture;
        }

        ErrorLog("Unity: unsupported graphics API\n");

        TraceLoggingWrite(g_traceProvider, "Unity_CreateFocusTexture", TLPArg(nullptr, "Texture"));

        return {};
    }

    struct UnityFocusTexture {
        UnityXRRenderTextureId id{0};
        std::unique_ptr<IFocusTexture> texture;
    };

    enum class TextureStatus { NotReady, Ready, Failed };

    class DisplayHook : public openxr_api_layer::unity::IDisplayHook {
      public:
        bool find() {
            TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_Find");

            const HMODULE plugin = GetModuleHandleA("UnityOpenXR.dll");
            const HMODULE player = GetModuleHandleA("UnityPlayer.dll");
            if (!plugin || !player) {
                TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_Find", TLArg(false, "Found"));
                return false;
            }

            const CodeRange pluginCode(plugin);
            const CodeRange playerCode(player);

            ULONG_PTR stackLow, stackHigh;
            GetCurrentThreadStackLimits(&stackLow, &stackHigh);

            uint32_t matches = 0;
            UnityXRDisplayGraphicsThreadProvider provider{};
            for (ULONG_PTR address = reinterpret_cast<ULONG_PTR>(_AddressOfReturnAddress());
                 address + sizeof(UnityXRDisplayGraphicsThreadProvider) <= stackHigh;
                 address += sizeof(void*)) {
                const auto& candidate = *reinterpret_cast<const UnityXRDisplayGraphicsThreadProvider*>(address);
                const auto isCode = [&](const void* pointer) { return pluginCode.contains(pointer); };
                const auto isOptionalCode = [&](const void* pointer) { return !pointer || isCode(pointer); };
                if (!isCode(candidate.Start) || !isCode(candidate.SubmitCurrentFrame) ||
                    !isCode(candidate.PopulateNextFrameDesc) || !isOptionalCode(candidate.Stop) ||
                    !isOptionalCode(candidate.BlitToMirrorViewRenderTarget) ||
                    !GetUnityInterfaces(candidate, playerCode)) {
                    continue;
                }

                if (!matches || memcmp(&provider, &candidate, sizeof(candidate))) {
                    provider = candidate;
                    matches++;
                }
            }

            if (matches != 1) {
                Log(fmt::format("Unity: found {} display providers\n", matches));
                TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_Find", TLArg(false, "Found"));
                return false;
            }

            m_provider = provider;
            m_version = DisplayVersion::Unknown;
            IUnityInterfaces* const interfaces = GetUnityInterfaces(m_provider, playerCode);
            for (const auto& entry : DisplayInterfaces) {
                IUnityInterface* const display =
                    pluginCode.references(entry.guid.m_GUIDHigh) ? interfaces->GetInterface(entry.guid) : nullptr;
                if (display) {
                    // Only the beginning of the interface, which is the same for all versions, may be used.
                    m_display = reinterpret_cast<IUnityXRDisplayInterface*>(display);
                    m_version = entry.version;
                    Log(fmt::format("Unity: found display provider with interface {:016x}{:016x}\n",
                                    entry.guid.m_GUIDHigh,
                                    entry.guid.m_GUIDLow));
                    break;
                }
            }

            TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_Find", TLArg(true, "Found"));
            return true;
        }

        // We care about altering PopulateNextFrameDesc() so we can properly insert the new views.
        bool install() override {
            TraceLoggingWrite(g_traceProvider,
                              "Unity_DisplayHook_Install",
                              TLPArg(m_provider.PopulateNextFrameDesc, "PopulateNextFrameDesc"),
                              TLArg((int)m_version, "Version"));

            if (m_originalPopulateNextFrameDesc) {
                TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_Install", TLArg(true, "Installed"));
                return true;
            }

            if (m_version == DisplayVersion::Unknown) {
                Log("Unity: unsupported display interface\n");
                TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_Install", TLArg(false, "Installed"));
                return false;
            }

            // The loader unloads our DLL when the application destroys its instance, but the hook remains.
            HMODULE module;
            if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                    reinterpret_cast<LPCSTR>(&HookedPopulateNextFrameDesc),
                                    &module) ||
                !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN, "UnityOpenXR.dll", &module)) {
                ErrorLog("Unity: failed to pin modules\n");
                TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_Install", TLArg(false, "Installed"));
                return false;
            }

            s_instance = this;
            m_hookedVersion = m_version;
            m_originalPopulateNextFrameDesc = m_provider.PopulateNextFrameDesc;

            DetourTransactionBegin();
            DetourUpdateThread(GetCurrentThread());
            const LONG attachError =
                DetourAttach(reinterpret_cast<PVOID*>(&m_originalPopulateNextFrameDesc), HookedPopulateNextFrameDesc);
            const LONG error = attachError == NO_ERROR ? DetourTransactionCommit() : attachError;
            if (error != NO_ERROR) {
                if (attachError != NO_ERROR) {
                    DetourTransactionAbort();
                }
                m_originalPopulateNextFrameDesc = nullptr;
                ErrorLog(fmt::format("Unity: failed to hook PopulateNextFrameDesc() ({})\n", error));
                TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_Install", TLArg(false, "Installed"));
                return false;
            }

            Log("Unity: hooked PopulateNextFrameDesc()\n");
            TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_Install", TLArg(true, "Installed"));
            return true;
        }

        void enableFocusViews(const XrFovf (&fov)[xr::StereoView::Count], const XrExtent2Di& resolution) override {
            TraceLoggingWrite(g_traceProvider,
                              "Unity_DisplayHook_EnableFocusViews",
                              TLArg(xr::ToString(fov[xr::StereoView::Left]).c_str(), "LeftFov"),
                              TLArg(xr::ToString(fov[xr::StereoView::Right]).c_str(), "RightFov"),
                              TLArg(resolution.width, "Width"),
                              TLArg(resolution.height, "Height"));

            std::unique_lock lock(m_focusViewsMutex);
            m_focusFov[xr::StereoView::Left] = fov[xr::StereoView::Left];
            m_focusFov[xr::StereoView::Right] = fov[xr::StereoView::Right];
            m_focusResolution = resolution;
            m_isFocusViewsEnabled = true;
        }

        void disableFocusViews() override {
            TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_DisableFocusViews");

            std::unique_lock lock(m_focusViewsMutex);
            m_isFocusViewsEnabled = false;
            m_hasFocusViews = false;
            for (auto& view : m_focusViews) {
                view = {};
            }
        }

        void setFocusFov(const XrFovf (&fov)[xr::StereoView::Count]) override {
            TraceLoggingWrite(g_traceProvider,
                              "Unity_DisplayHook_SetFocusFov",
                              TLArg(xr::ToString(fov[xr::StereoView::Left]).c_str(), "LeftFov"),
                              TLArg(xr::ToString(fov[xr::StereoView::Right]).c_str(), "RightFov"));

            std::unique_lock lock(m_focusViewsMutex);
            m_focusFov[xr::StereoView::Left] = fov[xr::StereoView::Left];
            m_focusFov[xr::StereoView::Right] = fov[xr::StereoView::Right];
        }

        bool getFocusViews(openxr_api_layer::unity::FocusView (&views)[xr::StereoView::Count]) override {
            TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_GetFocusViews");

            std::unique_lock lock(m_focusViewsMutex);
            if (!m_hasFocusViews) {
                TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_GetFocusViews", TLArg(false, "HasFocusViews"));
                return false;
            }

            std::copy(std::begin(m_focusViews), std::end(m_focusViews), std::begin(views));
            TraceLoggingWrite(g_traceProvider,
                              "Unity_DisplayHook_GetFocusViews",
                              TLArg(true, "HasFocusViews"),
                              TLPArg(views[xr::StereoView::Left].texture.Get(), "LeftTexture"),
                              TLArg(views[xr::StereoView::Left].arraySlice, "LeftArraySlice"),
                              TLPArg(views[xr::StereoView::Right].texture.Get(), "RightTexture"),
                              TLArg(views[xr::StereoView::Right].arraySlice, "RightArraySlice"));

            return true;
        }

      private:
        static UnitySubsystemErrorCode UNITY_INTERFACE_API
        HookedPopulateNextFrameDesc(UnitySubsystemHandle handle,
                                    void* userData,
                                    const UnityXRFrameSetupHints* frameHints,
                                    UnityXRNextFrameDesc* nextFrame) {
            return s_instance->populateNextFrameDesc(handle, userData, frameHints, nextFrame);
        }

        UnitySubsystemErrorCode populateNextFrameDesc(UnitySubsystemHandle handle,
                                                      void* userData,
                                                      const UnityXRFrameSetupHints* frameHints,
                                                      UnityXRNextFrameDesc* nextFrame) {
            TraceLoggingWrite(g_traceProvider,
                              "Unity_DisplayHook_PopulateNextFrameDesc",
                              TLPArg(handle, "Handle"),
                              TLPArg(userData, "UserData"),
                              TLPArg(frameHints, "FrameHints"),
                              TLPArg(nextFrame, "NextFrame"));

            const UnitySubsystemErrorCode result =
                m_originalPopulateNextFrameDesc(handle, userData, frameHints, nextFrame);

            // Check the flavor of the structure to use.
            if (result == kUnitySubsystemErrorCodeSuccess && nextFrame) {
                switch (m_hookedVersion) {
                case DisplayVersion::V1:
                    processFrame<UnityXRNextFrameDesc, UnityXRRenderTextureDesc>(handle, *nextFrame);
                    break;
                case DisplayVersion::V2:
                    processFrame<UnityXRNextFrameDescV2, UnityXRRenderTextureDescV2>(
                        handle, *reinterpret_cast<UnityXRNextFrameDescV2*>(nextFrame));
                    break;
                case DisplayVersion::V3:
                    processFrame<UnityXRNextFrameDescV3, UnityXRRenderTextureDescV2>(
                        handle, *reinterpret_cast<UnityXRNextFrameDescV3*>(nextFrame));
                    break;
                default:
                    break;
                }
            }

            TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_PopulateNextFrameDesc", TLArg((int)result, "Result"));

            return result;
        }

        template <typename NextFrameDesc, typename RenderTextureDesc>
        void processFrame(UnitySubsystemHandle handle, NextFrameDesc& desc) {
            TraceLoggingWrite(g_traceProvider,
                              "Unity_DisplayHook_ProcessFrame",
                              TLPArg(handle, "Handle"),
                              TLArg(desc.renderPassesCount, "RenderPassesCount"));

            bool hasFocusViews;
            {
                std::unique_lock lock(m_focusViewsMutex);
                m_hasFocusViews = false;
                if (m_isFocusViewsEnabled) {
                    // Duplicate the passes for the stereo views, but with the field of view of the focus views.
                    addFocusViews<NextFrameDesc, RenderTextureDesc>(handle, desc);
                }
                hasFocusViews = m_hasFocusViews;
            }
            for (int32_t i = 0; i < std::clamp(desc.renderPassesCount, 0, (int32_t)kUnityXRMaxNumRenderPasses); i++) {
                const auto& pass = desc.renderPasses[i];
                for (int32_t j = 0;
                     j < std::clamp(pass.renderParamsCount, 0, (int32_t)kUnityXRMaxNumUnityXRRenderParams);
                     j++) {
                    const auto& params = pass.renderParams[j];
                    const auto& halfAngles = params.projection.data.halfAngles;
                    TraceLoggingWrite(g_traceProvider,
                                      "Unity_DisplayHook_ProcessFrame",
                                      TLArg(i, "PassIndex"),
                                      TLArg(j, "ViewIndex"),
                                      TLArg(pass.textureId, "TextureId"),
                                      TLArg(pass.cullingPassIndex, "CullingPassIndex"),
                                      TLArg(params.textureArraySlice, "TextureArraySlice"),
                                      TLArg((int)params.projection.type, "ProjectionType"),
                                      TLArg(halfAngles.left, "Left"),
                                      TLArg(halfAngles.right, "Right"),
                                      TLArg(halfAngles.top, "Top"),
                                      TLArg(halfAngles.bottom, "Bottom"));
                }
            }

            TraceLoggingWrite(g_traceProvider,
                              "Unity_DisplayHook_ProcessFrame",
                              TLArg(desc.renderPassesCount, "RenderPassesCount"),
                              TLArg(hasFocusViews, "HasFocusViews"));
        }

        template <typename NextFrameDesc, typename RenderTextureDesc>
        void addFocusViews(UnitySubsystemHandle handle, NextFrameDesc& desc) {
            TraceLoggingWrite(g_traceProvider,
                              "Unity_DisplayHook_AddFocusViews",
                              TLPArg(handle, "Handle"),
                              TLArg(desc.renderPassesCount, "RenderPassesCount"));

            // Unity uses either a single pass for both views, or one pass per view.
            const int32_t passesCount = desc.renderPassesCount;
            const int32_t viewsPerPass = desc.renderPasses[0].renderParamsCount;
            if (passesCount < 1 || passesCount * viewsPerPass != xr::StereoView::Count) {
                TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_AddFocusViews", TLArg(false, "Added"));
                return;
            }

            for (int32_t i = 0; i < passesCount; i++) {
                const auto& pass = desc.renderPasses[i];
                const bool isDoubleWide = viewsPerPass > 1 && pass.renderParams[0].textureArraySlice ==
                                                                  pass.renderParams[1].textureArraySlice;
                if (pass.renderParamsCount != viewsPerPass || pass.cullingPassIndex >= (uint32_t)passesCount ||
                    isDoubleWide) {
                    ErrorLog("Unity: unsupported frame layout\n");
                    m_isFocusViewsEnabled = false;
                    TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_AddFocusViews", TLArg(false, "Added"));
                    return;
                }
            }

            if (m_focusTexturesHandle != handle) {
                // Unity destroyed the textures along with the previous display.
                for (auto& focusTexture : m_focusTextures) {
                    focusTexture = {};
                }
                m_focusTexturesHandle = handle;
            }

            for (int32_t i = 0; i < passesCount; i++) {
                const TextureStatus status = prepareFocusTexture<RenderTextureDesc>(
                    handle, desc.renderPasses[i].textureId, m_focusResolution, m_focusTextures[i]);
                if (status != TextureStatus::Ready) {
                    if (status == TextureStatus::Failed) {
                        m_isFocusViewsEnabled = false;
                    }
                    TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_AddFocusViews", TLArg(false, "Added"));
                    return;
                }
            }

            // This is the interesting part where we spawn the new views!
            for (int32_t i = 0; i < passesCount; i++) {
                const int32_t focusPass = passesCount + i;
                auto& pass = desc.renderPasses[focusPass];
                auto& cullingPass = desc.cullingPasses[focusPass];
                pass = desc.renderPasses[i];
                cullingPass = desc.cullingPasses[pass.cullingPassIndex];

                pass.textureId = m_focusTextures[i].id;
                pass.cullingPassIndex = focusPass;
                for (int32_t j = 0; j < viewsPerPass; j++) {
                    const XrFovf& fov = m_focusFov[i * viewsPerPass + j];
                    auto& params = pass.renderParams[j];
                    params.occlusionMeshId = 0;
                    params.viewportRect = {0.f, 0.f, 1.f, 1.f};
                    params.projection.type = kUnityXRProjectionTypeHalfAngles;
                    auto& halfAngles = params.projection.data.halfAngles;
                    halfAngles.left = tan(fov.angleLeft);
                    halfAngles.right = tan(fov.angleRight);
                    halfAngles.top = tan(fov.angleUp);
                    halfAngles.bottom = tan(fov.angleDown);

                    // Cull with the union of the views.
                    auto& bounds = cullingPass.projection.data.halfAngles;
                    if (j == 0) {
                        cullingPass.projection.type = kUnityXRProjectionTypeHalfAngles;
                        bounds = halfAngles;
                    } else {
                        bounds.left = std::min(bounds.left, halfAngles.left);
                        bounds.right = std::max(bounds.right, halfAngles.right);
                        bounds.top = std::max(bounds.top, halfAngles.top);
                        bounds.bottom = std::min(bounds.bottom, halfAngles.bottom);
                    }
                }
            }
            desc.renderPassesCount = 2 * passesCount;

            for (uint32_t i = 0; i < xr::StereoView::Count; i++) {
                const int32_t passIndex = i / viewsPerPass;
                m_focusViews[i].texture = m_focusTextures[passIndex].texture->getNative();
                m_focusViews[i].arraySlice =
                    desc.renderPasses[passIndex].renderParams[i % viewsPerPass].textureArraySlice;
                m_focusViews[i].fov = m_focusFov[i];
            }
            m_hasFocusViews = true;

            TraceLoggingWrite(g_traceProvider,
                              "Unity_DisplayHook_AddFocusViews",
                              TLArg(true, "Added"),
                              TLArg(desc.renderPassesCount, "RenderPassesCount"));
        }

        // Make sure the focus texture matches the texture that Unity is about to render to.
        template <typename RenderTextureDesc>
        TextureStatus prepareFocusTexture(UnitySubsystemHandle handle,
                                          UnityXRRenderTextureId referenceTextureId,
                                          const XrExtent2Di& resolution,
                                          UnityFocusTexture& focusTexture) {
            TraceLoggingWrite(g_traceProvider,
                              "Unity_DisplayHook_PrepareFocusTexture",
                              TLPArg(handle, "Handle"),
                              TLArg(referenceTextureId, "ReferenceTextureId"),
                              TLArg(resolution.width, "Width"),
                              TLArg(resolution.height, "Height"),
                              TLArg(focusTexture.id, "TextureId"));

            RenderTextureDesc desc{};
            // This fails for the first frames, until Unity processes the creation of the texture.
            if (m_display->QueryTextureDesc(
                    handle, referenceTextureId, reinterpret_cast<UnityXRRenderTextureDesc*>(&desc)) !=
                    kUnitySubsystemErrorCodeSuccess ||
                !desc.color.nativePtr) {
                TraceLoggingWrite(
                    g_traceProvider, "Unity_DisplayHook_PrepareFocusTexture", TLArg("NotReady", "Status"));
                return TextureStatus::NotReady;
            }

            IUnknown* const reference = static_cast<IUnknown*>(desc.color.nativePtr);
            if (focusTexture.texture && focusTexture.texture->isCompatible(reference, resolution)) {
                TraceLoggingWrite(g_traceProvider,
                                  "Unity_DisplayHook_PrepareFocusTexture",
                                  TLArg("Ready", "Status"),
                                  TLArg(focusTexture.id, "TextureId"));
                return TextureStatus::Ready;
            }

            if (focusTexture.texture) {
                m_display->DestroyTexture(handle, focusTexture.id);
                focusTexture = {};
            }

            std::unique_ptr<IFocusTexture> texture = CreateFocusTexture(reference, resolution);
            if (!texture) {
                TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_PrepareFocusTexture", TLArg("Failed", "Status"));
                return TextureStatus::Failed;
            }

            desc.color.nativePtr = texture->getNative();
            desc.width = resolution.width;
            desc.height = resolution.height;
            const UnitySubsystemErrorCode result = m_display->CreateTexture(
                handle, reinterpret_cast<const UnityXRRenderTextureDesc*>(&desc), &focusTexture.id);
            if (result != kUnitySubsystemErrorCodeSuccess) {
                ErrorLog(fmt::format("Unity: failed to register the focus texture ({})\n", (int)result));
                TraceLoggingWrite(g_traceProvider, "Unity_DisplayHook_PrepareFocusTexture", TLArg("Failed", "Status"));
                return TextureStatus::Failed;
            }

            focusTexture.texture = std::move(texture);
            TraceLoggingWrite(g_traceProvider,
                              "Unity_DisplayHook_PrepareFocusTexture",
                              TLArg("Ready", "Status"),
                              TLArg(focusTexture.id, "TextureId"));

            return TextureStatus::Ready;
        }

        UnityXRDisplayGraphicsThreadProvider m_provider{};
        DisplayVersion m_version{DisplayVersion::Unknown};
        IUnityXRDisplayInterface* m_display{nullptr};

        PFN_PopulateNextFrameDesc m_originalPopulateNextFrameDesc{nullptr};
        DisplayVersion m_hookedVersion{DisplayVersion::Unknown};

        std::mutex m_focusViewsMutex;
        bool m_isFocusViewsEnabled{false};
        XrFovf m_focusFov[xr::StereoView::Count]{};
        XrExtent2Di m_focusResolution{};
        UnitySubsystemHandle m_focusTexturesHandle{nullptr};
        UnityFocusTexture m_focusTextures[kUnityXRMaxNumRenderPasses / 2];
        bool m_hasFocusViews{false};
        openxr_api_layer::unity::FocusView m_focusViews[xr::StereoView::Count];

        static inline DisplayHook* s_instance{nullptr};
    };

} // namespace

namespace openxr_api_layer::unity {

    IDisplayHook* FindDisplayProvider() {
        TraceLoggingWrite(g_traceProvider, "Unity_FindDisplayProvider");

        // The hook outlives the instance.
        static DisplayHook hook;
        IDisplayHook* const result = hook.find() ? &hook : nullptr;
        TraceLoggingWrite(g_traceProvider, "Unity_FindDisplayProvider", TLPArg(result, "DisplayHook"));
        return result;
    }

} // namespace openxr_api_layer::unity

#endif
