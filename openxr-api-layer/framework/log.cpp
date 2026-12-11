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

#include "pch.h"

namespace {
    constexpr uint32_t k_maxLoggedErrors = 100;
    uint32_t g_globalErrorCount = 0;
} // namespace

namespace openxr_api_layer::log {
    extern std::ofstream logStream;

    // {cbf3adcd-42b1-4c38-830c-91980af201f8}
    TRACELOGGING_DEFINE_PROVIDER(g_traceProvider,
                                 "QuadViewsFoveated",
                                 (0xcbf3adcd, 0x42b1, 0x4c38, 0x83, 0x0c, 0x98, 0x98, 0x0a, 0xf2, 0x01, 0xf8));

    TraceLoggingActivity<g_traceProvider> g_traceActivity;

    namespace {

        // Utility logging function.
        void InternalLog(const char* level, bool writeToLog, const char* fmt, va_list va) {
            char message[1024];
            vsnprintf_s(message, sizeof(message), _TRUNCATE, fmt, va);

            // The trace event does not need the trailing newline.
            std::string_view traceMessage(message);
            while (!traceMessage.empty() && (traceMessage.back() == '\n' || traceMessage.back() == '\r')) {
                traceMessage.remove_suffix(1);
            }
            TraceLoggingWrite(
                g_traceProvider,
                "Log",
                TraceLoggingString(level, "Level"),
                TraceLoggingCountedString(traceMessage.data(), static_cast<USHORT>(traceMessage.size()), "Message"));

            if (!writeToLog) {
                return;
            }

            const std::time_t now = std::time(nullptr);

            char buf[64 + sizeof(message)];
            const size_t offset = std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S %z: ", std::localtime(&now));
            strcpy_s(buf + offset, sizeof(buf) - offset, message);
            OutputDebugStringA(buf);
            if (logStream.is_open()) {
                logStream << buf;
                logStream.flush();
            }
        }
    } // namespace

    void Log(const char* fmt, ...) {
        va_list va;
        va_start(va, fmt);
        InternalLog("Info", true, fmt, va);
        va_end(va);
    }

    void ErrorLog(const char* fmt, ...) {
        const bool writeToLog = g_globalErrorCount < k_maxLoggedErrors;
        if (writeToLog) {
            g_globalErrorCount++;
        }
        if (writeToLog || TraceLoggingProviderEnabled(g_traceProvider, 0, 0)) {
            va_list va;
            va_start(va, fmt);
            InternalLog("Error", writeToLog, fmt, va);
            va_end(va);
        }
        if (writeToLog && g_globalErrorCount == k_maxLoggedErrors) {
            Log("Maximum number of errors logged. Going silent.\n");
        }
    }

    void DebugLog(const char* fmt, ...) {
#ifdef _DEBUG
        va_list va;
        va_start(va, fmt);
        InternalLog("Debug", true, fmt, va);
        va_end(va);
#endif
    }

} // namespace openxr_api_layer::log
