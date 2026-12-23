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

#pragma once

#if !defined(LAYER_EMBED) && defined(_WIN64)

namespace openxr_api_layer::unity {

    struct FocusView {
        // The ID3D11Texture2D or ID3D12Resource.
        ComPtr<IUnknown> texture;
        uint32_t arraySlice{0};
        XrFovf fov{};
    };

    class IDisplayHook {
      public:
        virtual ~IDisplayHook() = default;

        virtual bool install() = 0;

        virtual void enableFocusViews(const XrFovf (&fov)[xr::StereoView::Count], const XrExtent2Di& resolution) = 0;
        virtual void disableFocusViews() = 0;
        virtual void setFocusFov(const XrFovf (&fov)[xr::StereoView::Count]) = 0;

        virtual bool getFocusViews(FocusView (&views)[xr::StereoView::Count]) = 0;
    };

    IDisplayHook* FindDisplayProvider();

} // namespace openxr_api_layer::unity

#endif
