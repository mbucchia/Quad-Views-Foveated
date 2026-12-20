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
using System.Threading;
using System.Windows.Forms;

namespace QuadViewsUI
{
    static class Program
    {
        // Tells our API layer that we are running.
        const string RunningMutexName = "Local\\Quad-Views-Foveated-UI";

        [STAThread]
        static int Main(string[] args)
        {
            // The elevated copy of ourselves, see OpenXRLayer.SetEnabledElevated().
            if (args.Length == 1 && (args[0] == OpenXRLayer.EnableArgument || args[0] == OpenXRLayer.DisableArgument))
            {
                try
                {
                    if (args[0] == OpenXRLayer.EnableArgument)
                    {
                        OpenXRLayer.Enable();
                    }
                    else
                    {
                        OpenXRLayer.Disable();
                    }
                    return 0;
                }
                catch (Exception)
                {
                    return 1;
                }
            }

            // Held for the lifetime of the app. Our API layer only measures performance while the mutex exists.
            using (new Mutex(false, RunningMutexName))
            {
                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                Application.Run(new MainForm());
            }
            return 0;
        }
    }
}
