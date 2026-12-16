// Copyright (c) 2017-2026 The Khronos Group Inc.
//
// SPDX-License-Identifier: Apache-2.0

#pragma once

#if defined(XR_USE_GRAPHICS_API_D3D11) || defined(XR_USE_GRAPHICS_API_D3D12)

#include <DirectXMath.h>

struct ModelConstantBuffer {
    DirectX::XMFLOAT4X4 Model;
};
struct ViewProjectionConstantBuffer {
    DirectX::XMFLOAT4X4 ViewProjection;
};

// Separate entrypoints for the vertex and pixel shader functions.
constexpr char ShaderHlsl[] = R"_(
    struct PSVertex {
        float4 Pos : SV_POSITION;
        float3 Color : COLOR0;
        float3 LocalPos : TEXCOORD0;
    };
    struct Vertex {
        float3 Pos : POSITION;
        float3 Color : COLOR0;
    };
    cbuffer ModelConstantBuffer : register(b0) {
        float4x4 Model;
    };
    cbuffer ViewProjectionConstantBuffer : register(b1) {
        float4x4 ViewProjection;
    };

    PSVertex MainVS(Vertex input) {
       PSVertex output;
       output.Pos = mul(mul(float4(input.Pos, 1), Model), ViewProjection);
       output.Color = input.Color;
       output.LocalPos = input.Pos;
       return output;
    }

    float4 MainPS(PSVertex input) : SV_TARGET {
        // Checker each face with 8x8 cells. The cube spans [-0.5, 0.5]: scale by slightly less than 8 so that the
        // coordinate constant on a face never falls exactly on a cell boundary.
        const float3 cell = floor(input.LocalPos * 7.99);
        const float shade = frac((cell.x + cell.y + cell.z) * 0.5) > 0.25 ? 0.6 : 1.0;
        return float4(input.Color * shade, 1);
    }
    )_";

DirectX::XMMATRIX XM_CALLCONV LoadXrPose(const XrPosef& pose);
DirectX::XMMATRIX XM_CALLCONV LoadXrMatrix(const XrMatrix4x4f& matrix);

Microsoft::WRL::ComPtr<ID3DBlob> CompileShader(const char* hlsl, const char* entrypoint, const char* shaderTarget);
Microsoft::WRL::ComPtr<IDXGIAdapter1> GetAdapter(LUID adapterId);

static constexpr DXGI_FORMAT kDefaultDepthFormat = DXGI_FORMAT_D32_FLOAT;
static constexpr DXGI_FORMAT kDefaultDepthFormatTypeless = DXGI_FORMAT_R32_TYPELESS;
DXGI_FORMAT GetDepthStencilFormatOrDefault(const XrSwapchainCreateInfo* createInfo);

#endif
