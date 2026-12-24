#include <string>
#include <vector>

#include "BridgeInternal.h"

#include "Common/StringConvert.h"
#include "Common/Wildcard.h"
#include "Windows/FileName.h"
#include "7zip/UI/Common/DirItem.h"
#include "7zip/UI/Common/HashCalc.h"

using namespace NWindows;
using namespace NFile;

namespace SevenZip::Core
{
    namespace
    {
        std::wstring WidenAscii(const AString& value)
        {
            std::wstring result;
            result.reserve(value.Len());
            for (unsigned i = 0; i < value.Len(); ++i)
            {
                result.push_back(static_cast<wchar_t>(static_cast<unsigned char>(value[i])));
            }
            return result;
        }

        std::wstring FormatDigest(const CHasherState& hasher, unsigned groupIndex)
        {
            char buffer[256]{};
            HashHexToString(buffer, hasher.Digests[groupIndex], hasher.DigestSize);
            return WidenAscii(AString(buffer));
        }

        class HashCallbackImpl final : public IHashCallbackUI
        {
        public:
            explicit HashCallbackImpl(const HashCallbacks& callbacks)
                : _callbacks(callbacks)
            {
            }

            bool canceled = false;
            std::uint64_t totalBytes = 0;
            std::uint64_t completedBytes = 0;
            std::uint64_t totalFiles = 0;
            std::uint64_t completedFiles = 0;
            std::uint32_t errors = 0;
            std::wstring phase = L"Preparing";
            std::wstring currentItem;

            // ---- IHashCallbackUI ----
            HRESULT StartScanning() override
            {
                phase = L"Scanning files";
                currentItem.clear();
                ReportInternal(true);
                return CheckCancel() ? E_ABORT : S_OK;
            }

            HRESULT FinishScanning(const CDirItemsStat& st) override
            {
                totalFiles = static_cast<std::uint64_t>(st.NumFiles + st.NumAltStreams);
                totalBytes = static_cast<std::uint64_t>(st.GetTotalBytes());
                ReportInternal(true);
                return CheckCancel() ? E_ABORT : S_OK;
            }

            HRESULT SetNumFiles(UInt64 numFiles) override
            {
                totalFiles = static_cast<std::uint64_t>(numFiles);
                return CheckCancel() ? E_ABORT : S_OK;
            }

            HRESULT SetTotal(UInt64 size) override
            {
                totalBytes = static_cast<std::uint64_t>(size);
                ReportInternal(false);
                return S_OK;
            }

            HRESULT SetCompleted(const UInt64* completeValue) override
            {
                if (completeValue != nullptr)
                {
                    completedBytes = static_cast<std::uint64_t>(*completeValue);
                }
                if (CheckCancel())
                {
                    return E_ABORT;
                }
                ReportInternal(false);
                return S_OK;
            }

            HRESULT CheckBreak() override
            {
                return CheckCancel() ? E_ABORT : S_OK;
            }

            HRESULT BeforeFirstFile(const CHashBundle& /*hb*/) override
            {
                phase = L"Hashing files";
                completedBytes = 0;
                completedFiles = 0;
                ReportInternal(true);
                return CheckCancel() ? E_ABORT : S_OK;
            }

            HRESULT GetStream(const wchar_t* name, bool isFolder) override
            {
                currentItem = (name != nullptr) ? name : L"";
                _currentName = currentItem;
                _currentIsDir = isFolder;
                if (CheckCancel())
                {
                    return E_ABORT;
                }
                ReportInternal(false);
                return S_OK;
            }

            HRESULT OpenFileError(const FString& path, DWORD systemError) override
            {
                ++errors;
                const std::wstring message = L"Cannot open file: " + Internal::ToStd(path) + L" : " + Internal::FormatError(HRESULT_FROM_WIN32(systemError));
                Notify(message);
                // S_FALSE tells HashCalc to skip the file and continue.
                return S_FALSE;
            }

            HRESULT SetOperationResult(UInt64 fileSize, const CHashBundle& hb, bool showHash) override
            {
                ++completedFiles;
                if (_currentIsDir)
                {
                    return S_OK;
                }

                HashEntry entry;
                entry.path = _currentName;
                entry.isDir = false;
                entry.size = static_cast<std::uint64_t>(fileSize);
                entry.hashes.reserve(hb.Hashers.Size());
                FOR_VECTOR (i, hb.Hashers)
                {
                    const CHasherState& hasher = hb.Hashers[i];
                    HashValue value;
                    value.name = WidenAscii(hasher.Name);
                    value.hex = FormatDigest(hasher, k_HashCalc_Index_Current);
                    entry.hashes.push_back(std::move(value));
                }
                {
                    const HashEntry& saved = _entries.emplace_back(entry);
                    if (_callbacks.onEntry)
                    {
                        try
                        {
                            _callbacks.onEntry(saved);
                        }
                        catch (...)
                        {
                        }
                    }
                }
                (void)showHash;
                return S_OK;
            }

            HRESULT AfterLastFile(CHashBundle& hb) override
            {
                _result = true;
                _files = static_cast<std::uint64_t>(hb.NumFiles);
                _dirs = static_cast<std::uint64_t>(hb.NumDirs);
                _totalBytes = static_cast<std::uint64_t>(hb.FilesSize + hb.AltStreamsSize);
                _hashErrors = static_cast<std::uint64_t>(hb.NumErrors);
                _totalHashes.clear();
                FOR_VECTOR (i, hb.Hashers)
                {
                    const CHasherState& hasher = hb.Hashers[i];
                    HashValue value;
                    value.name = WidenAscii(hasher.Name);
                    value.hex = FormatDigest(hasher, k_HashCalc_Index_DataSum);
                    _totalHashes.push_back(std::move(value));
                }
                ReportInternal(true);
                return S_OK;
            }

            // ---- IDirItemsCallback ----
            HRESULT ScanError(const FString& path, DWORD systemError) override
            {
                ++errors;
                const std::wstring message = L"Cannot scan file: " + Internal::ToStd(path) + L" : " + Internal::FormatError(HRESULT_FROM_WIN32(systemError));
                Notify(message);
                return S_OK;
            }

            HRESULT ScanProgress(const CDirItemsStat& st, const FString& path, bool /*isDir*/) override
            {
                phase = L"Scanning files";
                totalFiles = static_cast<std::uint64_t>(st.NumFiles + st.NumAltStreams);
                totalBytes = static_cast<std::uint64_t>(st.GetTotalBytes());
                completedBytes = 0;
                currentItem = Internal::ToStd(path);
                if (CheckCancel())
                {
                    return E_ABORT;
                }
                ReportInternal(false);
                return S_OK;
            }

            void Report(bool force)
            {
                ReportInternal(force);
            }

            // ---- Output state ----
            bool _result = false;
            std::uint64_t _files = 0;
            std::uint64_t _dirs = 0;
            std::uint64_t _totalBytes = 0;
            std::uint64_t _hashErrors = 0;
            std::vector<HashValue> _totalHashes;
            std::vector<HashEntry> _entries;

        private:
            static constexpr ULONGLONG kThrottleMs = 50;

            bool CheckCancel()
            {
                if (canceled)
                {
                    return true;
                }
                if (_callbacks.isCanceled)
                {
                    try
                    {
                        if (_callbacks.isCanceled())
                        {
                            canceled = true;
                        }
                    }
                    catch (...)
                    {
                    }
                }
                return canceled;
            }

            void ReportInternal(bool force)
            {
                if (!_callbacks.onProgress)
                {
                    return;
                }
                const ULONGLONG now = ::GetTickCount64();
                if (!force && _lastReportTick != 0 && now - _lastReportTick < kThrottleMs)
                {
                    return;
                }
                _lastReportTick = now;
                HashProgress progress;
                progress.phase = phase;
                progress.totalBytes = totalBytes;
                progress.completedBytes = completedBytes;
                progress.totalFiles = totalFiles;
                progress.completedFiles = completedFiles;
                progress.currentItem = currentItem;
                try
                {
                    _callbacks.onProgress(progress);
                }
                catch (...)
                {
                }
            }

            void Notify(const std::wstring& message)
            {
                if (_callbacks.onMessage)
                {
                    try
                    {
                        _callbacks.onMessage(message);
                    }
                    catch (...)
                    {
                    }
                }
            }

            const HashCallbacks& _callbacks;
            std::wstring _currentName;
            bool _currentIsDir = false;
            ULONGLONG _lastReportTick = 0;
        };
    }

    HashResult ComputeHashes(const HashRequest& request, const HashCallbacks& callbacks)
    {
        HashResult result;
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
            if (request.items.empty())
            {
                result.exitCode = 7;
                result.errorMessage = L"No files to hash";
                return result;
            }

            NWildcard::CCensor censor;
            for (const std::wstring& item : request.items)
            {
                NWildcard::CCensorPathProps props;
                props.Recursive = false;
                props.WildcardMatching = true;
                props.MarkMode = NWildcard::kMark_FileOrDir;
                censor.AddPreItem(true, Internal::ToU(item), props);
            }
            censor.AddPathsToCensor(NWildcard::k_RelatPath);
            censor.ExtendExclude();

            CHashOptions options;
            options.Methods.Clear();
            for (const std::wstring& method : request.methods)
            {
                options.Methods.Add(Internal::ToU(method));
            }
            options.PreserveATime = request.preserveATime;
            options.OpenShareForWrite = request.openShareForWrite;
            options.StdInMode = false;
            options.AltStreamsMode = false;
            options.PathMode = NWildcard::k_RelatPath;

            HashCallbackImpl callback(callbacks);
            AString errorInfo;
            const HRESULT hr = HashCalc(censor, options, errorInfo, &callback);

            result.files = callback._files;
            result.dirs = callback._dirs;
            result.totalBytes = callback._totalBytes;
            result.errors = (callback.errors > callback._hashErrors)
                ? static_cast<std::uint64_t>(callback.errors)
                : callback._hashErrors;
            result.totalHashes = std::move(callback._totalHashes);
            result.entries = std::move(callback._entries);

            if (callback.canceled || hr == E_ABORT)
            {
                result.canceled = true;
                result.exitCode = 255;
                result.errorMessage = L"Canceled";
                result.ok = false;
                callback.Report(true);
                return result;
            }

            callback.Report(true);

            if (hr != S_OK)
            {
                result.ok = false;
                result.exitCode = 2;
                std::wstring message = WidenAscii(errorInfo);
                if (message.empty())
                {
                    if (hr == E_NOTIMPL && !request.methods.empty())
                    {
                        message = L"Unsupported hash method";
                    }
                    else
                    {
                        message = Internal::FormatError(hr);
                    }
                }
                if (result.errors > 0)
                {
                    message += L" (errors: " + std::to_wstring(result.errors) + L")";
                }
                result.errorMessage = message;
                return result;
            }

            result.ok = true;
            result.exitCode = (result.errors > 0) ? 1 : 0;
            if (result.errors > 0)
            {
                result.errorMessage = L"Completed with errors";
            }
        }
        catch (...)
        {
            result.ok = false;
            result.canceled = false;
            result.exitCode = 2;
            if (result.errorMessage.empty())
            {
                result.errorMessage = L"Unexpected error while computing hashes";
            }
        }
        return result;
    }
}
