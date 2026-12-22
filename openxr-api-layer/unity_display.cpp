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

    bool g_foundProvider = false;
    UnityXRDisplayGraphicsThreadProvider g_provider{};
    DisplayVersion g_version = DisplayVersion::Unknown;
    IUnityXRDisplayInterface* g_display = nullptr;

    PFN_PopulateNextFrameDesc g_originalPopulateNextFrameDesc = nullptr;
    DisplayVersion g_hookedVersion = DisplayVersion::Unknown;

    void* ReadPointer(const void* address) {
        void* value = nullptr;
        SIZE_T count = 0;
        return ReadProcessMemory(GetCurrentProcess(), address, &value, sizeof(value), &count) ? value : nullptr;
    }

    IUnityInterfaces* GetUnityInterfaces(const UnityXRDisplayGraphicsThreadProvider& provider,
                                         const CodeRange& playerCode) {
        // The user data of the provider begins with a pointer to the Unity interfaces.
        void* const interfaces = provider.userData ? ReadPointer(provider.userData) : nullptr;
        return interfaces && playerCode.contains(ReadPointer(interfaces)) ? static_cast<IUnityInterfaces*>(interfaces)
                                                                          : nullptr;
    }

    UnitySubsystemErrorCode UNITY_INTERFACE_API HookedPopulateNextFrameDesc(UnitySubsystemHandle handle,
                                                                            void* userData,
                                                                            const UnityXRFrameSetupHints* frameHints,
                                                                            UnityXRNextFrameDesc* nextFrame) {
        const UnitySubsystemErrorCode result = g_originalPopulateNextFrameDesc(handle, userData, frameHints, nextFrame);
        TraceLoggingWrite(g_traceProvider, "Unity_PopulateNextFrameDesc", TLArg((int)result, "Result"));
        return result;
    }

} // namespace

namespace openxr_api_layer::unity {

    void FindDisplayProvider() {
        g_foundProvider = false;

        const HMODULE plugin = GetModuleHandleA("UnityOpenXR.dll");
        const HMODULE player = GetModuleHandleA("UnityPlayer.dll");
        if (!plugin || !player) {
            return;
        }

        const CodeRange pluginCode(plugin);
        const CodeRange playerCode(player);

        ULONG_PTR stackLow, stackHigh;
        GetCurrentThreadStackLimits(&stackLow, &stackHigh);

        uint32_t matches = 0;
        for (ULONG_PTR address = reinterpret_cast<ULONG_PTR>(_AddressOfReturnAddress());
             address + sizeof(UnityXRDisplayGraphicsThreadProvider) <= stackHigh;
             address += sizeof(void*)) {
            const auto& candidate = *reinterpret_cast<const UnityXRDisplayGraphicsThreadProvider*>(address);
            const auto isCode = [&](const void* pointer) { return pluginCode.contains(pointer); };
            const auto isOptionalCode = [&](const void* pointer) { return !pointer || isCode(pointer); };
            if (!isCode(candidate.Start) || !isCode(candidate.SubmitCurrentFrame) ||
                !isCode(candidate.PopulateNextFrameDesc) || !isOptionalCode(candidate.Stop) ||
                !isOptionalCode(candidate.BlitToMirrorViewRenderTarget) || !GetUnityInterfaces(candidate, playerCode)) {
                continue;
            }

            if (!matches || memcmp(&g_provider, &candidate, sizeof(candidate))) {
                g_provider = candidate;
                matches++;
            }
        }

        if (matches != 1) {
            Log(fmt::format("Unity: found {} display providers\n", matches));
            return;
        }

        g_version = DisplayVersion::Unknown;
        IUnityInterfaces* const interfaces = GetUnityInterfaces(g_provider, playerCode);
        for (const auto& entry : DisplayInterfaces) {
            IUnityInterface* const display =
                pluginCode.references(entry.guid.m_GUIDHigh) ? interfaces->GetInterface(entry.guid) : nullptr;
            if (display) {
                g_display = reinterpret_cast<IUnityXRDisplayInterface*>(display);
                g_version = entry.version;
                Log(fmt::format("Unity: found display provider with interface {:016x}{:016x}\n",
                                entry.guid.m_GUIDHigh,
                                entry.guid.m_GUIDLow));
                break;
            }
        }

        g_foundProvider = true;
    }

    // We care about altering PopulateNextFrameDesc() so we can properly insert the new views.
    bool HookDisplayProvider() {
        if (!g_foundProvider) {
            return false;
        }

        if (g_originalPopulateNextFrameDesc) {
            return true;
        }

        if (g_version == DisplayVersion::Unknown) {
            Log("Unity: unsupported display interface\n");
            return false;
        }

        // The loader unloads our DLL when the application destroys its instance, but the hook remains.
        HMODULE module;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                reinterpret_cast<LPCSTR>(&HookedPopulateNextFrameDesc),
                                &module) ||
            !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN, "UnityOpenXR.dll", &module)) {
            ErrorLog("Unity: failed to pin modules\n");
            return false;
        }

        g_hookedVersion = g_version;
        g_originalPopulateNextFrameDesc = g_provider.PopulateNextFrameDesc;

        DetourTransactionBegin();
        DetourUpdateThread(GetCurrentThread());
        const LONG attachError =
            DetourAttach(reinterpret_cast<PVOID*>(&g_originalPopulateNextFrameDesc), HookedPopulateNextFrameDesc);
        const LONG error = attachError == NO_ERROR ? DetourTransactionCommit() : attachError;
        if (error != NO_ERROR) {
            if (attachError != NO_ERROR) {
                DetourTransactionAbort();
            }
            g_originalPopulateNextFrameDesc = nullptr;
            ErrorLog(fmt::format("Unity: failed to hook PopulateNextFrameDesc() ({})\n", error));
            return false;
        }

        Log("Unity: hooked PopulateNextFrameDesc()\n");
        return true;
    }

} // namespace openxr_api_layer::unity

#endif
