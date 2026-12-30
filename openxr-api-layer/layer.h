// MIT License
//
// Copyright(c) 2022-2023 Matthieu Bucchianeri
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

#include "framework/dispatch.gen.h"

namespace openxr_api_layer {

    const std::string LayerName = LAYER_NAME;
    const std::string LayerPrettyName = "Quad-Views-Foveated";
    extern const std::string VersionString;

    // Singleton accessor.
    OpenXrApi* GetInstance();

    // The path where the DLL is loaded from (eg: to load data files).
    extern std::filesystem::path dllHome;

#ifndef LAYER_EMBED
    // The path that is writable (eg: to store logs).
    extern std::filesystem::path localAppData;
#endif

    extern const std::vector<std::pair<std::string, uint32_t>> advertisedExtensions;
    extern const std::vector<std::string> blockedExtensions;
    extern const std::vector<std::string> implicitExtensions;
    extern const std::vector<std::string> optionalExtensions;

    bool MayUseQuadViews(const XrInstanceCreateInfo& createInfo);

#if !defined(LAYER_EMBED) && defined(_WIN64)
    void InstallUnityHook();
    extern bool g_unityRequestedQuadViews;
#endif

} // namespace openxr_api_layer
