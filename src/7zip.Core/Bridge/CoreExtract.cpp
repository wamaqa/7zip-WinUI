#include <string>
#include <vector>

#include "BridgeInternal.h"

#include "Common/Wildcard.h"
#include "Windows/FileName.h"
#include "Windows/PropVariant.h"
#include "Windows/TimeUtils.h"
#include "7zip/Archive/IArchive.h"
#include "7zip/IPassword.h"
#include "7zip/UI/Common/ArchiveExtractCallback.h"
#include "7zip/UI/Common/ArchiveOpenCallback.h"
#include "7zip/UI/Common/Extract.h"
#include "7zip/UI/Common/IFileExtractCallback.h"
#include "7zip/UI/Common/OpenArchive.h"

using namespace NWindows;
using namespace NFile;

namespace SevenZip::Core
{
    namespace
    {
        std::wstring OperationResultText(Int32 opRes, Int32 encrypted, const std::wstring& item)
        {
            const wchar_t* reason = nullptr;
            switch (opRes)
            {
            case NArchive::NExtract::NOperationResult::kOK: return {};
            case NArchive::NExtract::NOperationResult::kUnsupportedMethod: reason = L"Unsupported Method"; break;
            case NArchive::NExtract::NOperationResult::kDataError: reason = L"Data Error"; break;
            case NArchive::NExtract::NOperationResult::kCRCError: reason = L"CRC Failed"; break;
            case NArchive::NExtract::NOperationResult::kUnavailable: reason = L"Unavailable"; break;
            case NArchive::NExtract::NOperationResult::kUnexpectedEnd: reason = L"Unexpected End of Data"; break;
            case NArchive::NExtract::NOperationResult::kDataAfterEnd: reason = L"There are some data after the end of the payload data"; break;
            case NArchive::NExtract::NOperationResult::kIsNotArc: reason = L"Is not archive"; break;
            case NArchive::NExtract::NOperationResult::kHeadersError: reason = L"Headers Error"; break;
            case NArchive::NExtract::NOperationResult::kWrongPassword: reason = L"Wrong Password"; break;
            default: reason = L"Error"; break;
            }
            std::wstring text = reason;
            if (encrypted != 0)
            {
                text += L" : encrypted";
            }
            if (!item.empty())
            {
                text += L" : ";
                text += item;
            }
            return text;
        }

        class ExtractCallback final
            : public IFolderArchiveExtractCallback
            , public ICryptoGetTextPassword
            , public IExtractCallbackUI
            , public IOpenCallbackUI
            , public CMyUnknownImp
        {
        public:
            ExtractCallback(const ExtractRequest& request, const ExtractCallbacks& callbacks)
                : _request(request), _callbacks(callbacks)
            {
                if (request.passwordDefined)
                {
                    _initialPassword = request.password;
                    _initialPasswordPending = true;
                    _lastPassword = request.password;
                }
            }

            // State readable by ExtractArchive after Extract() returns.
            bool canceled = false;
            bool openedNoFiles = false;
            std::uint64_t totalBytes = 0;
            std::uint64_t completedBytes = 0;
            std::uint32_t totalFiles = 0;
            std::uint32_t completedFiles = 0;
            std::uint32_t warnings = 0;
            std::uint32_t errors = 0;
            std::wstring fatalError;
            std::wstring currentItem;

            // ---- IUnknown ----
            HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) throw() override
            {
                if (out == nullptr)
                {
                    return E_POINTER;
                }
                *out = nullptr;
                if (iid == IID_IUnknown || iid == IID_IFolderArchiveExtractCallback)
                {
                    *out = static_cast<IFolderArchiveExtractCallback*>(this);
                }
                else if (iid == IID_IProgress)
                {
                    *out = static_cast<IProgress*>(static_cast<IFolderArchiveExtractCallback*>(this));
                }
                else if (iid == IID_ICryptoGetTextPassword)
                {
                    *out = static_cast<ICryptoGetTextPassword*>(this);
                }
                else
                {
                    return E_NOINTERFACE;
                }
                reinterpret_cast<IUnknown*>(*out)->AddRef();
                return S_OK;
            }

            ULONG STDMETHODCALLTYPE AddRef() throw() override
            {
                return static_cast<ULONG>(::InterlockedIncrement(reinterpret_cast<LONG*>(&_m_RefCount)));
            }

            ULONG STDMETHODCALLTYPE Release() throw() override
            {
                const LONG value = ::InterlockedDecrement(reinterpret_cast<LONG*>(&_m_RefCount));
                if (value == 0)
                {
                    delete this;
                    return 0;
                }
                return static_cast<ULONG>(value);
            }

            // ---- IFolderArchiveExtractCallback / IProgress ----
            HRESULT STDMETHODCALLTYPE SetTotal(UInt64 total) throw() override
            {
                totalBytes = static_cast<std::uint64_t>(total);
                Report(false);
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE SetCompleted(const UInt64* completeValue) throw() override
            {
                if (completeValue != nullptr)
                {
                    completedBytes = static_cast<std::uint64_t>(*completeValue);
                }
                if (CheckCancel())
                {
                    return E_ABORT;
                }
                Report(false);
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE AskOverwrite(
                const wchar_t* existName, const FILETIME* existTime, const UInt64* existSize,
                const wchar_t* newName, const FILETIME* newTime, const UInt64* newSize,
                Int32* answer) throw() override
            {
                if (answer == nullptr)
                {
                    return E_POINTER;
                }
                *answer = NOverwriteAnswer::kAutoRename;
                if (CheckCancel())
                {
                    *answer = NOverwriteAnswer::kCancel;
                    return E_ABORT;
                }
                if (!_callbacks.askOverwrite)
                {
                    return S_OK;
                }

                OverwriteQuery query;
                if (existName != nullptr)
                {
                    query.existingPath = existName;
                }
                if (existTime != nullptr)
                {
                    query.existingTimeDefined = true;
                    query.existingTime = (static_cast<std::uint64_t>(existTime->dwHighDateTime) << 32) | existTime->dwLowDateTime;
                }
                if (existSize != nullptr)
                {
                    query.existingSizeDefined = true;
                    query.existingSize = static_cast<std::uint64_t>(*existSize);
                }
                if (newName != nullptr)
                {
                    query.newPath = newName;
                }
                if (newTime != nullptr)
                {
                    query.newTimeDefined = true;
                    query.newTime = (static_cast<std::uint64_t>(newTime->dwHighDateTime) << 32) | newTime->dwLowDateTime;
                }
                if (newSize != nullptr)
                {
                    query.newSizeDefined = true;
                    query.newSize = static_cast<std::uint64_t>(*newSize);
                }

                OverwriteAnswer result = OverwriteAnswer::AutoRename;
                try
                {
                    result = _callbacks.askOverwrite(query);
                }
                catch (...)
                {
                    result = OverwriteAnswer::Cancel;
                }

                switch (result)
                {
                case OverwriteAnswer::Yes: *answer = NOverwriteAnswer::kYes; return S_OK;
                case OverwriteAnswer::YesToAll: *answer = NOverwriteAnswer::kYesToAll; return S_OK;
                case OverwriteAnswer::No: *answer = NOverwriteAnswer::kNo; return S_OK;
                case OverwriteAnswer::NoToAll: *answer = NOverwriteAnswer::kNoToAll; return S_OK;
                case OverwriteAnswer::AutoRename: *answer = NOverwriteAnswer::kAutoRename; return S_OK;
                case OverwriteAnswer::Cancel:
                default:
                    canceled = true;
                    *answer = NOverwriteAnswer::kCancel;
                    return E_ABORT;
                }
            }

            HRESULT STDMETHODCALLTYPE PrepareOperation(const wchar_t* name, Int32 /*isFolder*/, Int32 askExtractMode, const UInt64* /*position*/) throw() override
            {
                if (askExtractMode != NArchive::NExtract::NAskMode::kSkip && name != nullptr)
                {
                    currentItem = name;
                }
                if (CheckCancel())
                {
                    return E_ABORT;
                }
                Report(false);
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE MessageError(const wchar_t* message) throw() override
            {
                ++errors;
                if (message != nullptr)
                {
                    const std::wstring text(message);
                    if (fatalError.empty())
                    {
                        fatalError = text;
                    }
                    Notify(text);
                }
                return S_OK;
            }

            HRESULT STDMETHODCALLTYPE SetOperationResult(Int32 opRes, Int32 encrypted) throw() override
            {
                ++completedFiles;
                if (opRes != NArchive::NExtract::NOperationResult::kOK)
                {
                    ++errors;
                    const std::wstring text = OperationResultText(opRes, encrypted, currentItem);
                    if (!text.empty())
                    {
                        Notify(text);
                    }
                }
                currentItem.clear();
                Report(false);
                return S_OK;
            }

            // ---- ICryptoGetTextPassword ----
            HRESULT STDMETHODCALLTYPE CryptoGetTextPassword(BSTR* password) throw() override
            {
                if (password == nullptr)
                {
                    return E_POINTER;
                }
                *password = nullptr;

                if (_initialPasswordPending)
                {
                    _initialPasswordPending = false;
                    return AllocateBstr(_initialPassword, password);
                }

                std::wstring value;
                bool ok = false;
                bool hasCallback = static_cast<bool>(_callbacks.getPassword);
                if (hasCallback)
                {
                    try
                    {
                        ok = _callbacks.getPassword(value, _passwordPrompted);
                    }
                    catch (...)
                    {
                        ok = false;
                    }
                }
                else if (_request.passwordDefined)
                {
                    // Non-interactive: reuse the supplied password once it has been tried.
                    value = _lastPassword;
                    ok = true;
                }

                if (!ok)
                {
                    canceled = true;
                    return E_ABORT;
                }
                _passwordPrompted = true;
                _lastPassword = value;
                return AllocateBstr(value, password);
            }

            // ---- IExtractCallbackUI ----
            HRESULT BeforeOpen(const wchar_t* /*name*/, bool /*testMode*/) override
            {
                return CheckCancel() ? E_ABORT : S_OK;
            }

            HRESULT OpenResult(const CCodecs* codecs, const CArchiveLink& arcLink, const wchar_t* /*name*/, HRESULT result) override
            {
                if (result == E_ABORT)
                {
                    canceled = true;
                    return E_ABORT;
                }
                if (result != S_OK)
                {
                    ++errors;
                    const std::wstring text = Internal::BuildArchiveOpenError(codecs, arcLink);
                    if (fatalError.empty())
                    {
                        fatalError = text;
                    }
                    Notify(text);
                }
                return S_OK;
            }

            HRESULT ThereAreNoFiles() override
            {
                openedNoFiles = true;
                return S_OK;
            }

            HRESULT ExtractResult(HRESULT result) override
            {
                if (result == E_ABORT)
                {
                    canceled = true;
                    return E_ABORT;
                }
                if (result != S_OK)
                {
                    const std::wstring text = Internal::FormatError(result);
                    if (fatalError.empty())
                    {
                        fatalError = text;
                    }
                    Notify(text);
                }
                return S_OK;
            }

            HRESULT SetPassword(const UString& password) override
            {
                _lastPassword = Internal::ToStd(password);
                _initialPasswordPending = false;
                return S_OK;
            }

            // ---- IOpenCallbackUI ----
            HRESULT Open_CheckBreak() override
            {
                return CheckCancel() ? E_ABORT : S_OK;
            }

            HRESULT Open_SetTotal(const UInt64* files, const UInt64* bytes) override
            {
                if (files != nullptr)
                {
                    totalFiles = static_cast<std::uint32_t>(*files);
                }
                if (bytes != nullptr)
                {
                    totalBytes = static_cast<std::uint64_t>(*bytes);
                }
                Report(false);
                return S_OK;
            }

            HRESULT Open_SetCompleted(const UInt64* files, const UInt64* bytes) override
            {
                if (files != nullptr)
                {
                    completedFiles = static_cast<std::uint32_t>(*files);
                }
                if (bytes != nullptr)
                {
                    completedBytes = static_cast<std::uint64_t>(*bytes);
                }
                if (CheckCancel())
                {
                    return E_ABORT;
                }
                Report(false);
                return S_OK;
            }

            HRESULT Open_Finished() override
            {
                return CheckCancel() ? E_ABORT : S_OK;
            }

            HRESULT Open_CryptoGetTextPassword(BSTR* password) override
            {
                return CryptoGetTextPassword(password);
            }

            void Report(bool force)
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

                ExtractProgress progress;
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

        private:
            static constexpr ULONGLONG kThrottleMs = 50;

            static HRESULT AllocateBstr(const std::wstring& value, BSTR* out)
            {
                *out = ::SysAllocStringLen(value.c_str(), static_cast<UINT>(value.size()));
                return *out != nullptr ? S_OK : E_OUTOFMEMORY;
            }

            void Notify(const std::wstring& text)
            {
                if (_callbacks.onMessage)
                {
                    try
                    {
                        _callbacks.onMessage(text);
                    }
                    catch (...)
                    {
                    }
                }
            }

            const ExtractRequest& _request;
            const ExtractCallbacks& _callbacks;
            std::wstring _initialPassword;
            bool _initialPasswordPending = false;
            std::wstring _lastPassword;
            bool _passwordPrompted = false;
            ULONGLONG _lastReportTick = 0;
        };
    }

    ExtractResult ExtractArchive(const ExtractRequest& request, const ExtractCallbacks& callbacks)
    {
        ExtractResult result;
        result.testMode = request.testMode;

        try
        {
            CCodecs* codecs = Internal::GetCodecs();
            if (codecs == nullptr)
            {
                result.exitCode = 2;
                result.errorMessage = L"7-Zip codecs failed to load";
                return result;
            }
            if (request.archivePath.empty())
            {
                result.exitCode = 7;
                result.errorMessage = L"No archive name specified";
                return result;
            }
            if (!request.testMode && request.outputDir.empty())
            {
                result.exitCode = 7;
                result.errorMessage = L"No output directory specified";
                return result;
            }

            CExtractOptions options;
            options.TestMode = request.testMode;
            options.OverwriteMode_Force = false;
            switch (request.overwriteMode)
            {
            case OverwriteMode::Overwrite: options.OverwriteMode = NExtract::NOverwriteMode::kOverwrite; break;
            case OverwriteMode::Skip: options.OverwriteMode = NExtract::NOverwriteMode::kSkip; break;
            case OverwriteMode::AutoRename: options.OverwriteMode = NExtract::NOverwriteMode::kRename; break;
            case OverwriteMode::Ask:
            default: options.OverwriteMode = NExtract::NOverwriteMode::kAsk; break;
            }
            options.PathMode = request.extractFlat ? NExtract::NPathMode::kNoPaths : NExtract::NPathMode::kFullPaths;
            // 7zG's default: a "*" component in the output directory is replaced by the archive name.
            options.OutDirMode = NExtractOutDirMode::k_ReplaceAsterisk;
            options.ElimDup.Val = request.eliminateDuplicateFolder;
            options.ElimDup.Def = true;

            if (!request.testMode)
            {
                FString outDir = Internal::ToU(request.outputDir);
                NName::NormalizeDirPathPrefix(outDir);
                options.OutputDir = outDir;
            }

            NWildcard::CCensor censor;
            if (request.items.empty())
            {
                censor.AddPreItem_Wildcard();
            }
            else
            {
                for (const std::wstring& item : request.items)
                {
                    NWildcard::CCensorPathProps props;
                    props.Recursive = false;
                    props.WildcardMatching = true;
                    censor.AddPreItem(true, Internal::ToU(item), props);
                }
            }
            censor.AddPathsToCensor(NWildcard::k_RelatPath);
            censor.ExtendExclude();

            CObjectVector<COpenType> types;
            if (!request.archiveType.empty())
            {
                if (!ParseOpenTypes(*codecs, Internal::ToU(request.archiveType), types))
                {
                    result.exitCode = 7;
                    result.errorMessage = L"Unsupported archive type: " + request.archiveType;
                    return result;
                }
            }
            CIntVector excludedFormats;
            UStringVector arcPaths;
            arcPaths.Add(Internal::ToU(request.archivePath));
            UStringVector arcPathsFull = arcPaths;

            ExtractCallback* callbackSpec = new ExtractCallback(request, callbacks);
            CMyComPtr<IFolderArchiveExtractCallback> callback(callbackSpec);

            UString errorMessage;
            CDecompressStat stat;
            const HRESULT hr = Extract(
                codecs,
                types,
                excludedFormats,
                arcPaths,
                arcPathsFull,
                censor.Pairs.Front().Head,
                options,
                static_cast<IOpenCallbackUI*>(callbackSpec),
                static_cast<IExtractCallbackUI*>(callbackSpec),
                callback,
                nullptr,
                errorMessage,
                stat);

            result.files = static_cast<std::uint64_t>(stat.NumFiles);
            result.folders = static_cast<std::uint64_t>(stat.NumFolders);
            result.unpackSize = static_cast<std::uint64_t>(stat.UnpackSize);
            result.packSize = static_cast<std::uint64_t>(stat.PackSize);
            result.errors = callbackSpec->errors;
            result.warnings = callbackSpec->warnings;

            if (callbackSpec->canceled || hr == E_ABORT)
            {
                result.canceled = true;
                result.exitCode = 255;
                result.errorMessage = L"Canceled";
                callbackSpec->Report(true);
                return result;
            }

            if (!errorMessage.IsEmpty())
            {
                result.errorMessage = Internal::ToStd(errorMessage);
            }
            if (!callbackSpec->fatalError.empty() && result.errorMessage.empty())
            {
                result.errorMessage = callbackSpec->fatalError;
            }

            if (hr == S_OK && result.errors == 0)
            {
                result.ok = true;
                result.exitCode = 0;
            }
            else
            {
                result.ok = false;
                result.exitCode = 2;
                if (result.warnings > 0 && result.errors == 0)
                {
                    result.exitCode = 1;
                }
                if (result.errorMessage.empty())
                {
                    result.errorMessage = (result.errors > 0)
                        ? L"Some files could not be processed"
                        : Internal::FormatError(hr);
                }
            }

            // Emit a final progress update so the UI can settle at 100%.
            if (result.ok)
            {
                if (callbackSpec->totalBytes > 0)
                {
                    callbackSpec->completedBytes = callbackSpec->totalBytes;
                }
                callbackSpec->currentItem.clear();
                callbackSpec->Report(true);
            }
        }
        catch (...)
        {
            result.ok = false;
            result.exitCode = 2;
            if (result.errorMessage.empty())
            {
                result.errorMessage = L"Unexpected error during extraction";
            }
        }
        return result;
    }
}