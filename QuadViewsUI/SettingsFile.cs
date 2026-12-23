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
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;

namespace QuadViewsUI
{
    static class SettingsFile
    {
        static readonly string FilePath = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            "Quad-Views-Foveated",
            "settings.cfg");

        // The leading slash requests a full match.
        const string HeaderPrefix = "[exe:/";

        // Maps every byte to one character and back, to preserve the content whichever encoding it uses.
        static readonly Encoding FileEncoding = Encoding.GetEncoding("iso-8859-1");

        // A null executable name means the global section, before the first header.
        public static Dictionary<string, double> Read(string executableName)
        {
            return Parse(ReadText(), executableName);
        }

        public static void Update(string executableName, IDictionary<string, string> changes)
        {
            var text = ReadText();
            var newText = Apply(text, executableName, changes);
            if (newText != text)
            {
                WriteText(newText);
            }
        }

        static Dictionary<string, double> Parse(string text, string executableName)
        {
            var settings = new Dictionary<string, double>();
            var inSection = executableName == null;
            foreach (var line in text.Split('\n').Select(Trim))
            {
                if (IsHeader(line))
                {
                    inSection = IsHeaderFor(line, executableName);
                    continue;
                }

                var name = inSection ? GetName(line) : null;
                if (name != null &&
                    double.TryParse(line.Substring(name.Length + 1), NumberStyles.Float, CultureInfo.InvariantCulture, out var value))
                {
                    settings[name] = value;
                }
            }
            return settings;
        }

        static string Apply(string text, string executableName, IDictionary<string, string> changes)
        {
            var newLine = text.Contains("\n") && !text.Contains("\r\n") ? "\n" : "\r\n";

            // Keep the line endings with the lines, to not alter the lines that we do not change.
            var lines = text.Split('\n').Select(line => line + "\n").ToList();
            var unterminated = Trim(lines[lines.Count - 1]);
            lines.RemoveAt(lines.Count - 1);
            if (unterminated != "")
            {
                lines.Add(unterminated + newLine);
            }

            // The layer uses the last value that it reads, so the values must be in the last section of the file to take
            // precedence over the sections for headsets.
            var isGlobal = executableName == null;
            var lastHeader = lines.FindLastIndex(line => IsHeader(Trim(line)));
            var isLastSection = lastHeader >= 0 && IsHeaderFor(Trim(lines[lastHeader]), executableName);

            var output = new List<string>();
            var remaining = new Dictionary<string, string>(changes);
            var removed = false;
            var inSection = isGlobal;
            for (var i = 0; i < lines.Count; i++)
            {
                var line = Trim(lines[i]);
                if (IsHeader(line))
                {
                    inSection = IsHeaderFor(line, executableName);
                }

                var name = inSection ? GetName(line) : null;
                if (name == null || !changes.ContainsKey(name))
                {
                    output.Add(lines[i]);
                }
                else if ((isGlobal || i > lastHeader) && remaining.TryGetValue(name, out var value) && value != null)
                {
                    output.Add(name + "=" + value + newLine);
                    remaining.Remove(name);
                }
                else
                {
                    removed = true;
                }
            }

            var added = remaining.Where(change => change.Value != null)
                .Select(change => change.Key + "=" + change.Value + newLine)
                .ToList();
            if (added.Count > 0 && isGlobal)
            {
                var firstHeader = output.FindIndex(line => IsHeader(Trim(line)));
                if (firstHeader < 0)
                {
                    firstHeader = output.Count;
                }
                var end = firstHeader > 0 ? output.FindLastIndex(firstHeader - 1, line => Trim(line) != "") + 1 : 0;
                if (end == firstHeader && firstHeader < output.Count)
                {
                    added.Add(newLine);
                }
                output.InsertRange(end, added);
            }
            else if (added.Count > 0)
            {
                var end = output.FindLastIndex(line => Trim(line) != "") + 1;
                if (!isLastSection)
                {
                    added.Insert(0, GetHeader(executableName) + newLine);
                    if (end > 0)
                    {
                        added.Insert(0, newLine);
                    }
                }
                output.InsertRange(end, added);
            }

            if (removed)
            {
                RemoveEmptySections(output, executableName);
            }

            return string.Concat(output);
        }

        static void RemoveEmptySections(List<string> lines, string executableName)
        {
            for (var i = lines.Count - 1; i >= 0; i--)
            {
                if (!IsHeaderFor(Trim(lines[i]), executableName))
                {
                    continue;
                }

                var start = i;
                var end = i + 1;
                while (end < lines.Count && Trim(lines[end]) == "")
                {
                    end++;
                }

                if (end == lines.Count)
                {
                    // Also remove the empty lines that separate it from the previous section.
                    while (start > 0 && Trim(lines[start - 1]) == "")
                    {
                        start--;
                    }
                }
                else if (!IsHeader(Trim(lines[end])))
                {
                    continue;
                }

                lines.RemoveRange(start, end - start);
                i = start;
            }
        }

        static string GetHeader(string executableName)
        {
            return HeaderPrefix + FileEncoding.GetString(Encoding.Default.GetBytes(executableName)) + "]";
        }

        static bool IsHeaderFor(string line, string executableName)
        {
            // Like the layer, ignore the case of the name.
            return executableName != null && IsHeader(line) && line.StartsWith(HeaderPrefix, StringComparison.Ordinal) &&
                Encoding.Default.GetString(FileEncoding.GetBytes(line.Substring(HeaderPrefix.Length)))
                    .Equals(executableName + "]", StringComparison.OrdinalIgnoreCase);
        }

        static bool IsHeader(string line)
        {
            return line.StartsWith("[", StringComparison.Ordinal) && line.EndsWith("]", StringComparison.Ordinal);
        }

        static string GetName(string line)
        {
            var isComment = line.StartsWith("#", StringComparison.Ordinal) || line.StartsWith("//", StringComparison.Ordinal);
            var separator = line.IndexOf('=');
            return !isComment && separator > 0 ? line.Substring(0, separator) : null;
        }

        static string Trim(string line)
        {
            return line.TrimEnd('\r', '\n');
        }

        static string ReadText()
        {
            try
            {
                using (var stream = new FileStream(FilePath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
                using (var reader = new StreamReader(stream, FileEncoding, false))
                {
                    return reader.ReadToEnd();
                }
            }
            catch (Exception exc) when (exc is FileNotFoundException || exc is DirectoryNotFoundException)
            {
                return "";
            }
        }

        static void WriteText(string text)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(FilePath));

            // Robust to crashes:Write a new file to disk, then swap it with the old one.
            var temporaryPath = FilePath + ".tmp";
            using (var stream = new FileStream(temporaryPath, FileMode.Create, FileAccess.Write, FileShare.None))
            {
                var bytes = FileEncoding.GetBytes(text);
                stream.Write(bytes, 0, bytes.Length);
                stream.Flush(true);
            }

            if (!MoveFileEx(temporaryPath, FilePath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                throw new IOException(new Win32Exception(Marshal.GetLastWin32Error()).Message);
            }
        }

        const uint MOVEFILE_REPLACE_EXISTING = 0x1;
        const uint MOVEFILE_WRITE_THROUGH = 0x8;

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        static extern bool MoveFileEx(string existingFileName, string newFileName, uint flags);
    }
}
