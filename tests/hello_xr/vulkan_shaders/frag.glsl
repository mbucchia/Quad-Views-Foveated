// Copyright (c) 2017-2026 The Khronos Group Inc.
//
// SPDX-License-Identifier: Apache-2.0
#version 400
#extension GL_ARB_separate_shader_objects : enable
#extension GL_ARB_shading_language_420pack : enable

#pragma fragment

layout (location = 0) in vec4 oColor;
layout (location = 1) in vec3 oLocalPos;

layout (location = 0) out vec4 FragColor;

void main()
{
    // Checker each face with 8x8 cells. The cube spans [-0.5, 0.5]: scale by slightly less than 8 so that the
    // coordinate constant on a face never falls exactly on a cell boundary.
    vec3 cell = floor(oLocalPos * 7.99);
    float shade = fract((cell.x + cell.y + cell.z) * 0.5) > 0.25 ? 0.6 : 1.0;
    FragColor = vec4(oColor.rgb * shade, oColor.a);
}
