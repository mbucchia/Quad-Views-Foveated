// MIT License
//
// Copyright(c) 2023 Matthieu Bucchianeri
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

// A Pixel Shader that paints the content of a layer given the specified coordinates.
// The focus view may be sharpened with FidelityFX CAS while sampling it.

cbuffer ConstantBuffer : register(b0) {
    uint4 sharpeningConst1; // From CasSetup().
    float smoothingArea;
    bool ignoreAlpha;
    bool isUnpremultipliedAlpha;
    bool sharpenFocusView;
    bool debugFocusView;
    bool debugEyeGaze;
    float2 eyeGazePosition; // In pixels.
};

SamplerState sourceSampler : register(s0);
Texture2D sourceStereoTexture : register(t0);
Texture2D sourceFocusTexture : register(t1);

#define A_GPU 1
#define A_HLSL 1
#include "ffx_a.h"

static float2 casGridOffset;
static float2 focusTextureInvSize;

AF3 CasLoad(ASU2 p) {
    return sourceFocusTexture.SampleLevel(sourceSampler, (AF2(p) + casGridOffset) * focusTextureInvSize, 0).rgb;
}

void CasInput(inout AF1 r, inout AF1 g, inout AF1 b) {
    // No conversion needed.
}

#include "ffx_cas.h"

float4 premultiplyAlpha(float4 color) {
    return float4(color.rgb * color.a, color.a);
}

float4 unpremultiplyAlpha(float4 color) {
    if (color.a != 0) {
        return float4(color.rgb / color.a, color.a);
    } else {
        return 0;
    }
}

float4 main(in float4 position : SV_POSITION, in float2 texcoord : PROJ_COORD0, in float3 projectedFocusCoord : PROJ_COORD1) : SV_TARGET {
    // Draw a 20x20 pixels marker at the eye gaze position.
    if (debugEyeGaze && all(abs(position.xy - eyeGazePosition) < 10)) {
        return float4(0.5f, 0, 0.5f, 1);
    }

    // Convert to texcoord and pick the pixel from each layer.
    float4 color0 = sourceStereoTexture.Sample(sourceSampler, texcoord);

    float2 layer1ProjectedCoordNdc = projectedFocusCoord.xy / projectedFocusCoord.z;
    float2 layer1TexCoord = layer1ProjectedCoordNdc * float2(0.5f, -0.5f) + 0.5f;
    // For pixels outside of the focus view, the sampler will give us a fully transparent pixel.
    float4 color1 = sourceFocusTexture.Sample(sourceSampler, layer1TexCoord);

    float isInside = all(abs(layer1ProjectedCoordNdc) < 1);
    if (sharpenFocusView && isInside) {
        uint width, height;
        sourceFocusTexture.GetDimensions(width, height);
        focusTextureInvSize = 1.f / float2(width, height);

        // CAS works on a grid of texels. We shift that grid to our sampling position and use bilinear samples, so that the
        // result does not snap to texels as the focus view moves.
        const float2 samplePosition = layer1TexCoord * float2(width, height);
        const float2 gridOrigin = floor(samplePosition);
        casGridOffset = samplePosition - gridOrigin;
        AF3 sharpened;
        CasFilter(sharpened.r, sharpened.g, sharpened.b, AU2(ASU2(gridOrigin)), AU4(0, 0, 0, 0), sharpeningConst1, true);
        color1.rgb = sharpened;
    }

    if (ignoreAlpha) {
        color0.a = color1.a = 1;
    }

    if (!isUnpremultipliedAlpha) {
        color0 = unpremultiplyAlpha(color0);
        color1 = unpremultiplyAlpha(color1);
    }

    // Do a smooth transition with alpha-blending around the edges.
    if (smoothingArea) {
        float2 s = smoothstep(float2(0, 0), float2(smoothingArea, smoothingArea), layer1TexCoord) -
                   smoothstep(float2(1, 1) - float2(smoothingArea, smoothingArea), float2(1, 1), layer1TexCoord);
        color1.a = isInside * max(0.5, s.x * s.y);
    } else {
        color1.a = isInside;
    }

    color0 = premultiplyAlpha(color0);
    color1 = premultiplyAlpha(color1);

    // Blend the two pixels.
    float4 color;
    if (!debugFocusView) {
        color = color1 + color0 * (1 - color1.a);
    } else {
        color = color1;
    }

    return float4(color.rgb, color0.a);
}
