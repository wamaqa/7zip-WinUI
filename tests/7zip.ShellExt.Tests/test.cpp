#include <windows.h>
#include <shobjidl_core.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "CommandTable.h"

using namespace Microsoft::WRL;
using namespace SevenZip::ShellExt;

namespace
{
    int g_failures = 0;

    void Check(bool condition, const wchar_t* message)
    {
        if (condition)
        {
            std::wprintf(L"OK: %s\n", message);
        }
        else
        {
            std::fwprintf(stderr, L"FAIL: %s\n", message);
            ++g_failures;
        }
    }

    void CheckEq(const std::wstring& actual, const std::wstring& expected, const wchar_t* what)
    {
        if (actual == expected)
        {
            std::wprintf(L"OK: %s\n", what);
        }
        else
        {
            std::fwprintf(stderr, L"FAIL: %s (got '%s', expected '%s')\n", what, actual.c_str(), expected.c_str());
            ++g_failures;
        }
    }

    // {8A2C9F5B-1E6D-4B3F-9C2D-7A4B6C8D9E01}
    constexpr GUID kClsidShellExt =
    { 0x8a2c9f5b, 0x1e6d, 0x4b3f, { 0x9c, 0x2d, 0x7a, 0x4b, 0x6c, 0x8d, 0x9e, 0x01 } };

    class MockShellItem final
        : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IShellItem>
    {
    public:
        MockShellItem(std::wstring path, SFGAOF attributes)
            : m_path(std::move(path)), m_attributes(attributes)
        {
        }

        HRESULT __stdcall BindToHandler(IBindCtx*, REFGUID, REFIID, void** ppv) override
        {
            if (ppv != nullptr) *ppv = nullptr;
            return E_NOTIMPL;
        }

        HRESULT __stdcall GetParent(IShellItem** ppsi) override
        {
            if (ppsi != nullptr) *ppsi = nullptr;
            return E_NOTIMPL;
        }

        HRESULT __stdcall GetDisplayName(SIGDN sigdn, LPWSTR* ppszName) override
        {
            if (ppszName == nullptr) return E_POINTER;
            *ppszName = nullptr;
            if (sigdn != SIGDN_FILESYSPATH || m_path.empty()) return E_FAIL;
            const SIZE_T bytes = (m_path.size() + 1) * sizeof(wchar_t);
            LPWSTR buffer = static_cast<LPWSTR>(::CoTaskMemAlloc(bytes));
            if (buffer == nullptr) return E_OUTOFMEMORY;
            std::memcpy(buffer, m_path.c_str(), bytes);
            *ppszName = buffer;
            return S_OK;
        }

        HRESULT __stdcall GetAttributes(SFGAOF mask, SFGAOF* psfgaoAttribs) override
        {
            if (psfgaoAttribs == nullptr) return E_POINTER;
            *psfgaoAttribs = m_attributes & mask;
            return S_OK;
        }

        HRESULT __stdcall Compare(IShellItem*, SICHINTF, int* piOrder) override
        {
            if (piOrder != nullptr) *piOrder = 0;
            return E_NOTIMPL;
        }

    private:
        std::wstring m_path;
        SFGAOF m_attributes;
    };

    class MockShellItemArray final
        : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IShellItemArray>
    {
    public:
        explicit MockShellItemArray(std::initializer_list<std::pair<std::wstring, SFGAOF>> entries)
        {
            for (const auto& entry : entries)
            {
                m_items.push_back(Make<MockShellItem>(entry.first, entry.second));
            }
        }

        HRESULT __stdcall BindToHandler(IBindCtx*, REFGUID, REFIID, void** ppvOut) override
        {
            if (ppvOut != nullptr) *ppvOut = nullptr;
            return E_NOTIMPL;
        }

        HRESULT __stdcall GetPropertyStore(GETPROPERTYSTOREFLAGS, REFIID, void** ppv) override
        {
            if (ppv != nullptr) *ppv = nullptr;
            return E_NOTIMPL;
        }

        HRESULT __stdcall GetPropertyDescriptionList(REFPROPERTYKEY, REFIID, void** ppv) override
        {
            if (ppv != nullptr) *ppv = nullptr;
            return E_NOTIMPL;
        }

        HRESULT __stdcall GetAttributes(SIATTRIBFLAGS, SFGAOF mask, SFGAOF* psfgaoAttribs) override
        {
            if (psfgaoAttribs == nullptr) return E_POINTER;
            SFGAOF result = mask;
            for (const auto& item : m_items)
            {
                SFGAOF attrs = 0;
                item->GetAttributes(mask, &attrs);
                result &= attrs;
            }
            *psfgaoAttribs = m_items.empty() ? 0 : result;
            return S_OK;
        }

        HRESULT __stdcall GetCount(DWORD* pdwNumItems) override
        {
            if (pdwNumItems == nullptr) return E_POINTER;
            *pdwNumItems = static_cast<DWORD>(m_items.size());
            return S_OK;
        }

        HRESULT __stdcall GetItemAt(DWORD dwIndex, IShellItem** ppsi) override
        {
            if (ppsi == nullptr) return E_POINTER;
            *ppsi = nullptr;
            if (dwIndex >= m_items.size()) return E_INVALIDARG;
            *ppsi = m_items[dwIndex].Get();
            (*ppsi)->AddRef();
            return S_OK;
        }

        HRESULT __stdcall EnumItems(IEnumShellItems** ppenumShellItems) override
        {
            if (ppenumShellItems != nullptr) *ppenumShellItems = nullptr;
            return E_NOTIMPL;
        }

    private:
        std::vector<ComPtr<MockShellItem>> m_items;
    };

    constexpr SFGAOF kAttrFile = SFGAO_FILESYSTEM;
    constexpr SFGAOF kAttrDir = SFGAO_FILESYSTEM | SFGAO_FOLDER;

    std::wstring ExeDirectory()
    {
        wchar_t buffer[32768]{};
        const DWORD length = ::GetModuleFileNameW(nullptr, buffer, ARRAYSIZE(buffer));
        std::wstring path(buffer, length);
        const size_t slash = path.find_last_of(L"\\/");
        return slash == std::wstring::npos ? std::wstring{} : path.substr(0, slash);
    }

    std::wstring RepoRoot()
    {
        std::wstring dir = ExeDirectory();
        for (int i = 0; i < 5; ++i)
        {
            const size_t slash = dir.find_last_of(L"\\/");
            if (slash == std::wstring::npos)
            {
                return {};
            }
            dir = dir.substr(0, slash);
        }
        return dir;
    }

    std::wstring TakeAndFree(LPWSTR value)
    {
        if (value == nullptr)
        {
            return {};
        }
        std::wstring result(value);
        ::CoTaskMemFree(value);
        return result;
    }

    std::wstring TitleOf(IExplorerCommand* command, IShellItemArray* array)
    {
        LPWSTR name = nullptr;
        const HRESULT hr = command->GetTitle(array, &name);
        if (hr != S_OK)
        {
            if (name != nullptr) ::CoTaskMemFree(name);
            return {};
        }
        return TakeAndFree(name);
    }

    // Explorer's Windows 11 context menu host treats every non-negative HRESULT as
    // success and dereferences the returned string; S_OK must always come with a
    // non-null allocated string (empty is allowed, e.g. for separators).
    struct StringCallResult
    {
        HRESULT hr = E_FAIL;
        LPWSTR value = nullptr;
        bool nonNull = false;
        std::wstring text;
    };

    StringCallResult TakeStringResult(HRESULT hr, LPWSTR value)
    {
        StringCallResult result;
        result.hr = hr;
        result.value = value;
        result.nonNull = value != nullptr;
        if (value != nullptr)
        {
            result.text = TakeAndFree(value);
        }
        return result;
    }

    bool SatisfiesStringContract(const StringCallResult& result)
    {
        // S_OK (not S_FALSE) and a non-null string that the caller can run wcslen on.
        return result.hr == S_OK && result.nonNull;
    }

    EXPCMDSTATE StateOf(IExplorerCommand* command, IShellItemArray* array)
    {
        EXPCMDSTATE state = ECS_HIDDEN;
        command->GetState(array, FALSE, &state);
        return state;
    }

    EXPCMDFLAGS FlagsOf(IExplorerCommand* command)
    {
        EXPCMDFLAGS flags = ECF_DEFAULT;
        command->GetFlags(&flags);
        return flags;
    }

    std::vector<ComPtr<IExplorerCommand>> EnumerateCommands(IExplorerCommand* parent)
    {
        std::vector<ComPtr<IExplorerCommand>> result;
        ComPtr<IEnumExplorerCommand> enumerator;
        if (FAILED(parent->EnumSubCommands(enumerator.GetAddressOf())) || !enumerator)
        {
            return result;
        }
        for (;;)
        {
            IExplorerCommand* child = nullptr;
            ULONG fetched = 0;
            const HRESULT hr = enumerator->Next(1, &child, &fetched);
            if (hr != S_OK || fetched != 1 || child == nullptr)
            {
                if (child != nullptr) child->Release();
                break;
            }
            ComPtr<IExplorerCommand> command;
            command.Attach(child);
            result.push_back(std::move(command));
        }
        return result;
    }

    SelectionInfo MakeSelection(std::initializer_list<MenuItemInfo> items)
    {
        SelectionInfo selection;
        selection.items = items;
        return selection;
    }

    MenuItemInfo Item(std::wstring path, bool isDirectory = false)
    {
        MenuItemInfo info;
        info.path = std::move(path);
        info.isDirectory = isDirectory;
        return info;
    }

    void TestCommandTablePure()
    {
        // ---- path utilities ----
        CheckEq(QuoteArgument(L"abc"), L"abc", L"QuoteArgument: plain");
        CheckEq(QuoteArgument(L"a b"), L"\"a b\"", L"QuoteArgument: space");
        CheckEq(QuoteArgument(L"C:\\My Files\\"), L"\"C:\\My Files\\\\\"", L"QuoteArgument: trailing backslash before quote");
        CheckEq(QuoteArgument(L"a\"b"), L"\"a\\\"b\"", L"QuoteArgument: embedded quote");

        Check(IsArchivePath(L"C:\\data\\file.7z") && IsArchivePath(L"C:\\data\\FILE.ZIP") && IsArchivePath(L"C:\\data\\a.tar.001") && IsArchivePath(L"C:\\data\\a.tar.gz"), L"CommandTable: archive extensions recognized");
        Check(!IsArchivePath(L"C:\\data\\notes.txt") && !IsArchivePath(L"C:\\data\\report.pdf") && !IsArchivePath(L"C:\\data\\photo.jpg"), L"CommandTable: excluded document/media extensions rejected");
        Check(IsArchivePath(L"C:\\data\\container.docx") && IsArchivePath(L"C:\\data\\README"), L"CommandTable: non-excluded extensions and extensionless files look like archives");
        CheckEq(GetExtractFolderName(L"C:\\data\\sample.zip"), L"sample", L"GetExtractFolderName: zip");
        CheckEq(GetExtractFolderName(L"C:\\data\\sample.tar.gz"), L"sample.tar", L"GetExtractFolderName: tar.gz keeps .tar");
        CheckEq(GetExtractFolderName(L"C:\\data\\sample.tar.001"), L"sample.tar", L"GetExtractFolderName: tar.001 strips .001 only");
        CheckEq(GetExtractFolderName(L"C:\\data\\sample.zip.001"), L"sample", L"GetExtractFolderName: zip.001 strips both");
        CheckEq(GetExtractFolderName(L"C:\\data\\sample.7z.002"), L"sample.7z", L"GetExtractFolderName: non-first volume strips last extension only");
        CheckEq(GetExtractFolderName(L"C:\\data\\backup.part1.rar"), L"backup", L"GetExtractFolderName: rar part1 volume");
        CheckEq(GetExtractFolderName(L"C:\\data\\README"), L"README~", L"GetExtractFolderName: extensionless name gets tilde");
        CheckEq(GetExtractFolderName(L"C:\\data\\a_b_.zip"), L"a_b_", L"GetExtractFolderName: stored name");
        CheckEq(GetParentDirectory(L"C:\\data\\file.txt"), L"C:\\data", L"GetParentDirectory: file");
        CheckEq(GetParentDirectory(L"C:\\data"), L"C:\\", L"GetParentDirectory: child of root");
        CheckEq(GetParentDirectory(L"C:\\"), L"C:\\", L"GetParentDirectory: root");

        // ---- selection info ----
        auto singleArchive = MakeSelection({ Item(L"C:\\data\\sample.zip") });
        Check(singleArchive.AllEligible() && singleArchive.AllFiles() && singleArchive.AllArchives() && singleArchive.SingleArchive() && singleArchive.SingleOpenable(), L"Selection: single archive flags");
        // 7-Zip's archive-name collision rule: "sample.zip" already uses "sample" + archive extension,
        // so the suggested name becomes "sample_2".
        CheckEq(singleArchive.BaseName(), L"sample_2", L"Selection: base name avoids collision with sample.zip");
        CheckEq(GetArchiveTargetPath(singleArchive, L".7z"), L"C:\\data\\sample_2.7z", L"Selection: target archive path avoids sample.zip");
        CheckEq(singleArchive.HashBaseName(), L"sample.zip", L"Selection: hash base name keeps single file name");
        CheckEq(GetHashTargetPath(singleArchive), L"C:\\data\\sample.zip.sha256", L"Selection: hash target path");

        auto singleText = MakeSelection({ Item(L"C:\\data\\notes.txt") });
        Check(singleText.AllEligible() && singleText.AllFiles() && !singleText.AllArchives() && !singleText.SingleOpenable(), L"Selection: single text file is not an archive candidate");
        CheckEq(singleText.BaseName(), L"notes", L"Selection: base name for single text file");
        CheckEq(GetArchiveTargetPath(singleText, L".7z"), L"C:\\data\\notes.7z", L"Selection: target archive path for text file");

        auto singleDocx = MakeSelection({ Item(L"C:\\data\\container.docx") });
        Check(singleDocx.SingleOpenable(), L"Selection: docx is treated as archive candidate (7-Zip exclude list)");

        auto singleFolder = MakeSelection({ Item(L"C:\\data\\myfolder", true) });
        Check(singleFolder.AllEligible() && !singleFolder.AllFiles() && !singleFolder.AllArchives() && !singleFolder.SingleOpenable(), L"Selection: single folder flags");
        CheckEq(singleFolder.BaseName(), L"myfolder", L"Selection: base name for folder");
        CheckEq(GetArchiveTargetPath(singleFolder, L".zip"), L"C:\\data\\myfolder.zip", L"Selection: target archive path for folder");

        auto multiSameDir = MakeSelection({ Item(L"C:\\data\\a.txt"), Item(L"C:\\data\\dir", true) });
        CheckEq(multiSameDir.ParentDirectory(), L"C:\\data", L"Selection: multi parent directory");
        CheckEq(multiSameDir.BaseName(), L"data", L"Selection: base name for multi selection (parent folder)");
        CheckEq(GetArchiveTargetPath(multiSameDir, L".7z"), L"C:\\data\\data.7z", L"Selection: target archive path for multi selection");
        CheckEq(GetHashTargetPath(multiSameDir), L"C:\\data\\data.sha256", L"Selection: hash target path for multi selection");

        auto multiDiffDir = MakeSelection({ Item(L"C:\\left\\a.txt"), Item(L"C:\\right\\b.txt") });
        CheckEq(multiDiffDir.ParentDirectory(), L"C:\\left", L"Selection: parent directory is the first item's folder");
        CheckEq(GetArchiveTargetPath(multiDiffDir, L".zip"), L"C:\\left\\left.zip", L"Selection: target path uses first item's folder name");

        auto multiDriveRoot = MakeSelection({ Item(L"C:\\a.txt"), Item(L"D:\\b.txt") });
        CheckEq(multiDriveRoot.ParentDirectory(), L"C:\\", L"Selection: parent directory of root-level first item");
        CheckEq(GetArchiveTargetPath(multiDriveRoot, L".7z"), L"C:\\C.7z", L"Selection: target path uses drive letter at drive root");

        auto collision = MakeSelection({ Item(L"C:\\work\\foo\\a.txt"), Item(L"C:\\work\\foo\\foo.7z"), Item(L"C:\\work\\foo\\foo_2.7z") });
        CheckEq(collision.BaseName(), L"foo_3", L"Selection: collision skips existing name_N suffixes");

        auto virtualItem = MakeSelection({ Item(L"", false) });
        virtualItem.items[0].isFilesystem = false;
        Check(!virtualItem.AllEligible() && GetState(CommandId::Root, virtualItem) == CommandState::Hidden, L"Selection: non-filesystem item hides root");

        auto driveItem = MakeSelection({ Item(L"C:\\", true) });
        driveItem.items[0].isDrive = true;
        Check(!driveItem.AllEligible() && GetState(CommandId::Compress7z, driveItem) == CommandState::Hidden, L"Selection: drive root hides compress");

        // ---- states and titles ----
        Check(GetState(CommandId::Root, SelectionInfo{}) == CommandState::Hidden, L"State: empty selection hides root");
        Check(GetState(CommandId::Root, singleArchive) == CommandState::Enabled, L"State: root enabled for archive");
        Check(GetState(CommandId::OpenArchive, singleArchive) == CommandState::Enabled, L"State: open archive enabled");
        Check(GetState(CommandId::OpenAsGroup, singleArchive) == CommandState::Enabled, L"State: open-as group enabled");
        Check(GetState(CommandId::OpenAs7z, singleArchive) == CommandState::Enabled, L"State: open-as child enabled");
        Check(GetState(CommandId::ExtractFiles, singleArchive) == CommandState::Enabled, L"State: extract files enabled");
        Check(GetState(CommandId::ExtractHere, singleArchive) == CommandState::Enabled, L"State: extract here enabled");
        Check(GetState(CommandId::ExtractToFolder, singleArchive) == CommandState::Enabled, L"State: extract to folder enabled for single archive");
        Check(GetState(CommandId::TestArchive, singleArchive) == CommandState::Enabled, L"State: test archive enabled");
        Check(GetState(CommandId::OpenArchive, singleFolder) == CommandState::Hidden, L"State: open archive hidden for folder");
        Check(GetState(CommandId::OpenAsGroup, singleFolder) == CommandState::Hidden, L"State: open-as group hidden for folder");
        Check(GetState(CommandId::ExtractFiles, singleFolder) == CommandState::Hidden, L"State: extract files hidden for folder");
        Check(GetState(CommandId::ExtractHere, singleFolder) == CommandState::Hidden, L"State: extract here hidden for folder");
        Check(GetState(CommandId::TestArchive, singleFolder) == CommandState::Hidden, L"State: test hidden for folder");
        Check(GetState(CommandId::AddToArchive, singleFolder) == CommandState::Enabled, L"State: add to archive enabled for folder");
        Check(GetState(CommandId::Compress7z, singleFolder) == CommandState::Enabled, L"State: compress enabled for folder");
        Check(GetState(CommandId::HashSHA256, singleFolder) == CommandState::Enabled, L"State: hash enabled for folder");

        Check(GetState(CommandId::OpenArchive, singleText) == CommandState::Hidden, L"State: open archive hidden for regular file");
        Check(GetState(CommandId::ExtractFiles, singleText) == CommandState::Hidden, L"State: extract files hidden for regular file");
        Check(GetState(CommandId::TestArchive, singleText) == CommandState::Hidden, L"State: test hidden for regular file");
        Check(GetState(CommandId::Compress7z, singleText) == CommandState::Enabled, L"State: compress enabled for regular file");

        auto multiArchives = MakeSelection({ Item(L"C:\\a\\one.zip"), Item(L"C:\\b\\two.7z") });
        Check(GetState(CommandId::OpenArchive, multiArchives) == CommandState::Hidden, L"State: open archive hidden for multiple archives");
        Check(GetState(CommandId::OpenAsGroup, multiArchives) == CommandState::Hidden, L"State: open-as group hidden for multiple archives");
        Check(GetState(CommandId::ExtractFiles, multiArchives) == CommandState::Enabled, L"State: batch extract files enabled for multiple archives");
        Check(GetState(CommandId::ExtractHere, multiArchives) == CommandState::Enabled, L"State: batch extract here enabled for multiple archives");
        Check(GetState(CommandId::ExtractToFolder, multiArchives) == CommandState::Enabled, L"State: extract to *\\ enabled for multiple archives");
        Check(GetState(CommandId::TestArchive, multiArchives) == CommandState::Enabled, L"State: batch test enabled for multiple archives");

        auto mixed = MakeSelection({ Item(L"C:\\data\\a.zip"), Item(L"C:\\data\\b.txt") });
        Check(GetState(CommandId::ExtractHere, mixed) == CommandState::Hidden && GetState(CommandId::Compress7z, mixed) == CommandState::Enabled, L"State: selection with excluded file only allows compress/hash");
        auto mixedOpenable = MakeSelection({ Item(L"C:\\data\\a.zip"), Item(L"C:\\data\\b.docx") });
        Check(GetState(CommandId::ExtractHere, mixedOpenable) == CommandState::Enabled, L"State: selection of archive candidates allows extract");

        CheckEq(GetTitle(CommandId::Root, singleArchive, Language::English), L"7zip-WinUI", L"Title EN: root");
        CheckEq(GetTitle(CommandId::OpenArchive, singleArchive, Language::English), L"Open archive", L"Title EN: open archive");
        CheckEq(GetTitle(CommandId::OpenAsGroup, singleArchive, Language::English), L"Open archive", L"Title EN: open-as group");
        CheckEq(GetTitle(CommandId::ExtractFiles, singleArchive, Language::English), L"Extract files...", L"Title EN: extract files");
        CheckEq(GetTitle(CommandId::ExtractHere, singleArchive, Language::English), L"Extract Here", L"Title EN: extract here");
        CheckEq(GetTitle(CommandId::ExtractToFolder, singleArchive, Language::English), L"Extract to \"sample\\\"", L"Title EN: extract to folder");
        CheckEq(GetTitle(CommandId::ExtractToFolder, multiArchives, Language::English), L"Extract to \"*\\\"", L"Title EN: extract to wildcard folder");
        CheckEq(GetTitle(CommandId::TestArchive, singleArchive, Language::English), L"Test archive", L"Title EN: test archive");
        CheckEq(GetTitle(CommandId::AddToArchive, singleArchive, Language::English), L"Add to archive...", L"Title EN: add to archive dialog");
        CheckEq(GetTitle(CommandId::Compress7z, singleText, Language::English), L"Add to \"notes.7z\"", L"Title EN: add to 7z");
        CheckEq(GetTitle(CommandId::Compress7z, singleArchive, Language::English), L"Add to \"sample_2.7z\"", L"Title EN: add to 7z avoids collision");
        CheckEq(GetTitle(CommandId::CompressZip, singleFolder, Language::English), L"Add to \"myfolder.zip\"", L"Title EN: add to zip");
        CheckEq(GetTitle(CommandId::HashGroup, singleArchive, Language::English), L"CRC SHA", L"Title EN: hash group");
        CheckEq(GetTitle(CommandId::HashXXH64, singleArchive, Language::English), L"XXH64", L"Title EN: hash XXH64");
        CheckEq(GetTitle(CommandId::HashMD5, singleArchive, Language::English), L"MD5", L"Title EN: hash MD5");
        CheckEq(GetTitle(CommandId::HashSHA256, singleArchive, Language::English), L"SHA-256", L"Title EN: hash SHA-256");
        CheckEq(GetTitle(CommandId::HashSHA384, singleArchive, Language::English), L"SHA-384", L"Title EN: hash SHA-384");
        CheckEq(GetTitle(CommandId::HashSHA512, singleArchive, Language::English), L"SHA-512", L"Title EN: hash SHA-512");
        CheckEq(GetTitle(CommandId::HashSHA3_256, singleArchive, Language::English), L"SHA3-256", L"Title EN: hash SHA3-256");
        CheckEq(GetTitle(CommandId::HashBLAKE2sp, singleArchive, Language::English), L"BLAKE2sp", L"Title EN: hash BLAKE2sp");
        CheckEq(GetTitle(CommandId::HashAll, singleArchive, Language::English), L"*", L"Title EN: hash all");
        CheckEq(GetTitle(CommandId::HashGenerateSHA256, singleText, Language::English), L"SHA-256 -> notes.txt.sha256", L"Title EN: generate SHA-256 file");
        CheckEq(GetTitle(CommandId::HashTestArchive, singleArchive, Language::English), L"Test archive : Checksum", L"Title EN: test archive checksum");
        CheckEq(GetTitle(CommandId::OpenAsHashExtract, singleArchive, Language::English), L"#:e", L"Title EN: open-as hash extract");

        CheckEq(GetTitle(CommandId::OpenArchive, singleArchive, Language::Chinese), L"打开压缩包", L"Title ZH: open archive");
        CheckEq(GetTitle(CommandId::ExtractFiles, singleArchive, Language::Chinese), L"解压文件...", L"Title ZH: extract files");
        CheckEq(GetTitle(CommandId::ExtractHere, singleArchive, Language::Chinese), L"解压到当前文件夹", L"Title ZH: extract here");
        CheckEq(GetTitle(CommandId::ExtractToFolder, singleArchive, Language::Chinese), L"解压到 \"sample\\\"", L"Title ZH: extract to folder");
        CheckEq(GetTitle(CommandId::ExtractToFolder, multiArchives, Language::Chinese), L"解压到 \"*\\\"", L"Title ZH: extract to wildcard folder");
        CheckEq(GetTitle(CommandId::TestArchive, singleArchive, Language::Chinese), L"测试压缩包", L"Title ZH: test archive");
        CheckEq(GetTitle(CommandId::AddToArchive, singleArchive, Language::Chinese), L"添加到压缩包...", L"Title ZH: add to archive dialog");
        CheckEq(GetTitle(CommandId::Compress7z, singleText, Language::Chinese), L"添加到 \"notes.7z\"", L"Title ZH: add to 7z");
        CheckEq(GetTitle(CommandId::CompressZip, singleFolder, Language::Chinese), L"添加到 \"myfolder.zip\"", L"Title ZH: add to zip");

        Check(HasSubCommands(CommandId::Root) && HasSubCommands(CommandId::HashGroup) && HasSubCommands(CommandId::OpenAsGroup) && !HasSubCommands(CommandId::OpenArchive), L"CommandTable: subcommand flags");
        Check(IsSeparator(CommandId::Separator1) && IsSeparator(CommandId::Separator2) && IsSeparator(CommandId::Separator3) && !IsSeparator(CommandId::Compress7z), L"CommandTable: separator flags");
        Check(GetSubCommands(CommandId::Root).size() == 12 && GetSubCommands(CommandId::HashGroup).size() == 14 && GetSubCommands(CommandId::OpenAsGroup).size() == 7, L"CommandTable: subcommand lists");

        // ---- invocations ----
        auto spaced = MakeSelection({ Item(L"C:\\My Files\\a b.zip") });
        auto inv = BuildInvocations(CommandId::OpenArchive, spaced);
        Check(inv.size() == 1 && inv[0].executable == L"7zFM.exe" && inv[0].arguments == L"--open \"C:\\My Files\\a b.zip\"", L"Invocations: open archive");

        inv = BuildInvocations(CommandId::OpenAsZip, spaced);
        Check(inv.size() == 1 && inv[0].executable == L"7zFM.exe" && inv[0].arguments == L"--open \"C:\\My Files\\a b.zip\" -tzip", L"Invocations: open archive as zip");
        inv = BuildInvocations(CommandId::OpenAsHashExtract, spaced);
        Check(inv.size() == 1 && inv[0].arguments == L"--open \"C:\\My Files\\a b.zip\" -t#:e", L"Invocations: open archive as #:e");
        inv = BuildInvocations(CommandId::OpenAsAll, spaced);
        Check(inv.size() == 1 && inv[0].arguments == L"--open \"C:\\My Files\\a b.zip\" -t*", L"Invocations: open archive as *");

        inv = BuildInvocations(CommandId::ExtractFiles, spaced);
        Check(inv.size() == 1 && inv[0].executable == L"7zG.exe" && inv[0].arguments == L"x \"C:\\My Files\\a b.zip\" -o\"C:\\My Files\\a b\" -ad", L"Invocations: extract files dialog");

        inv = BuildInvocations(CommandId::ExtractHere, spaced);
        Check(inv.size() == 1 && inv[0].executable == L"7zG.exe" && inv[0].arguments == L"x \"C:\\My Files\\a b.zip\" -o\"C:\\My Files\"", L"Invocations: extract here with spaces");

        inv = BuildInvocations(CommandId::ExtractToFolder, spaced);
        Check(inv.size() == 1 && inv[0].arguments == L"x \"C:\\My Files\\a b.zip\" -o\"C:\\My Files\\a b\" -spe", L"Invocations: extract to folder");

        inv = BuildInvocations(CommandId::ExtractHere, multiArchives);
        Check(inv.size() == 2 && inv[0].arguments == L"x C:\\a\\one.zip -oC:\\a" && inv[1].arguments == L"x C:\\b\\two.7z -oC:\\a", L"Invocations: batch extract here uses first item's folder");
        inv = BuildInvocations(CommandId::TestArchive, multiArchives);
        Check(inv.size() == 2 && inv[0].arguments == L"t C:\\a\\one.zip" && inv[1].arguments == L"t C:\\b\\two.7z", L"Invocations: batch test");
        inv = BuildInvocations(CommandId::ExtractToFolder, multiArchives);
        Check(inv.size() == 2 && inv[0].arguments == L"x C:\\a\\one.zip -oC:\\a\\* -spe" && inv[1].arguments == L"x C:\\b\\two.7z -oC:\\a\\* -spe", L"Invocations: batch extract to *\\");
        inv = BuildInvocations(CommandId::ExtractFiles, multiArchives);
        Check(inv.size() == 2 && inv[0].arguments == L"x C:\\a\\one.zip -oC:\\a\\* -ad" && inv[1].arguments == L"x C:\\b\\two.7z -oC:\\a\\* -ad", L"Invocations: batch extract files dialog");

        inv = BuildInvocations(CommandId::AddToArchive, multiSameDir);
        Check(inv.size() == 1 && inv[0].executable == L"7zG.exe" && inv[0].arguments == L"a -ad -saa -- C:\\data\\data C:\\data\\a.txt C:\\data\\dir", L"Invocations: add to archive dialog");
        inv = BuildInvocations(CommandId::Compress7z, multiSameDir);
        Check(inv.size() == 1 && inv[0].arguments == L"a -t7z -sae -- C:\\data\\data.7z C:\\data\\a.txt C:\\data\\dir", L"Invocations: compress 7z multi selection");
        inv = BuildInvocations(CommandId::CompressZip, singleFolder);
        Check(inv.size() == 1 && inv[0].arguments == L"a -tzip -sae -- C:\\data\\myfolder.zip C:\\data\\myfolder", L"Invocations: compress zip folder");
        inv = BuildInvocations(CommandId::Compress7z, singleFolder, L"C:\\Temp\\list one.lst");
        Check(inv.size() == 1 && inv[0].arguments == L"a -t7z -sae -i@\"C:\\Temp\\list one.lst\" -- C:\\data\\myfolder.7z", L"Invocations: compress 7z with item list file");

        inv = BuildInvocations(CommandId::HashSHA256, multiSameDir);
        Check(inv.size() == 1 && inv[0].executable == L"7zG.exe" && inv[0].arguments == L"h -scrcSHA256 C:\\data\\a.txt C:\\data\\dir", L"Invocations: hash SHA256");
        inv = BuildInvocations(CommandId::HashXXH64, multiSameDir);
        Check(inv.size() == 1 && inv[0].arguments == L"h -scrcXXH64 C:\\data\\a.txt C:\\data\\dir", L"Invocations: hash XXH64");
        inv = BuildInvocations(CommandId::HashMD5, singleText);
        Check(inv.size() == 1 && inv[0].arguments == L"h -scrcMD5 C:\\data\\notes.txt", L"Invocations: hash MD5");
        inv = BuildInvocations(CommandId::HashSHA384, singleText);
        Check(inv.size() == 1 && inv[0].arguments == L"h -scrcSHA384 C:\\data\\notes.txt", L"Invocations: hash SHA384");
        inv = BuildInvocations(CommandId::HashSHA512, singleText);
        Check(inv.size() == 1 && inv[0].arguments == L"h -scrcSHA512 C:\\data\\notes.txt", L"Invocations: hash SHA512");
        inv = BuildInvocations(CommandId::HashSHA3_256, singleText);
        Check(inv.size() == 1 && inv[0].arguments == L"h -scrcSHA3-256 C:\\data\\notes.txt", L"Invocations: hash SHA3-256");
        inv = BuildInvocations(CommandId::HashBLAKE2sp, singleArchive);
        Check(inv.size() == 1 && inv[0].arguments == L"h -scrcBLAKE2sp C:\\data\\sample.zip", L"Invocations: hash BLAKE2sp");
        inv = BuildInvocations(CommandId::HashAll, singleFolder);
        Check(inv.size() == 1 && inv[0].arguments == L"h -scrc* C:\\data\\myfolder", L"Invocations: hash all");
        inv = BuildInvocations(CommandId::HashSHA256, multiSameDir, L"C:\\Temp\\list.lst");
        Check(inv.size() == 1 && inv[0].arguments == L"h -scrcSHA256 -i@C:\\Temp\\list.lst", L"Invocations: hash with item list file");

        inv = BuildInvocations(CommandId::HashGenerateSHA256, singleText);
        Check(inv.size() == 1 && inv[0].executable == L"7zG.exe" && inv[0].arguments == L"a -thash -sae -- C:\\data\\notes.txt.sha256 C:\\data\\notes.txt", L"Invocations: generate SHA-256 file");
        inv = BuildInvocations(CommandId::HashGenerateSHA256, multiSameDir);
        Check(inv.size() == 1 && inv[0].arguments == L"a -thash -sae -- C:\\data\\data.sha256 C:\\data\\a.txt C:\\data\\dir", L"Invocations: generate SHA-256 file for multiple items");
        inv = BuildInvocations(CommandId::HashGenerateSHA256, singleText, L"C:\\Temp\\list.lst");
        Check(inv.size() == 1 && inv[0].arguments == L"a -thash -sae -i@C:\\Temp\\list.lst -- C:\\data\\notes.txt.sha256", L"Invocations: generate SHA-256 with item list file");
        inv = BuildInvocations(CommandId::HashTestArchive, singleArchive);
        Check(inv.size() == 1 && inv[0].executable == L"7zG.exe" && inv[0].arguments == L"t -thash C:\\data\\sample.zip", L"Invocations: test archive checksum");
        inv = BuildInvocations(CommandId::HashTestArchive, multiArchives);
        Check(inv.size() == 2 && inv[0].arguments == L"t -thash C:\\a\\one.zip" && inv[1].arguments == L"t -thash C:\\b\\two.7z", L"Invocations: batch test archive checksum");

        Check(BuildInvocations(CommandId::OpenArchive, singleFolder).empty(), L"Invocations: hidden command produces no launch");
        Check(BuildInvocations(CommandId::ExtractHere, singleText).empty(), L"Invocations: hidden extract produces no launch");
        Check(BuildInvocations(CommandId::Root, singleArchive).empty() && BuildInvocations(CommandId::HashGroup, singleArchive).empty() && BuildInvocations(CommandId::OpenAsGroup, singleArchive).empty(), L"Invocations: group commands produce no launch");
    }

    void TestComInterface()
    {
        const std::wstring repo = RepoRoot();
        // Match the DLL built for this configuration. _DEBUG is defined by the
        // project's UseDebugLibraries setting; NDEBUG is not defined in Release here.
#ifdef _DEBUG
        const std::wstring dllPath = repo + L"\\src\\7zip.ShellExt\\bin\\x64\\Debug\\7zipShellExt.dll";
#else
        const std::wstring dllPath = repo + L"\\src\\7zip.ShellExt\\bin\\x64\\Release\\7zipShellExt.dll";
#endif
        HMODULE module = ::LoadLibraryW(dllPath.c_str());
        if (module == nullptr)
        {
            std::fwprintf(stderr, L"FAIL: cannot load %s (error %lu)\n", dllPath.c_str(), ::GetLastError());
            ++g_failures;
            return;
        }
        Check(true, L"ShellExt COM: DLL loaded");

        using DllGetClassObjectFn = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
        auto getClassObject = reinterpret_cast<DllGetClassObjectFn>(::GetProcAddress(module, "DllGetClassObject"));
        Check(getClassObject != nullptr, L"ShellExt COM: DllGetClassObject exported");
        using DllCanUnloadNowFn = HRESULT(STDAPICALLTYPE*)();
        auto canUnloadNow = reinterpret_cast<DllCanUnloadNowFn>(::GetProcAddress(module, "DllCanUnloadNow"));
        Check(canUnloadNow != nullptr, L"ShellExt COM: DllCanUnloadNow exported");
        if (canUnloadNow)
        {
            Check(canUnloadNow() == S_OK, L"ShellExt COM: DLL unloadable with no live objects");
        }

        ComPtr<IClassFactory> factory;
        HRESULT hr = getClassObject ? getClassObject(kClsidShellExt, IID_IClassFactory, reinterpret_cast<void**>(factory.GetAddressOf())) : E_FAIL;
        Check(hr == S_OK && factory, L"ShellExt COM: class factory created");
        if (canUnloadNow)
        {
            Check(canUnloadNow() == S_FALSE, L"ShellExt COM: DLL stays loaded while class factory is alive");
        }

        // Unknown CLSID must fail.
        if (getClassObject)
        {
            GUID unknown = GUID_NULL;
            void* ppv = nullptr;
            hr = getClassObject(unknown, IID_IClassFactory, &ppv);
            Check(hr == CLASS_E_CLASSNOTAVAILABLE && ppv == nullptr, L"ShellExt COM: unknown CLSID rejected");
        }

        ComPtr<IExplorerCommand> root;
        hr = factory ? factory->CreateInstance(nullptr, IID_IExplorerCommand, reinterpret_cast<void**>(root.GetAddressOf())) : E_FAIL;
        Check(hr == S_OK && root, L"ShellExt COM: root IExplorerCommand created");
        if (canUnloadNow)
        {
            Check(canUnloadNow() == S_FALSE, L"ShellExt COM: DLL stays loaded while command object is alive");
        }
        if (!root)
        {
            return;
        }

        // ---- root metadata ----
        Check(FlagsOf(root.Get()) == ECF_HASSUBCOMMANDS, L"ShellExt COM: root has ECF_HASSUBCOMMANDS");
        GUID canonical = GUID_NULL;
        Check(root->GetCanonicalName(&canonical) == S_OK && IsEqualGUID(canonical, kClsidShellExt), L"ShellExt COM: root canonical name equals CLSID");
        LPWSTR rootTitleValue = nullptr;
        const HRESULT rootTitleHr = root->GetTitle(nullptr, &rootTitleValue);
        const StringCallResult rootTitle = TakeStringResult(rootTitleHr, rootTitleValue);
        Check(SatisfiesStringContract(rootTitle) && rootTitle.text == L"7zip-WinUI", L"ShellExt COM: root title string contract");
        LPWSTR tooltip = nullptr;
        const HRESULT rootTooltipHr = root->GetToolTip(nullptr, &tooltip);
        const StringCallResult rootTooltip = TakeStringResult(rootTooltipHr, tooltip);
        Check(SatisfiesStringContract(rootTooltip) && !rootTooltip.text.empty(), L"ShellExt COM: root tooltip present");
        LPWSTR icon = nullptr;
        const HRESULT rootIconHr = root->GetIcon(nullptr, &icon);
        const StringCallResult rootIcon = TakeStringResult(rootIconHr, icon);
        // A missing icon must still be S_OK with a non-null (empty) string, never
        // S_FALSE + nullptr: Explorer would pass the null string to wcslen.
        Check(SatisfiesStringContract(rootIcon) &&
            (rootIcon.text.empty() || rootIcon.text.find(L"7zip.ico") != std::wstring::npos),
            L"ShellExt COM: root icon path is a .ico or an allocated empty string");

        // ---- empty selection ----
        MockShellItemArray emptyArray({});
        Check(StateOf(root.Get(), &emptyArray) == ECS_HIDDEN, L"ShellExt COM: root hidden for empty selection");

        MockShellItemArray folderArray({ { L"C:\\data\\myfolder", kAttrDir } });
        MockShellItemArray fileArray({ { L"C:\\data\\notes.txt", kAttrFile } });
        MockShellItemArray archiveArray({ { L"C:\\data\\sample.zip", kAttrFile } });
        MockShellItemArray twoArchiveArray({ { L"C:\\a\\one.zip", kAttrFile }, { L"C:\\b\\two.7z", kAttrFile } });
        MockShellItemArray virtualArray({ { L"", static_cast<SFGAOF>(0) } });

        Check(StateOf(root.Get(), &virtualArray) == ECS_HIDDEN, L"ShellExt COM: root hidden for non-filesystem item");
        Check(StateOf(root.Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: root enabled for archive file");
        Check(StateOf(root.Get(), &folderArray) == ECS_ENABLED, L"ShellExt COM: root enabled for folder");

        // ---- enumerate root subcommands ----
        // Order: OpenArchive, OpenAsGroup, ExtractFiles, ExtractHere, ExtractToFolder, TestArchive,
        //        Sep1, AddToArchive, Compress7z, CompressZip, Sep2, HashGroup
        auto children = EnumerateCommands(root.Get());
        Check(children.size() == 12, L"ShellExt COM: root enumerates 12 subcommands");
        if (children.size() != 12)
        {
            return;
        }
        Check(FlagsOf(children[0].Get()) == ECF_DEFAULT, L"ShellExt COM: leaf flag");
        Check(FlagsOf(children[1].Get()) == ECF_HASSUBCOMMANDS, L"ShellExt COM: open-as group flagged as submenu");
        Check(FlagsOf(children[6].Get()) == ECF_ISSEPARATOR && FlagsOf(children[10].Get()) == ECF_ISSEPARATOR, L"ShellExt COM: separators flagged");
        Check(TitleOf(children[6].Get(), &archiveArray).empty(), L"ShellExt COM: separator has no title");
        Check(FlagsOf(children[11].Get()) == ECF_HASSUBCOMMANDS, L"ShellExt COM: hash group flagged as submenu");

        // Separators must still satisfy the string contract (S_OK + non-null string).
        // Windows.UI.FileExplorer.dll (Win11 context menu host) calls wcslen on the
        // returned string whenever hr >= 0, so S_FALSE + nullptr crashes Explorer.
        for (int separatorIndex : { 6, 10 })
        {
            IExplorerCommand* separator = children[static_cast<size_t>(separatorIndex)].Get();
            LPWSTR separatorText = nullptr;
            const HRESULT separatorTitleHr = separator->GetTitle(&archiveArray, &separatorText);
            const StringCallResult title = TakeStringResult(separatorTitleHr, separatorText);
            Check(SatisfiesStringContract(title) && title.text.empty(), L"ShellExt COM: separator GetTitle is S_OK with allocated empty string");
            LPWSTR separatorTipValue = nullptr;
            const HRESULT separatorTipHr = separator->GetToolTip(&archiveArray, &separatorTipValue);
            const StringCallResult separatorTip = TakeStringResult(separatorTipHr, separatorTipValue);
            Check(SatisfiesStringContract(separatorTip) && separatorTip.text.empty(), L"ShellExt COM: separator GetToolTip is S_OK with allocated empty string");
            LPWSTR separatorIconValue = nullptr;
            const HRESULT separatorIconHr = separator->GetIcon(&archiveArray, &separatorIconValue);
            const StringCallResult separatorIcon = TakeStringResult(separatorIconHr, separatorIconValue);
            Check(SatisfiesStringContract(separatorIcon) && separatorIcon.text.empty(), L"ShellExt COM: separator GetIcon is S_OK with allocated empty string");
        }
        for (int leafIndex : { 0, 2, 7, 11 })
        {
            LPWSTR leafIconValue = nullptr;
            const HRESULT leafIconHr = children[static_cast<size_t>(leafIndex)]->GetIcon(&archiveArray, &leafIconValue);
            const StringCallResult leafIcon = TakeStringResult(leafIconHr, leafIconValue);
            Check(SatisfiesStringContract(leafIcon) &&
                (leafIcon.text.empty() || leafIcon.text.find(L"7zip.ico") != std::wstring::npos),
                L"ShellExt COM: command GetIcon is S_OK with an allocated string");
        }

        // Single archive selection (titles depend on OS UI language; accept either language).
        Check(StateOf(children[0].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: open enabled for archive");
        Check(StateOf(children[1].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: open-as group enabled for archive");
        Check(StateOf(children[2].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: extract files enabled for archive");
        Check(StateOf(children[3].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: extract here enabled for archive");
        Check(StateOf(children[4].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: extract to folder enabled for single archive");
        Check(StateOf(children[5].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: test enabled for archive");
        Check(StateOf(children[7].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: add to archive enabled for archive");
        Check(StateOf(children[8].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: compress 7z enabled for archive");
        Check(StateOf(children[9].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: compress zip enabled for archive");
        Check(StateOf(children[11].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: hash group enabled for archive");

        const std::wstring extractToTitle = TitleOf(children[4].Get(), &archiveArray);
        Check(extractToTitle.find(L"sample\\\"") != std::wstring::npos, L"ShellExt COM: extract-to title contains archive folder name");
        const std::wstring compress7zTitle = TitleOf(children[8].Get(), &archiveArray);
        Check(compress7zTitle.find(L"\"sample_2.7z\"") != std::wstring::npos, L"ShellExt COM: compress title contains collision-safe sample_2.7z");

        // Windows marks browsable archive files (.zip) with SFGAO_FOLDER as well. They are
        // still files on disk, so open/extract/test must stay available and the suggested
        // archive name must strip ".zip" (regression: zip files only showed compress/hash).
        {
            wchar_t tempDir[MAX_PATH + 1]{};
            ::GetTempPathW(ARRAYSIZE(tempDir), tempDir);
            const std::wstring zipPath = std::wstring(tempDir) + L"7zipShellExtTest_" + std::to_wstring(::GetCurrentProcessId()) + L".zip";
            HANDLE zipFile = ::CreateFileW(zipPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
            if (zipFile != INVALID_HANDLE_VALUE)
            {
                ::CloseHandle(zipFile);
            }
            MockShellItemArray realZipArray({ { zipPath, kAttrFile | SFGAO_FOLDER } });
            Check(StateOf(children[0].Get(), &realZipArray) == ECS_ENABLED, L"ShellExt COM: open enabled for zip file marked SFGAO_FOLDER");
            Check(StateOf(children[1].Get(), &realZipArray) == ECS_ENABLED, L"ShellExt COM: open-as enabled for zip file marked SFGAO_FOLDER");
            Check(StateOf(children[2].Get(), &realZipArray) == ECS_ENABLED, L"ShellExt COM: extract files enabled for zip file marked SFGAO_FOLDER");
            Check(StateOf(children[3].Get(), &realZipArray) == ECS_ENABLED, L"ShellExt COM: extract here enabled for zip file marked SFGAO_FOLDER");
            Check(StateOf(children[4].Get(), &realZipArray) == ECS_ENABLED, L"ShellExt COM: extract to folder enabled for zip file marked SFGAO_FOLDER");
            Check(StateOf(children[5].Get(), &realZipArray) == ECS_ENABLED, L"ShellExt COM: test enabled for zip file marked SFGAO_FOLDER");
            const std::wstring realZipTitle = TitleOf(children[8].Get(), &realZipArray);
            Check(realZipTitle.find(L"_2.7z\"") != std::wstring::npos, L"ShellExt COM: compress title strips .zip from a file marked SFGAO_FOLDER");
            ::DeleteFileW(zipPath.c_str());
        }

        // Folder selection: extract/open/test hidden, compress enabled.
        Check(StateOf(children[0].Get(), &folderArray) == ECS_HIDDEN, L"ShellExt COM: open hidden for folder");
        Check(StateOf(children[1].Get(), &folderArray) == ECS_HIDDEN, L"ShellExt COM: open-as group hidden for folder");
        Check(StateOf(children[2].Get(), &folderArray) == ECS_HIDDEN, L"ShellExt COM: extract files hidden for folder");
        Check(StateOf(children[3].Get(), &folderArray) == ECS_HIDDEN, L"ShellExt COM: extract here hidden for folder");
        Check(StateOf(children[4].Get(), &folderArray) == ECS_HIDDEN, L"ShellExt COM: extract to folder hidden for folder");
        Check(StateOf(children[5].Get(), &folderArray) == ECS_HIDDEN, L"ShellExt COM: test hidden for folder");
        Check(StateOf(children[7].Get(), &folderArray) == ECS_ENABLED, L"ShellExt COM: add to archive enabled for folder");
        Check(StateOf(children[8].Get(), &folderArray) == ECS_ENABLED, L"ShellExt COM: compress 7z enabled for folder");
        const std::wstring folderTitle = TitleOf(children[8].Get(), &folderArray);
        Check(folderTitle.find(L"\"myfolder.7z\"") != std::wstring::npos, L"ShellExt COM: compress title contains myfolder.7z");

        // Regular file: only compress/hash available.
        Check(StateOf(children[0].Get(), &fileArray) == ECS_HIDDEN && StateOf(children[2].Get(), &fileArray) == ECS_HIDDEN && StateOf(children[3].Get(), &fileArray) == ECS_HIDDEN, L"ShellExt COM: archive actions hidden for regular file");
        Check(StateOf(children[5].Get(), &fileArray) == ECS_HIDDEN, L"ShellExt COM: test hidden for regular file");
        Check(StateOf(children[8].Get(), &fileArray) == ECS_ENABLED, L"ShellExt COM: compress enabled for regular file");

        // Multiple archives: batch extract/test/to-* folder.
        Check(StateOf(children[0].Get(), &twoArchiveArray) == ECS_HIDDEN && StateOf(children[1].Get(), &twoArchiveArray) == ECS_HIDDEN, L"ShellExt COM: open/open-as hidden for multiple archives");
        Check(StateOf(children[2].Get(), &twoArchiveArray) == ECS_ENABLED && StateOf(children[3].Get(), &twoArchiveArray) == ECS_ENABLED && StateOf(children[5].Get(), &twoArchiveArray) == ECS_ENABLED, L"ShellExt COM: batch extract/test enabled for multiple archives");
        Check(StateOf(children[4].Get(), &twoArchiveArray) == ECS_ENABLED, L"ShellExt COM: extract-to-wildcard-folder enabled for multiple archives");
        const std::wstring multiExtractTitle = TitleOf(children[4].Get(), &twoArchiveArray);
        Check(multiExtractTitle.find(L"\"*\\\"") != std::wstring::npos, L"ShellExt COM: multi extract-to title contains *\\");

        // ---- open-as submenu ----
        auto openAsChildren = EnumerateCommands(children[1].Get());
        Check(openAsChildren.size() == 7, L"ShellExt COM: open-as group enumerates 7 subcommands");
        if (openAsChildren.size() == 7)
        {
            const wchar_t* expectedTitles[] = { L"*", L"#", L"#:e", L"7z", L"zip", L"cab", L"rar" };
            bool titlesMatch = true;
            for (size_t i = 0; i < 7; ++i)
            {
                if (TitleOf(openAsChildren[i].Get(), &archiveArray) != expectedTitles[i])
                {
                    titlesMatch = false;
                }
            }
            Check(titlesMatch, L"ShellExt COM: open-as child titles match 7-Zip");
            Check(StateOf(openAsChildren[0].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: open-as child enabled for archive");
            Check(StateOf(openAsChildren[0].Get(), &folderArray) == ECS_HIDDEN, L"ShellExt COM: open-as child hidden for folder");
        }

        // ---- hash submenu ----
        auto hashChildren = EnumerateCommands(children[11].Get());
        Check(hashChildren.size() == 14, L"ShellExt COM: hash group enumerates 14 subcommands");
        if (hashChildren.size() == 14)
        {
            const wchar_t* expectedHashTitles[] = {
                L"CRC-32", L"CRC-64", L"XXH64", L"MD5", L"SHA-1", L"SHA-256", L"SHA-384", L"SHA-512",
                L"SHA3-256", L"BLAKE2sp", L"*"
            };
            bool hashTitlesMatch = true;
            for (size_t i = 0; i < 11; ++i)
            {
                if (TitleOf(hashChildren[i].Get(), &fileArray) != expectedHashTitles[i])
                {
                    hashTitlesMatch = false;
                }
            }
            Check(hashTitlesMatch, L"ShellExt COM: hash child titles match 7-Zip");
            Check(FlagsOf(hashChildren[11].Get()) == ECF_ISSEPARATOR, L"ShellExt COM: hash separator flagged");
            Check(FlagsOf(hashChildren[12].Get()) == ECF_DEFAULT && FlagsOf(hashChildren[13].Get()) == ECF_DEFAULT, L"ShellExt COM: hash generation and test are leaf commands");
            const std::wstring generateTitle = TitleOf(hashChildren[12].Get(), &fileArray);
            Check(generateTitle.find(L"SHA-256 -> notes.txt.sha256") != std::wstring::npos, L"ShellExt COM: hash generation title");
            const std::wstring testHashTitle = TitleOf(hashChildren[13].Get(), &fileArray);
            Check(testHashTitle.find(L" : ") != std::wstring::npos, L"ShellExt COM: hash test title has separator");
            Check(StateOf(hashChildren[3].Get(), &fileArray) == ECS_ENABLED, L"ShellExt COM: hash child enabled");
        }
        ComPtr<IEnumExplorerCommand> hashEnum;
        Check(hashChildren[0]->EnumSubCommands(hashEnum.GetAddressOf()) == E_NOTIMPL && !hashEnum, L"ShellExt COM: leaf EnumSubCommands returns E_NOTIMPL");

        // ---- canonical names ----
        GUID childGuid = GUID_NULL;
        GUID childGuid2 = GUID_NULL;
        GUID hashGuid = GUID_NULL;
        children[8]->GetCanonicalName(&childGuid);
        children[8]->GetCanonicalName(&childGuid2);
        children[11]->GetCanonicalName(&hashGuid);
        Check(IsEqualGUID(childGuid, childGuid2) && !IsEqualGUID(childGuid, kClsidShellExt) && !IsEqualGUID(hashGuid, childGuid), L"ShellExt COM: canonical GUIDs stable and distinct");

        // ---- enumerator Skip/Reset/Clone ----
        ComPtr<IEnumExplorerCommand> enumerator;
        Check(root->EnumSubCommands(enumerator.GetAddressOf()) == S_OK && enumerator, L"ShellExt COM: enumerator created");
        if (enumerator)
        {
            Check(enumerator->Skip(2) == S_OK, L"ShellExt COM: enumerator skip");
            IExplorerCommand* third = nullptr;
            ULONG fetched = 0;
            Check(enumerator->Next(1, &third, &fetched) == S_OK && fetched == 1 && third != nullptr, L"ShellExt COM: enumerator next after skip");
            if (third != nullptr)
            {
                GUID thirdCanonical = GUID_NULL;
                GUID expectedCanonical = GUID_NULL;
                children[2]->GetCanonicalName(&expectedCanonical);
                third->GetCanonicalName(&thirdCanonical);
                Check(IsEqualGUID(thirdCanonical, expectedCanonical), L"ShellExt COM: skipped to third command (ExtractFiles)");
                third->Release();
            }
            ComPtr<IEnumExplorerCommand> clone;
            enumerator->Reset();
            enumerator->Skip(1);
            if (SUCCEEDED(enumerator->Clone(clone.GetAddressOf())) && clone)
            {
                IExplorerCommand* clonedFirst = nullptr;
                ULONG clonedFetched = 0;
                clone->Next(1, &clonedFirst, &clonedFetched);
                if (clonedFirst != nullptr)
                {
                    GUID clonedGuid = GUID_NULL;
                    GUID expectedGuid = GUID_NULL;
                    children[1]->GetCanonicalName(&expectedGuid);
                    clonedFirst->GetCanonicalName(&clonedGuid);
                    Check(clonedFetched == 1 && IsEqualGUID(clonedGuid, expectedGuid), L"ShellExt COM: clone preserves position");
                    clonedFirst->Release();
                }
                else
                {
                    Check(false, L"ShellExt COM: clone preserves position");
                }
            }
            else
            {
                Check(false, L"ShellExt COM: clone succeeds");
            }
            IExplorerCommand* exhausted[20]{};
            ULONG exhaustedFetched = 0;
            enumerator->Reset();
            const HRESULT exhaustedHr = enumerator->Next(20, exhausted, &exhaustedFetched);
            Check(exhaustedHr == S_FALSE && exhaustedFetched == 12, L"ShellExt COM: Next returns S_FALSE and fetched count at end");
            for (IExplorerCommand* item : exhausted)
            {
                if (item != nullptr) item->Release();
            }
        }

        // ---- Invoke guards (never launches for hidden commands) ----
        Check(children[0]->Invoke(nullptr, nullptr) == E_INVALIDARG, L"ShellExt COM: Invoke(null) rejected");
        Check(children[0]->Invoke(&folderArray, nullptr) == E_FAIL, L"ShellExt COM: Invoke hidden open-archive on folder fails without launching");
        Check(root->Invoke(nullptr, nullptr) == E_INVALIDARG, L"ShellExt COM: root Invoke(null) rejected");

        // Release every wrapper so the module object count drops back to zero; only
        // then may the DLL report that it can be unloaded.
        openAsChildren.clear();
        hashChildren.clear();
        hashEnum.Reset();
        children.clear();
        enumerator.Reset();
        root.Reset();
        factory.Reset();
        if (canUnloadNow)
        {
            Check(canUnloadNow() == S_OK, L"ShellExt COM: DLL unloadable after all objects released");
        }
        // Keep the DLL loaded until process exit.
        (void)module;
    }
}

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    TestCommandTablePure();
    TestComInterface();

    ::CoUninitialize();

    if (g_failures != 0)
    {
        std::fwprintf(stderr, L"%d test(s) failed\n", g_failures);
        return 1;
    }
    std::wprintf(L"All ShellExt tests passed.\n");
    return 0;
}
