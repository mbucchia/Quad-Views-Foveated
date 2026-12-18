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
using System.Diagnostics;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Text;

namespace QuadViewsUI
{
    static class OpenXRApp
    {
        const string MappingName = "Local\\Quad-Views-Foveated-App";
        const int ExecutableNameSize = 256;

        // Layout: uint32 processId (0 while not valid), char executableName[256] (ANSI), then cumulative statistics:
        // uint32 framesSubmitted, uint64 cpuFrameTimeSumUs, uint64 gpuFrameTimeSumUs, uint32 cpuFrameTimeSamples,
        // uint32 gpuFrameTimeSamples.
        const long ProcessIdOffset = 0;
        const long ExecutableNameOffset = 4;
        const long FramesSubmittedOffset = ExecutableNameOffset + ExecutableNameSize;
        const long CpuFrameTimeSumOffset = FramesSubmittedOffset + 4;
        const long GpuFrameTimeSumOffset = CpuFrameTimeSumOffset + 8;
        const long CpuFrameTimeSamplesOffset = GpuFrameTimeSumOffset + 8;
        const long GpuFrameTimeSamplesOffset = CpuFrameTimeSamplesOffset + 4;
        const long Size = GpuFrameTimeSamplesOffset + 4;

        public class Info
        {
            public uint ProcessId;
            public string ExecutableName;
            public PerformanceSnapshot Performance;
        }

        // Returns the running OpenXR application, or null. The mapping is opened and closed on every call, so that it
        // goes away when the application exits.
        public static Info GetCurrent()
        {
            try
            {
                using (var mapping = MemoryMappedFile.OpenExisting(MappingName, MemoryMappedFileRights.Read))
                using (var view = mapping.CreateViewAccessor(0, Size, MemoryMappedFileAccess.Read))
                {
                    var processId = view.ReadUInt32(ProcessIdOffset);
                    if (processId == 0)
                    {
                        return null;
                    }

                    var name = new byte[ExecutableNameSize];
                    view.ReadArray(ExecutableNameOffset, name, 0, name.Length);
                    var length = Array.IndexOf(name, (byte)0);

                    // The mapping can outlive the application if another OpenXR application still holds it.
                    using (Process.GetProcessById((int)processId))
                    {
                    }

                    // The layer updates each sum before its sample count, so read the counts first.
                    var performance = new PerformanceSnapshot
                    {
                        ProcessId = processId,
                        FramesSubmitted = view.ReadUInt32(FramesSubmittedOffset),
                        CpuFrameTimeSamples = view.ReadUInt32(CpuFrameTimeSamplesOffset),
                        GpuFrameTimeSamples = view.ReadUInt32(GpuFrameTimeSamplesOffset),
                    };
                    performance.CpuFrameTimeSumMs = view.ReadUInt64(CpuFrameTimeSumOffset) / 1000.0;
                    performance.GpuFrameTimeSumMs = view.ReadUInt64(GpuFrameTimeSumOffset) / 1000.0;

                    return new Info
                    {
                        ProcessId = processId,
                        ExecutableName = Encoding.Default.GetString(name, 0, length >= 0 ? length : name.Length),
                        Performance = performance
                    };
                }
            }
            catch (FileNotFoundException)
            {
                // No OpenXR application is running.
                return null;
            }
            catch (ArgumentException)
            {
                // The process that published is gone.
                return null;
            }
            catch (UnauthorizedAccessException)
            {
                // The application runs as another user.
                return null;
            }
        }
    }
}
