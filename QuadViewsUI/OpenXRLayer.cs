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

using Microsoft.Win32;
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Windows.Forms;

namespace QuadViewsUI
{
    static class OpenXRLayer
    {
        public enum Status
        {
            Enabled,
            Disabled,
            NotRegistered,
        }

        public const string EnableArgument = "/enable-layer";
        public const string DisableArgument = "/disable-layer";

        const string ImplicitLayersKey = @"SOFTWARE\Khronos\OpenXR\1\ApiLayers\Implicit";
        const string LayerName = "XR_APILAYER_MBUCCHIA_quad_views_foveated";

        // Like in our installer, the layers that must come before ours.
        static readonly string[] PrecedingLayers =
        {
            "\\XR_APILAYER_NOVENDOR_XRNeckSafer.json",
            "\\XR_APILAYER_NOVENDOR_motion_compensation.json",
        };

        class LayerView
        {
            public RegistryView View;
            public string ManifestPath;
            public bool HasManifest => File.Exists(ManifestPath);
        }

        // The manifests are installed next to this executable.
        static readonly LayerView[] Views =
        {
            new LayerView { View = RegistryView.Registry64, ManifestPath = Path.Combine(Application.StartupPath, "openxr-api-layer.json") },
            new LayerView { View = RegistryView.Registry32, ManifestPath = Path.Combine(Application.StartupPath, "openxr-api-layer-32.json") },
        };

        public static Status GetStatus()
        {
            var status = Status.Enabled;
            foreach (var view in Views)
            {
                using (var baseKey = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, view.View))
                using (var key = baseKey.OpenSubKey(ImplicitLayersKey))
                {
                    // Another copy of our layer is fine too.
                    var copies = (key?.GetValueNames() ?? new string[0]).Where(IsOurLayer).ToArray();
                    if (copies.Length == 0 && view.HasManifest)
                    {
                        return Status.NotRegistered;
                    }
                    if (copies.Length > 0 && !copies.Any(name => IsEnabled(key, name)))
                    {
                        status = Status.Disabled;
                    }
                }
            }
            return status;
        }

        static bool IsEnabled(RegistryKey key, string name)
        {
            return key.GetValue(name) is int value && value == 0;
        }

        static bool IsOurLayer(string manifestPath)
        {
            try
            {
                // Other layers can use the same file name.
                return File.ReadAllText(manifestPath).Contains("\"" + LayerName + "\"");
            }
            catch (Exception exc) when (exc is IOException || exc is UnauthorizedAccessException || exc is ArgumentException || exc is NotSupportedException)
            {
                return false;
            }
        }

        public static void Enable()
        {
            foreach (var view in Views)
            {
                using (var baseKey = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, view.View))
                using (var key = view.HasManifest ? baseKey.CreateSubKey(ImplicitLayersKey, true) : baseKey.OpenSubKey(ImplicitLayersKey, true))
                {
                    var names = key?.GetValueNames() ?? new string[0];
                    var manifestPath = view.HasManifest ? view.ManifestPath : names.FirstOrDefault(IsOurLayer);

                    // Do not enable a second copy of our layer: the loader would load both.
                    if (manifestPath == null || names.Any(name => IsEnabled(key, name) && IsOurLayer(name)))
                    {
                        continue;
                    }

                    key.SetValue(manifestPath, 0, RegistryValueKind.DWord);
                    if (names.Contains(manifestPath, StringComparer.OrdinalIgnoreCase))
                    {
                        continue;
                    }

                    // New values go last: move the layers that must come after ours, one at a time.
                    foreach (var name in names.Where(
                        name => !PrecedingLayers.Any(layer => name.EndsWith(layer, StringComparison.OrdinalIgnoreCase))))
                    {
                        var value = key.GetValue(name, null, RegistryValueOptions.DoNotExpandEnvironmentNames);
                        var kind = key.GetValueKind(name);
                        key.DeleteValue(name);
                        key.SetValue(name, value, kind);
                    }
                }
            }
        }

        public static void Disable()
        {
            foreach (var view in Views)
            {
                using (var baseKey = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, view.View))
                using (var key = baseKey.OpenSubKey(ImplicitLayersKey, true))
                {
                    foreach (var name in (key?.GetValueNames() ?? new string[0]).Where(IsOurLayer))
                    {
                        key.SetValue(name, 1, RegistryValueKind.DWord);
                    }
                }
            }
        }

        public static bool SetEnabledElevated(bool enabled)
        {
            try
            {
                using (var process = Process.Start(new ProcessStartInfo
                {
                    FileName = Application.ExecutablePath,
                    Arguments = enabled ? EnableArgument : DisableArgument,
                    Verb = "runas",
                    UseShellExecute = true,
                }))
                {
                    process.WaitForExit();
                    return process.ExitCode == 0;
                }
            }
            catch (Win32Exception)
            {
                return false;
            }
        }
    }
}
