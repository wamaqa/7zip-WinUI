#include <cwchar>
#include <mutex>
#include <string>
#include <vector>

#include "BridgeInternal.h"

#include "Common/StringConvert.h"
#include "7zip/UI/Common/Bench.h"

// Referenced by 7-Zip's Bench.cpp (normally defined by the console executable).
bool g_LargePagesMode = false;

namespace SevenZip::Core
{
    namespace
    {
        std::wstring WidenText(const char* text, size_t length)
        {
            if (text == nullptr || length == 0)
            {
                return {};
            }
            AString ansi;
            ansi.SetFrom(text, static_cast<unsigned>(length));
            return Internal::ToStd(MultiByteToUnicodeString(ansi, CP_UTF8));
        }

        class BenchPrintCallbackImpl final : public IBenchPrintCallback
        {
        public:
            explicit BenchPrintCallbackImpl(const BenchmarkCallbacks& callbacks)
                : _callbacks(callbacks)
            {
            }

            void Print(const char* s) override
            {
                if (s == nullptr)
                {
                    return;
                }
                std::wstring lineToEmit;
                {
                    std::lock_guard<std::mutex> lock(_mutex);
                    std::wstring text = WidenText(s, std::strlen(s));
                    size_t start = 0;
                    for (;;)
                    {
                        const size_t newline = text.find(L'\n', start);
                        if (newline == std::wstring::npos)
                        {
                            _currentLine += text.substr(start);
                            break;
                        }
                        _currentLine += text.substr(start, newline - start);
                        _allLines.push_back(_currentLine);
                        _pending.push_back(_currentLine);
                        _currentLine.clear();
                        start = newline + 1;
                    }
                }
                FlushCompletedLines();
            }

            void NewLine() override
            {
                {
                    std::lock_guard<std::mutex> lock(_mutex);
                    _allLines.push_back(_currentLine);
                    if (_callbacks.onLogLine)
                    {
                        _pending.push_back(_currentLine);
                    }
                    _currentLine.clear();
                }
                FlushCompletedLines();
            }

            HRESULT CheckBreak() override
            {
                if (_canceled.load())
                {
                    return E_ABORT;
                }
                if (_callbacks.isCanceled)
                {
                    try
                    {
                        if (_callbacks.isCanceled())
                        {
                            _canceled.store(true);
                            return E_ABORT;
                        }
                    }
                    catch (...)
                    {
                    }
                }
                return S_OK;
            }

            std::wstring CurrentLine() const
            {
                std::lock_guard<std::mutex> lock(_mutex);
                return _currentLine;
            }

            std::wstring LogText() const
            {
                std::lock_guard<std::mutex> lock(_mutex);
                std::wstring text;
                for (const auto& line : _allLines)
                {
                    text += line;
                    text += L"\r\n";
                }
                return text;
            }

            std::atomic<bool> _canceled{ false };

        private:
            void FlushCompletedLines()
            {
                if (!_callbacks.onLogLine)
                {
                    return;
                }
                std::vector<std::wstring> lines;
                {
                    std::lock_guard<std::mutex> lock(_mutex);
                    lines.swap(_pending);
                }
                for (const auto& line : lines)
                {
                    try
                    {
                        _callbacks.onLogLine(line);
                    }
                    catch (...)
                    {
                    }
                }
            }

            const BenchmarkCallbacks& _callbacks;
            mutable std::mutex _mutex;
            std::wstring _currentLine;
            std::vector<std::wstring> _allLines;
            std::vector<std::wstring> _pending;
        };

        class BenchCallbackImpl final : public IBenchCallback
        {
        public:
            BenchCallbackImpl(const BenchmarkCallbacks& callbacks, BenchPrintCallbackImpl& print, std::vector<BenchmarkEntry>& entries)
                : _callbacks(callbacks), _print(print), _entries(entries)
            {
            }

            bool canceled = false;

            HRESULT SetEncodeResult(const CBenchInfo& info, bool final) override
            {
                return HandleResult(info, final, false);
            }

            HRESULT SetDecodeResult(const CBenchInfo& info, bool final) override
            {
                return HandleResult(info, final, true);
            }

        private:
            static constexpr ULONGLONG kThrottleMs = 100;

            HRESULT HandleResult(const CBenchInfo& info, bool final, bool decode)
            {
                if (canceled || _print._canceled.load())
                {
                    canceled = true;
                    return E_ABORT;
                }
                if (_callbacks.isCanceled)
                {
                    try
                    {
                        if (_callbacks.isCanceled())
                        {
                            canceled = true;
                            _print._canceled.store(true);
                            return E_ABORT;
                        }
                    }
                    catch (...)
                    {
                    }
                }

                const std::uint64_t iterations = static_cast<std::uint64_t>(info.NumIterations);
                const std::uint64_t unpackTotal = static_cast<std::uint64_t>(info.UnpackSize) * iterations;
                const std::uint64_t packTotal = static_cast<std::uint64_t>(info.PackSize) * iterations;
                const std::uint64_t speed = static_cast<std::uint64_t>(
                    info.GetSpeed(static_cast<UInt64>(info.UnpackSize) * info.NumIterations));

                BenchmarkEntry entry;
                entry.decode = decode;
                entry.unpackSize = unpackTotal;
                entry.packSize = packTotal;
                entry.speedBytesPerSec = speed;
                entry.cpuUsagePercent = static_cast<std::uint32_t>(Benchmark_GetUsage_Percents(info.GetUsage()));
                entry.iterations = iterations;
                if (final)
                {
                    _entries.push_back(entry);
                }

                if (_callbacks.onProgress)
                {
                    const ULONGLONG now = ::GetTickCount64();
                    if (final || _lastReportTick == 0 || now - _lastReportTick >= kThrottleMs)
                    {
                        _lastReportTick = now;
                        BenchmarkProgress progress;
                        progress.phase = decode ? L"Decompressing" : L"Compressing";
                        progress.elapsedMs = info.GlobalFreq != 0 ? static_cast<std::uint64_t>((info.GlobalTime * 1000) / info.GlobalFreq) : 0;
                        progress.processedBytes = unpackTotal;
                        progress.currentLine = _print.CurrentLine();
                        try
                        {
                            _callbacks.onProgress(progress);
                        }
                        catch (...)
                        {
                        }
                    }
                }
                return S_OK;
            }

            const BenchmarkCallbacks& _callbacks;
            BenchPrintCallbackImpl& _print;
            std::vector<BenchmarkEntry>& _entries;
            ULONGLONG _lastReportTick = 0;
        };
    }

    BenchmarkResult RunBenchmark(const BenchmarkRequest& request, const BenchmarkCallbacks& callbacks)
    {
        BenchmarkResult result;
        try
        {
            CCodecs* codecs = Internal::GetCodecs();
            if (codecs == nullptr)
            {
                result.exitCode = 2;
                result.errorMessage = L"7-Zip codecs failed to load";
                return result;
            }
            (void)codecs;

            CObjectVector<CProperty> properties;
            for (const CompressProperty& item : request.properties)
            {
                CProperty property;
                property.Name = Internal::ToU(item.name);
                property.Value = Internal::ToU(item.value);
                properties.Add(property);
            }

            BenchPrintCallbackImpl printCallback(callbacks);
            std::vector<BenchmarkEntry> entries;
            BenchCallbackImpl benchCallback(callbacks, printCallback, entries);

            const UInt32 iterations = request.iterations == 0 ? 1u : static_cast<UInt32>(request.iterations);
            const HRESULT hr = Bench(&printCallback, &benchCallback, properties, iterations, false, nullptr);

            result.entries = std::move(entries);
            result.logText = printCallback.LogText();

            if (benchCallback.canceled || printCallback._canceled.load() || hr == E_ABORT)
            {
                result.canceled = true;
                result.exitCode = 255;
                result.errorMessage = L"Canceled";
                result.ok = false;
                return result;
            }
            if (hr != S_OK)
            {
                result.ok = false;
                result.exitCode = 2;
                if (hr == S_FALSE)
                {
                    result.errorMessage = L"Decoding error during benchmark";
                }
                else if (hr == E_INVALIDARG)
                {
                    result.errorMessage = L"Invalid benchmark property";
                }
                else
                {
                    result.errorMessage = Internal::FormatError(hr);
                }
                return result;
            }
            result.ok = true;
            result.exitCode = 0;
        }
        catch (...)
        {
            result.ok = false;
            result.exitCode = 2;
            if (result.errorMessage.empty())
            {
                result.errorMessage = L"Unexpected error during benchmark";
            }
        }
        return result;
    }
}
