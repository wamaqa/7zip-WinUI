#include <cwctype>
#include <string>
#include <vector>

#include "BridgeInternal.h"

#include "Common/StringConvert.h"
#include "Common/Wildcard.h"
#include "Windows/FileName.h"
#include "Windows/PropVariant.h"
#include "Windows/TimeUtils.h"
#include "7zip/Archive/IArchive.h"
#include "7zip/IPassword.h"
#include "7zip/UI/Common/ArchiveOpenCallback.h"
#include "7zip/UI/Common/DirItem.h"
#include "7zip/UI/Common/ExtractMode.h"
#include "7zip/UI/Common/IFileExtractCallback.h"
#include "7zip/UI/Common/Update.h"

using namespace NWindows;
using namespace NFile;

namespace SevenZip::Core
{
    namespace
    {
        std::wstring ToLowerCopy(std::wstring value)
        {
            for (wchar_t& c : value)
            {
                c = static_cast<wchar_t>(std::towlower(c));
            }
            return value;
        }

        UString ToSystemString(const std::wstring& value)
        {
            return Internal::ToU(value);
        }

        class UpdateCallbackImpl final
            : public IUpdateCallbackUI2
            , public IOpenCallbackUI
        {
        public:
            UpdateCallbackImpl(const UpdateRequest& request, const UpdateCallbacks& callbacks)
                : _request(request), _callbacks(callbacks)
            {
                if (request.compress.passwordDefined)
                {
                    _password = request.compress.password;
                    _passwordDefined = true;
                    _initialPasswordPending = true;
                }
            }

            // Output state read by UpdateArchive() after UpdateArchive returns.
            bool canceled = false;
            std::uint64_t totalBytes = 0;
            std::uint64_t completedBytes = 0;
            std::uint64_t totalItems = 0;
            std::uint64_t completedItems = 0;
            std::uint64_t processedBytes = 0;
            std::uint64_t packedBytes = 0;
            std::uint64_t archiveSize = 0;
            std::uint32_t numVolumes = 0;
            std::uint32_t added = 0;
            std::uint32_t updated = 0;
            std::uint32_t deleted = 0;
            std::uint32_t skipped = 0;
            std::uint32_t errors = 0;
            std::wstring fatalError;
            std::wstring currentItem;
            std::wstring phase = L"Preparing";

            // ---- IUpdateCallbackUI ----
            HRESULT WriteSfx(const wchar_t* name, UInt64 /*size*/) override
            {
                if (name != nullptr)
                {
                    currentItem = name;
                }
                return S_OK;
            }

            HRESULT SetTotal(UInt64 size) override
            {
                totalBytes = static_cast<std::uint64_t>(size);
                Report(false);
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
                Report(false);
                return S_OK;
            }

            HRESULT SetRatioInfo(const UInt64* inSize, const UInt64* outSize) override
            {
                if (inSize != nullptr)
                {
                    processedBytes = static_cast<std::uint64_t>(*inSize);
                }
                if (outSize != nullptr)
                {
                    packedBytes = static_cast<std::uint64_t>(*outSize);
                }
                return CheckCancel() ? E_ABORT : S_OK;
            }

            HRESULT CheckBreak() override
            {
                return CheckCancel() ? E_ABORT : S_OK;
            }

            HRESULT SetNumItems(const CArcToDoStat& stat) override
            {
                totalItems = static_cast<std::uint64_t>(stat.Get_NumDataItems_Total());
                Report(true);
                return S_OK;
            }

            HRESULT GetStream(const wchar_t* name, bool /*isDir*/, bool /*isAnti*/, UInt32 mode) override
            {
                if (name != nullptr && name[0] != 0)
                {
                    currentItem = name;
                }
                if (mode == NUpdateNotifyOp::kAdd)
                {
                    phase = L"Adding files";
                }
                else if (mode == NUpdateNotifyOp::kUpdate)
                {
                    phase = L"Updating archive";
                }
                if (CheckCancel())
                {
                    return E_ABORT;
                }
                Report(false);
                return S_OK;
            }

            HRESULT OpenFileError(const FString& path, DWORD systemError) override
            {
                ++errors;
                const std::wstring message = L"Cannot open file: " + Internal::ToStd(path) + L" : " + Internal::FormatError(HRESULT_FROM_WIN32(systemError));
                if (fatalError.empty())
                {
                    fatalError = message;
                }
                Notify(message);
                return S_OK;
            }

            HRESULT ReadingFileError(const FString& path, DWORD systemError) override
            {
                ++errors;
                const std::wstring message = L"Error reading file: " + Internal::ToStd(path) + L" : " + Internal::FormatError(HRESULT_FROM_WIN32(systemError));
                if (fatalError.empty())
                {
                    fatalError = message;
                }
                Notify(message);
                return S_OK;
            }

            HRESULT SetOperationResult(Int32 /*opRes*/) override
            {
                ++completedItems;
                return S_OK;
            }

            HRESULT ReportExtractResult(Int32 opRes, Int32 /*isEncrypted*/, const wchar_t* name) override
            {
                if (opRes != NArchive::NExtract::NOperationResult::kOK)
                {
                    ++errors;
                    std::wstring message = L"Cannot read existing archive data";
                    if (name != nullptr && name[0] != 0)
                    {
                        message += L" : ";
                        message += name;
                    }
                    if (fatalError.empty())
                    {
                        fatalError = message;
                    }
                    Notify(message);
                }
                return S_OK;
            }

            HRESULT ReportUpdateOperation(UInt32 op, const wchar_t* name, bool /*isDir*/) override
            {
                switch (op)
                {
                case NUpdateNotifyOp::kAdd: ++added; phase = L"Adding files"; break;
                case NUpdateNotifyOp::kUpdate: ++updated; phase = L"Updating archive"; break;
                case NUpdateNotifyOp::kDelete: ++deleted; phase = L"Deleting items"; break;
                case NUpdateNotifyOp::kSkip: ++skipped; break;
                case NUpdateNotifyOp::kRepack: phase = L"Updating archive"; break;
                default: break;
                }
                if (name != nullptr && name[0] != 0)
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

            HRESULT CryptoGetTextPassword2(Int32* passwordIsDefined, BSTR* password) override
            {
                if (password == nullptr || passwordIsDefined == nullptr)
                {
                    return E_POINTER;
                }
                *password = nullptr;
                *passwordIsDefined = 0;

                if (_initialPasswordPending)
                {
                    _initialPasswordPending = false;
                    *passwordIsDefined = 1;
                    return AllocateBstr(_password, password);
                }
                if (!_passwordDefined && _request.compress.askPassword)
                {
                    if (!PromptPassword(_prompted))
                    {
                        return E_ABORT;
                    }
                }
                if (_passwordDefined)
                {
                    *passwordIsDefined = 1;
                    return AllocateBstr(_password, password);
                }
                return S_OK;
            }

            HRESULT CryptoGetTextPassword(BSTR* password) override
            {
                if (password == nullptr)
                {
                    return E_POINTER;
                }
                *password = nullptr;

                if (_initialPasswordPending)
                {
                    _initialPasswordPending = false;
                    return AllocateBstr(_password, password);
                }
                if (!_passwordDefined)
                {
                    if (!PromptPassword(_prompted))
                    {
                        return E_ABORT;
                    }
                }
                return AllocateBstr(_password, password);
            }

            HRESULT ShowDeleteFile(const wchar_t* name, bool /*isDir*/) override
            {
                phase = L"Deleting items";
                if (name != nullptr && name[0] != 0)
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

            // ---- IDirItemsCallback ----
            HRESULT ScanError(const FString& path, DWORD systemError) override
            {
                ++errors;
                const std::wstring message = L"Cannot scan file: " + Internal::ToStd(path) + L" : " + Internal::FormatError(HRESULT_FROM_WIN32(systemError));
                if (fatalError.empty())
                {
                    fatalError = message;
                }
                Notify(message);
                return S_OK;
            }

            HRESULT ScanProgress(const CDirItemsStat& st, const FString& path, bool /*isDir*/) override
            {
                phase = L"Scanning files";
                totalBytes = static_cast<std::uint64_t>(st.GetTotalBytes());
                completedBytes = 0;
                totalItems = static_cast<std::uint64_t>(st.Get_NumDataItems());
                completedItems = 0;
                processedBytes = 0;
                packedBytes = 0;
                currentItem = Internal::ToStd(path);
                if (CheckCancel())
                {
                    return E_ABORT;
                }
                Report(false);
                return S_OK;
            }

            // ---- IUpdateCallbackUI2 ----
            HRESULT OpenResult(const CCodecs* codecs, const CArchiveLink& arcLink, const wchar_t* /*name*/, HRESULT result) override
            {
                if (result == E_ABORT)
                {
                    canceled = true;
                    return E_ABORT;
                }
                if (result != S_OK && result != S_FALSE)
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

            HRESULT StartScanning() override
            {
                phase = L"Scanning files";
                currentItem.clear();
                completeBytesReset();
                totalItems = 0;
                completedItems = 0;
                processedBytes = 0;
                packedBytes = 0;
                Report(true);
                return S_OK;
            }

            HRESULT FinishScanning(const CDirItemsStat& /*st*/) override
            {
                return S_OK;
            }

            HRESULT StartOpenArchive(const wchar_t* /*name*/) override
            {
                phase = L"Opening archive";
                Report(true);
                return S_OK;
            }

            HRESULT StartArchive(const wchar_t* /*name*/, bool updating) override
            {
                phase = updating ? L"Updating archive" : L"Creating archive";
                currentItem.clear();
                completedItems = 0;
                processedBytes = 0;
                packedBytes = 0;
                Report(true);
                return S_OK;
            }

            HRESULT FinishArchive(const CFinishArchiveStat& st) override
            {
                archiveSize = static_cast<std::uint64_t>(st.OutArcFileSize);
                numVolumes = static_cast<std::uint32_t>(st.NumVolumes);
                return S_OK;
            }

            HRESULT DeletingAfterArchiving(const FString& path, bool /*isDir*/) override
            {
                phase = L"Deleting source files";
                currentItem = Internal::ToStd(path);
                if (CheckCancel())
                {
                    return E_ABORT;
                }
                Report(false);
                return S_OK;
            }

            HRESULT FinishDeletingAfterArchiving() override
            {
                return S_OK;
            }

            HRESULT MoveArc_Start(const wchar_t* /*srcTempPath*/, const wchar_t* /*destFinalPath*/, UInt64 /*size*/, Int32 /*updateMode*/) override
            {
                return S_OK;
            }

            HRESULT MoveArc_Progress(UInt64 total, UInt64 current) override
            {
                totalBytes = static_cast<std::uint64_t>(total);
                completedBytes = static_cast<std::uint64_t>(current);
                if (CheckCancel())
                {
                    return E_ABORT;
                }
                Report(false);
                return S_OK;
            }

            HRESULT MoveArc_Finish() override
            {
                return S_OK;
            }

            // ---- IOpenCallbackUI ----
            HRESULT Open_CheckBreak() override
            {
                return CheckCancel() ? E_ABORT : S_OK;
            }

            HRESULT Open_SetTotal(const UInt64* /*files*/, const UInt64* bytes) override
            {
                if (bytes != nullptr)
                {
                    totalBytes = static_cast<std::uint64_t>(*bytes);
                }
                return S_OK;
            }

            HRESULT Open_SetCompleted(const UInt64* /*files*/, const UInt64* /*bytes*/) override
            {
                return CheckCancel() ? E_ABORT : S_OK;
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

                UpdateProgress progress;
                progress.phase = phase;
                progress.totalBytes = totalBytes;
                progress.completedBytes = completedBytes;
                progress.totalItems = totalItems;
                progress.completedItems = completedItems;
                progress.processedBytes = processedBytes;
                progress.packedBytes = packedBytes;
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

            void completeBytesReset()
            {
                totalBytes = 0;
                completedBytes = 0;
            }

            static HRESULT AllocateBstr(const std::wstring& value, BSTR* out)
            {
                *out = ::SysAllocStringLen(value.c_str(), static_cast<UINT>(value.size()));
                return *out != nullptr ? S_OK : E_OUTOFMEMORY;
            }

            bool PromptPassword(bool previousFailed)
            {
                std::wstring value;
                bool ok = false;
                if (_callbacks.getPassword)
                {
                    try
                    {
                        ok = _callbacks.getPassword(value, previousFailed);
                    }
                    catch (...)
                    {
                        ok = false;
                    }
                }
                _prompted = true;
                if (!ok)
                {
                    canceled = true;
                    return false;
                }
                _password = value;
                _passwordDefined = true;
                return true;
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

            const UpdateRequest& _request;
            const UpdateCallbacks& _callbacks;
            std::wstring _password;
            bool _passwordDefined = false;
            bool _initialPasswordPending = false;
            bool _prompted = false;
            ULONGLONG _lastReportTick = 0;
        };

        std::wstring BuildUpdateErrorText(const CUpdateErrorInfo& errorInfo, HRESULT hr, const std::wstring& fallback)
        {
            std::wstring text;
            if (!errorInfo.Message.IsEmpty())
            {
                text += Internal::ToStd(MultiByteToUnicodeString(errorInfo.Message, CP_UTF8));
            }
            if (errorInfo.SystemError != 0)
            {
                if (!text.empty())
                {
                    text += L" : ";
                }
                text += Internal::FormatError(HRESULT_FROM_WIN32(errorInfo.SystemError));
            }
            FOR_VECTOR (i, errorInfo.FileNames)
            {
                if (!text.empty())
                {
                    text += L" : ";
                }
                text += Internal::ToStd(errorInfo.FileNames[i]);
            }
            if (text.empty() && !fallback.empty())
            {
                text = fallback;
            }
            if (text.empty() && hr != S_OK)
            {
                text = Internal::FormatError(hr);
            }
            return text;
        }
    }

    UpdateResult UpdateArchive(const UpdateRequest& request, const UpdateCallbacks& callbacks)
    {
        UpdateResult result;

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
            if ((request.action == UpdateAction::Add || request.action == UpdateAction::Update) && request.items.empty())
            {
                result.exitCode = 7;
                result.errorMessage = L"No files to add";
                return result;
            }
            if (request.action == UpdateAction::Delete && request.items.empty())
            {
                result.exitCode = 7;
                result.errorMessage = L"No items to delete";
                return result;
            }
            if (request.action == UpdateAction::Rename && request.renames.empty())
            {
                result.exitCode = 7;
                result.errorMessage = L"No rename pairs specified";
                return result;
            }

            const CompressOptions& compress = request.compress;
            const std::wstring formatLower = ToLowerCopy(compress.format);

            CUpdateOptions options;
            switch (request.pathMode)
            {
            case UpdatePathMode::Full:
                options.PathMode = NWildcard::k_FullPath;
                break;
            case UpdatePathMode::Absolute:
                options.PathMode = NWildcard::k_AbsPath;
                break;
            case UpdatePathMode::Relative:
            default:
                options.PathMode = NWildcard::k_RelatPath;
                break;
            }
            options.UpdateArchiveItself = true;
            options.DeleteAfterCompressing = request.deleteAfterCompressing;
            options.OpenShareForWrite = compress.compressSharedFiles;
            if (!compress.sfxModule.empty())
            {
                options.SfxMode = true;
                options.SfxModule = ToSystemString(compress.sfxModule);
            }
            if (compress.storeSymLinks) options.SymLinks.SetTrueTrue();
            if (compress.storeHardLinks) options.HardLinks.SetTrueTrue();
            if (compress.storeAltStreams) options.AltStreams.SetTrueTrue();
            if (compress.storeSecurity) options.NtSecurity.SetTrueTrue();
            options.SetArcMTime = compress.setArcMTime;
            options.PreserveATime = compress.preserveATime;

            options.Commands.Clear();
            CUpdateArchiveCommand command;
            switch (request.action)
            {
            case UpdateAction::Add:
            case UpdateAction::Update:
            {
                // The Add dialog's "Update mode" selects the action set directly.
                // Without an explicit mode keep the historical defaults:
                // Add -> k_ActionSet_Add, Update -> k_ActionSet_Update.
                if (request.updateMode == UpdateMode::UpdateAndAdd)
                {
                    command.ActionSet = NUpdateArchive::k_ActionSet_Update;
                }
                else if (request.updateMode == UpdateMode::FreshenExisting)
                {
                    command.ActionSet = NUpdateArchive::k_ActionSet_Fresh;
                }
                else if (request.updateMode == UpdateMode::Synchronize)
                {
                    command.ActionSet = NUpdateArchive::k_ActionSet_Sync;
                }
                else if (request.action == UpdateAction::Update)
                {
                    command.ActionSet = NUpdateArchive::k_ActionSet_Update;
                }
                else
                {
                    command.ActionSet = NUpdateArchive::k_ActionSet_Add;
                }
                break;
            }
            case UpdateAction::Delete:
                command.ActionSet = NUpdateArchive::k_ActionSet_Delete;
                break;
            case UpdateAction::Rename:
                command.ActionSet = NUpdateArchive::k_ActionSet_Update;
                break;
            }
            options.Commands.Add(command);

            CObjectVector<COpenType> types;
            if (!compress.format.empty())
            {
                const int formatIndex = codecs->FindFormatForArchiveType(Internal::ToU(compress.format));
                if (formatIndex < 0)
                {
                    result.exitCode = 7;
                    result.errorMessage = L"Unsupported archive type: " + compress.format;
                    return result;
                }
                COpenType type;
                type.FormatIndex = formatIndex;
                types.Add(type);
            }

            auto addProperty = [&options](const std::wstring& name, const std::wstring& value)
            {
                CProperty property;
                property.Name = Internal::ToU(name);
                property.Value = Internal::ToU(value);
                options.MethodMode.Properties.Add(property);
            };

            if (compress.level >= 0)
            {
                addProperty(L"x", std::to_wstring(compress.level));
            }
            if (!compress.method.empty())
            {
                addProperty(L"0", compress.method);
            }
            if (!compress.dictionarySize.empty())
            {
                addProperty(L"d", compress.dictionarySize);
            }
            if (!compress.wordSize.empty())
            {
                addProperty(L"fb", compress.wordSize);
            }
            if (!compress.solidSize.empty())
            {
                // A solid block size (e.g. "64m" or "off") overrides the on/off switch.
                addProperty(L"s", compress.solidSize);
            }
            else if (compress.solid == 0)
            {
                addProperty(L"s", L"off");
            }
            else if (compress.solid == 1)
            {
                addProperty(L"s", L"on");
            }
            if (!compress.memUse.empty())
            {
                addProperty(L"memuse", compress.memUse);
            }
            if (compress.threads == 0)
            {
                addProperty(L"mt", L"off");
            }
            else if (compress.threads > 0)
            {
                addProperty(L"mt", std::to_wstring(compress.threads));
            }
            if (compress.encryptHeaders && (formatLower.empty() || formatLower == L"7z"))
            {
                addProperty(L"he", L"on");
            }
            if (compress.zipAes && formatLower == L"zip")
            {
                addProperty(L"em", L"AES256");
            }
            for (const CompressProperty& property : compress.properties)
            {
                addProperty(property.name, property.value);
            }

            for (std::uint64_t volumeSize : compress.volumeSizes)
            {
                if (volumeSize == 0)
                {
                    result.exitCode = 7;
                    result.errorMessage = L"Invalid volume size";
                    return result;
                }
                options.VolumesSizes.Add(static_cast<UInt64>(volumeSize));
            }

            NWildcard::CCensor censor;
            if (request.action == UpdateAction::Add || request.action == UpdateAction::Update)
            {
                for (const std::wstring& item : request.items)
                {
                    NWildcard::CCensorPathProps props;
                    props.Recursive = false;
                    props.WildcardMatching = true;
                    props.MarkMode = NWildcard::kMark_FileOrDir;
                    censor.AddPreItem(true, ToSystemString(item), props);
                }
            }
            else if (request.action == UpdateAction::Delete)
            {
                for (const std::wstring& item : request.items)
                {
                    NWildcard::CCensorPathProps props;
                    props.Recursive = false;
                    props.WildcardMatching = request.wildcardItems;
                    props.MarkMode = NWildcard::kMark_FileOrDir;
                    censor.AddPreItem(true, ToSystemString(item), props);
                }
            }
            else if (request.action == UpdateAction::Rename)
            {
                options.RenameMode = true;
                for (const RenamePair& pair : request.renames)
                {
                    CRenamePair renamePair;
                    renamePair.OldName = ToSystemString(pair.oldName);
                    renamePair.NewName = ToSystemString(pair.newName);
                    renamePair.WildcardParsing = false;
                    renamePair.RecursedType = NRecursedType::kNonRecursed;
                    options.RenamePairs.Add(renamePair);

                    NWildcard::CCensorPathProps props;
                    props.Recursive = false;
                    props.WildcardMatching = false;
                    props.MarkMode = NWildcard::kMark_FileOrDir;
                    censor.AddPreItem(true, ToSystemString(pair.oldName), props);
                }
            }

            UpdateCallbackImpl callbackObject(request, callbacks);
            UpdateCallbackImpl* callbackSpec = &callbackObject;

            CUpdateErrorInfo errorInfo;
            const UString archivePath = ToSystemString(request.archivePath);
            const HRESULT hr = UpdateArchive(
                codecs,
                types,
                archivePath,
                censor,
                options,
                errorInfo,
                static_cast<IOpenCallbackUI*>(callbackSpec),
                static_cast<IUpdateCallbackUI2*>(callbackSpec),
                true);

            result.archiveSize = callbackSpec->archiveSize;
            result.numVolumes = callbackSpec->numVolumes;
            result.added = callbackSpec->added;
            result.updated = callbackSpec->updated;
            result.deleted = callbackSpec->deleted;
            result.skipped = callbackSpec->skipped;
            result.errors = callbackSpec->errors;

            if (callbackSpec->canceled || hr == E_ABORT)
            {
                result.canceled = true;
                result.exitCode = 255;
                result.errorMessage = L"Canceled";
                result.ok = false;
                callbackSpec->Report(true);
                return result;
            }

            const std::wstring errorText = BuildUpdateErrorText(errorInfo, hr, callbackSpec->fatalError);
            callbackSpec->Report(true);

            if (hr != S_OK || errorInfo.ThereIsError())
            {
                result.ok = false;
                result.exitCode = 2;
                result.errorMessage = errorText.empty() ? L"Archive update failed" : errorText;
            }
            else
            {
                result.ok = true;
                result.exitCode = (result.errors > 0) ? 1 : 0;
                if (result.errors > 0)
                {
                    result.errorMessage = L"Completed with warnings";
                }
            }
        }
        catch (...)
        {
            result.ok = false;
            result.canceled = false;
            result.exitCode = 2;
            if (result.errorMessage.empty())
            {
                result.errorMessage = L"Unexpected error during archive update";
            }
        }
        return result;
    }
}