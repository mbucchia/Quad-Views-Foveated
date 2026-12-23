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
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

using System;
using System.Drawing;

namespace QuadViewsUI
{
    // What the headset asks applications to render in stereo (for the left eye, the right eye mirrors it), and what it
    // becomes with quad views. This must match the calculations in xrEnumerateViewConfigurationViews() and
    // populateFovTables() in the API layer.
    class StereoView
    {
        public uint Width;
        public uint Height;
        public uint MaxWidth;
        public uint MaxHeight;

        // In radians.
        public float AngleLeft;
        public float AngleRight;
        public float AngleUp;
        public float AngleDown;

        // Where the focus region is when looking straight ahead, from -1 to 1 across the field of view, without the
        // vertical offset.
        public float FocusCenterX;
        public float FocusCenterY;

        public Size GetPeripheralResolution(double multiplier)
        {
            var density = Math.Max(0.1f, (float)multiplier);
            return new Size(Align(density * Width, MaxWidth), Align(density * Height, MaxHeight));
        }

        public Size GetFocusResolution(double multiplier, double horizontalSection, double verticalSection)
        {
            var density = Math.Max(0.1f, (float)multiplier);
            return new Size(
                Align(density * ClampSection(horizontalSection) * Width, MaxWidth),
                Align(density * ClampSection(verticalSection) * Height, MaxHeight));
        }

        // In degrees.
        public double GetHorizontalFocusFov(double section)
        {
            return GetFocusFov(AngleLeft, AngleRight, FocusCenterX, ClampSection(section));
        }

        public double GetVerticalFocusFov(double section, double offset)
        {
            return GetFocusFov(AngleDown, AngleUp, FocusCenterY + ClampOffset(offset), ClampSection(section));
        }

        // How far up the offset moves the focus region.
        public double GetVerticalOffsetAngle(double offset)
        {
            return (ToAngle(AngleDown, AngleUp, FocusCenterY + ClampOffset(offset)) - ToAngle(AngleDown, AngleUp, FocusCenterY)) *
                180 / Math.PI;
        }

        static double GetFocusFov(double minAngle, double maxAngle, double center, double section)
        {
            return (ToAngle(minAngle, maxAngle, center + section) - ToAngle(minAngle, maxAngle, center - section)) * 180 / Math.PI;
        }

        // The region is a portion of the image plane, which is linear with the tangent of the angles.
        static double ToAngle(double minAngle, double maxAngle, double position)
        {
            var portion = (Math.Min(Math.Max(position, -1), 1) + 1) / 2;
            return Math.Atan(Math.Tan(minAngle) + portion * (Math.Tan(maxAngle) - Math.Tan(minAngle)));
        }

        static float ClampSection(double section)
        {
            return Math.Min(Math.Max((float)section, 0.1f), 0.9f);
        }

        static float ClampOffset(double offset)
        {
            return Math.Min(Math.Max((float)offset, -0.5f), 0.5f);
        }

        static int Align(float size, uint maximum)
        {
            return (int)Math.Min(((uint)size + 1) / 2 * 2, maximum);
        }
    }
}
