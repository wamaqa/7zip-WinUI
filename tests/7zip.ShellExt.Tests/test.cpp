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
        Check(!IsArchivePath(L"C:\\data\\notes.txt") && !IsArchivePath(L"C:\\data\\report.docx"), L"CommandTable: non-archive extensions rejected");
        CheckEq(GetExtractFolderName(L"C:\\data\\sample.zip"), L"sample", L"GetExtractFolderName: zip");
        CheckEq(GetExtractFolderName(L"C:\\data\\sample.tar.gz"), L"sample", L"GetExtractFolderName: tar.gz");
        CheckEq(GetExtractFolderName(L"C:\\data\\sample.tar.001"), L"sample", L"GetExtractFolderName: tar.001");
        CheckEq(GetExtractFolderName(L"C:\\data\\sample.7z.002"), L"sample.7z", L"GetExtractFolderName: non-first volume strips last extension only");
        CheckEq(GetParentDirectory(L"C:\\data\\file.txt"), L"C:\\data", L"GetParentDirectory: file");
        CheckEq(GetParentDirectory(L"C:\\data"), L"C:\\", L"GetParentDirectory: child of root");
        CheckEq(GetParentDirectory(L"C:\\"), L"C:\\", L"GetParentDirectory: root");

        // ---- selection info ----
        auto singleArchive = MakeSelection({ Item(L"C:\\data\\sample.zip") });
        Check(singleArchive.AllEligible() && singleArchive.AllArchives() && singleArchive.SingleArchive(), L"Selection: single archive flags");
        CheckEq(GetArchiveTargetPath(singleArchive, L".7z"), L"C:\\data\\sample.7z", L"Selection: target archive path for single file");
        CheckEq(singleArchive.BaseName(), L"sample", L"Selection: base name for single file");

        auto singleFolder = MakeSelection({ Item(L"C:\\data\\myfolder", true) });
        Check(singleFolder.AllEligible() && !singleFolder.AllArchives() && !singleFolder.SingleArchive(), L"Selection: single folder flags");
        CheckEq(GetArchiveTargetPath(singleFolder, L".zip"), L"C:\\data\\myfolder.zip", L"Selection: target archive path for folder");

        auto multiSameDir = MakeSelection({ Item(L"C:\\data\\a.txt"), Item(L"C:\\data\\dir", true) });
        CheckEq(multiSameDir.ParentDirectory(), L"C:\\data", L"Selection: multi parent directory");
        CheckEq(GetArchiveTargetPath(multiSameDir, L".7z"), L"C:\\data\\data.7z", L"Selection: target archive path for multi selection");

        auto multiDiffDir = MakeSelection({ Item(L"C:\\left\\a.txt"), Item(L"C:\\right\\b.txt") });
        CheckEq(multiDiffDir.ParentDirectory(), L"C:\\", L"Selection: common parent directory");
        CheckEq(GetArchiveTargetPath(multiDiffDir, L".zip"), L"C:\\Archive.zip", L"Selection: target archive path when common parent is drive root");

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
        Check(GetState(CommandId::ExtractHere, singleArchive) == CommandState::Enabled, L"State: extract here enabled");
        Check(GetState(CommandId::ExtractToFolder, singleArchive) == CommandState::Enabled, L"State: extract to folder enabled for single archive");
        Check(GetState(CommandId::TestArchive, singleArchive) == CommandState::Enabled, L"State: test archive enabled");
        Check(GetState(CommandId::OpenArchive, singleFolder) == CommandState::Hidden, L"State: open archive hidden for folder");
        Check(GetState(CommandId::ExtractHere, singleFolder) == CommandState::Hidden, L"State: extract here hidden for folder");
        Check(GetState(CommandId::TestArchive, singleFolder) == CommandState::Hidden, L"State: test hidden for folder");
        Check(GetState(CommandId::Compress7z, singleFolder) == CommandState::Enabled, L"State: compress enabled for folder");
        Check(GetState(CommandId::HashSHA256, singleFolder) == CommandState::Enabled, L"State: hash enabled for folder");

        auto singleFile = MakeSelection({ Item(L"C:\\data\\notes.txt") });
        Check(GetState(CommandId::OpenArchive, singleFile) == CommandState::Hidden, L"State: open archive hidden for regular file");
        Check(GetState(CommandId::Compress7z, singleFile) == CommandState::Enabled, L"State: compress enabled for regular file");

        auto multiArchives = MakeSelection({ Item(L"C:\\a\\one.zip"), Item(L"C:\\b\\two.7z") });
        Check(GetState(CommandId::OpenArchive, multiArchives) == CommandState::Hidden, L"State: open archive hidden for multiple archives");
        Check(GetState(CommandId::ExtractHere, multiArchives) == CommandState::Enabled, L"State: batch extract here enabled for multiple archives");
        Check(GetState(CommandId::TestArchive, multiArchives) == CommandState::Enabled, L"State: batch test enabled for multiple archives");
        Check(GetState(CommandId::ExtractToFolder, multiArchives) == CommandState::Hidden, L"State: extract to named folder hidden for multiple archives");

        auto mixed = MakeSelection({ Item(L"C:\\data\\a.zip"), Item(L"C:\\data\\b.txt") });
        Check(GetState(CommandId::ExtractHere, mixed) == CommandState::Hidden && GetState(CommandId::Compress7z, mixed) == CommandState::Enabled, L"State: mixed selection only allows compress/hash");

        CheckEq(GetTitle(CommandId::Root, singleArchive, Language::English), L"7-Zip", L"Title EN: root");
        CheckEq(GetTitle(CommandId::OpenArchive, singleArchive, Language::English), L"Open archive", L"Title EN: open archive");
        CheckEq(GetTitle(CommandId::ExtractHere, singleArchive, Language::English), L"Extract here", L"Title EN: extract here");
        CheckEq(GetTitle(CommandId::ExtractToFolder, singleArchive, Language::English), L"Extract to \"sample\\\"", L"Title EN: extract to folder");
        CheckEq(GetTitle(CommandId::TestArchive, singleArchive, Language::English), L"Test archive", L"Title EN: test archive");
        CheckEq(GetTitle(CommandId::Compress7z, singleArchive, Language::English), L"Add to \"sample.7z\"", L"Title EN: add to 7z");
        CheckEq(GetTitle(CommandId::CompressZip, singleFolder, Language::English), L"Add to \"myfolder.zip\"", L"Title EN: add to zip");
        CheckEq(GetTitle(CommandId::HashGroup, singleArchive, Language::English), L"CRC SHA", L"Title EN: hash group");

        CheckEq(GetTitle(CommandId::OpenArchive, singleArchive, Language::Chinese), L"打开压缩包", L"Title ZH: open archive");
        CheckEq(GetTitle(CommandId::ExtractHere, singleArchive, Language::Chinese), L"解压到当前文件夹", L"Title ZH: extract here");
        CheckEq(GetTitle(CommandId::ExtractToFolder, singleArchive, Language::Chinese), L"解压到 \"sample\\\"", L"Title ZH: extract to folder");
        CheckEq(GetTitle(CommandId::TestArchive, singleArchive, Language::Chinese), L"测试压缩包", L"Title ZH: test archive");
        CheckEq(GetTitle(CommandId::Compress7z, singleArchive, Language::Chinese), L"添加到 \"sample.7z\"", L"Title ZH: add to 7z");
        CheckEq(GetTitle(CommandId::CompressZip, singleArchive, Language::Chinese), L"添加到 \"sample.zip\"", L"Title ZH: add to zip");

        Check(HasSubCommands(CommandId::Root) && HasSubCommands(CommandId::HashGroup) && !HasSubCommands(CommandId::OpenArchive), L"CommandTable: subcommand flags");
        Check(IsSeparator(CommandId::Separator1) && !IsSeparator(CommandId::Compress7z), L"CommandTable: separator flags");
        Check(GetSubCommands(CommandId::Root).size() == 9 && GetSubCommands(CommandId::HashGroup).size() == 6, L"CommandTable: subcommand lists");

        // ---- invocations ----
        auto spaced = MakeSelection({ Item(L"C:\\My Files\\a b.zip") });
        auto inv = BuildInvocations(CommandId::OpenArchive, spaced);
        Check(inv.size() == 1 && inv[0].executable == L"7zFM.exe" && inv[0].arguments == L"--open \"C:\\My Files\\a b.zip\"", L"Invocations: open archive");

        inv = BuildInvocations(CommandId::ExtractHere, spaced);
        Check(inv.size() == 1 && inv[0].executable == L"7zG.exe" && inv[0].arguments == L"x \"C:\\My Files\\a b.zip\" -o\"C:\\My Files\"", L"Invocations: extract here with spaces");

        inv = BuildInvocations(CommandId::ExtractToFolder, spaced);
        Check(inv.size() == 1 && inv[0].arguments == L"x \"C:\\My Files\\a b.zip\" -o\"C:\\My Files\\a b\"", L"Invocations: extract to folder");

        inv = BuildInvocations(CommandId::ExtractHere, multiArchives);
        Check(inv.size() == 2 && inv[0].arguments == L"x C:\\a\\one.zip -oC:\\a" && inv[1].arguments == L"x C:\\b\\two.7z -oC:\\b", L"Invocations: batch extract here");
        inv = BuildInvocations(CommandId::TestArchive, multiArchives);
        Check(inv.size() == 2 && inv[0].arguments == L"t C:\\a\\one.zip" && inv[1].arguments == L"t C:\\b\\two.7z", L"Invocations: batch test");

        inv = BuildInvocations(CommandId::Compress7z, multiSameDir);
        Check(inv.size() == 1 && inv[0].executable == L"7zG.exe" && inv[0].arguments == L"a -t7z C:\\data\\data.7z C:\\data\\a.txt C:\\data\\dir", L"Invocations: compress 7z multi selection");
        inv = BuildInvocations(CommandId::CompressZip, singleFolder);
        Check(inv.size() == 1 && inv[0].arguments == L"a -tzip C:\\data\\myfolder.zip C:\\data\\myfolder", L"Invocations: compress zip folder");

        inv = BuildInvocations(CommandId::HashSHA256, multiSameDir);
        Check(inv.size() == 1 && inv[0].executable == L"7zG.exe" && inv[0].arguments == L"h -scrcSHA256 C:\\data\\a.txt C:\\data\\dir", L"Invocations: hash SHA256");
        inv = BuildInvocations(CommandId::HashBLAKE2sp, singleArchive);
        Check(inv.size() == 1 && inv[0].arguments == L"h -scrcBLAKE2sp C:\\data\\sample.zip", L"Invocations: hash BLAKE2sp");
        inv = BuildInvocations(CommandId::HashAll, singleFolder);
        Check(inv.size() == 1 && inv[0].arguments == L"h -scrc* C:\\data\\myfolder", L"Invocations: hash all");

        Check(BuildInvocations(CommandId::OpenArchive, singleFolder).empty(), L"Invocations: hidden command produces no launch");
        Check(BuildInvocations(CommandId::Root, singleArchive).empty() && BuildInvocations(CommandId::HashGroup, singleArchive).empty(), L"Invocations: group commands produce no launch");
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
        Check(SatisfiesStringContract(rootTitle) && rootTitle.text == L"7-Zip", L"ShellExt COM: root title string contract");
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
        auto children = EnumerateCommands(root.Get());
        Check(children.size() == 9, L"ShellExt COM: root enumerates 9 subcommands");
        if (children.size() != 9)
        {
            return;
        }
        // Order: Open, ExtractHere, ExtractTo, Test, Sep1, Compress7z, CompressZip, Sep2, HashGroup
        Check(FlagsOf(children[0].Get()) == ECF_DEFAULT, L"ShellExt COM: leaf flag");
        Check(FlagsOf(children[4].Get()) == ECF_ISSEPARATOR && FlagsOf(children[7].Get()) == ECF_ISSEPARATOR, L"ShellExt COM: separators flagged");
        Check(TitleOf(children[4].Get(), &archiveArray).empty(), L"ShellExt COM: separator has no title");
        Check(FlagsOf(children[8].Get()) == ECF_HASSUBCOMMANDS, L"ShellExt COM: hash group flagged as submenu");

        // Separators must still satisfy the string contract (S_OK + non-null string).
        // Windows.UI.FileExplorer.dll (Win11 context menu host) calls wcslen on the
        // returned string whenever hr >= 0, so S_FALSE + nullptr crashes Explorer.
        for (int separatorIndex : { 4, 7 })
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
        for (int leafIndex : { 0, 5, 8 })
        {
            LPWSTR leafIconValue = nullptr;
            const HRESULT leafIconHr = children[static_cast<size_t>(leafIndex)]->GetIcon(&archiveArray, &leafIconValue);
            const StringCallResult leafIcon = TakeStringResult(leafIconHr, leafIconValue);
            Check(SatisfiesStringContract(leafIcon) &&
                (leafIcon.text.empty() || leafIcon.text.find(L"7zip.ico") != std::wstring::npos),
                L"ShellExt COM: command GetIcon is S_OK with an allocated string");
        }

        // Single archive selection (English titles depend on OS UI language; accept either language).
        Check(StateOf(children[0].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: open enabled for archive");
        Check(StateOf(children[1].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: extract here enabled for archive");
        Check(StateOf(children[2].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: extract to folder enabled for single archive");
        Check(StateOf(children[3].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: test enabled for archive");
        Check(StateOf(children[5].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: compress 7z enabled for archive");
        Check(StateOf(children[6].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: compress zip enabled for archive");
        Check(StateOf(children[8].Get(), &archiveArray) == ECS_ENABLED, L"ShellExt COM: hash group enabled for archive");

        const std::wstring extractToTitle = TitleOf(children[2].Get(), &archiveArray);
        Check(extractToTitle.find(L"sample\\\"") != std::wstring::npos, L"ShellExt COM: extract-to title contains archive folder name");
        const std::wstring compress7zTitle = TitleOf(children[5].Get(), &archiveArray);
        Check(compress7zTitle.find(L"\"sample.7z\"") != std::wstring::npos, L"ShellExt COM: compress title contains sample.7z");

        // Folder selection: extract/open/test hidden, compress enabled.
        Check(StateOf(children[0].Get(), &folderArray) == ECS_HIDDEN, L"ShellExt COM: open hidden for folder");
        Check(StateOf(children[1].Get(), &folderArray) == ECS_HIDDEN, L"ShellExt COM: extract here hidden for folder");
        Check(StateOf(children[2].Get(), &folderArray) == ECS_HIDDEN, L"ShellExt COM: extract to folder hidden for folder");
        Check(StateOf(children[3].Get(), &folderArray) == ECS_HIDDEN, L"ShellExt COM: test hidden for folder");
        Check(StateOf(children[5].Get(), &folderArray) == ECS_ENABLED, L"ShellExt COM: compress 7z enabled for folder");
        const std::wstring folderTitle = TitleOf(children[5].Get(), &folderArray);
        Check(folderTitle.find(L"\"myfolder.7z\"") != std::wstring::npos, L"ShellExt COM: compress title contains myfolder.7z");

        // Regular file: only compress/hash available.
        Check(StateOf(children[0].Get(), &fileArray) == ECS_HIDDEN && StateOf(children[1].Get(), &fileArray) == ECS_HIDDEN, L"ShellExt COM: archive actions hidden for regular file");
        Check(StateOf(children[5].Get(), &fileArray) == ECS_ENABLED, L"ShellExt COM: compress enabled for regular file");

        // Multiple archives: batch extract/test.
        Check(StateOf(children[1].Get(), &twoArchiveArray) == ECS_ENABLED && StateOf(children[3].Get(), &twoArchiveArray) == ECS_ENABLED, L"ShellExt COM: batch extract/test enabled for multiple archives");
        Check(StateOf(children[2].Get(), &twoArchiveArray) == ECS_HIDDEN, L"ShellExt COM: extract-to-folder hidden for multiple archives");

        // ---- hash submenu ----
        auto hashChildren = EnumerateCommands(children[8].Get());
        Check(hashChildren.size() == 6, L"ShellExt COM: hash group enumerates 6 subcommands");
        if (hashChildren.size() == 6)
        {
            Check(TitleOf(hashChildren[0].Get(), &fileArray) == L"CRC-32", L"ShellExt COM: hash child 0 title");
            Check(TitleOf(hashChildren[1].Get(), &fileArray) == L"CRC-64", L"ShellExt COM: hash child 1 title");
            Check(TitleOf(hashChildren[2].Get(), &fileArray) == L"SHA-1", L"ShellExt COM: hash child 2 title");
            Check(TitleOf(hashChildren[3].Get(), &fileArray) == L"SHA-256", L"ShellExt COM: hash child 3 title");
            Check(TitleOf(hashChildren[4].Get(), &fileArray) == L"BLAKE2sp", L"ShellExt COM: hash child 4 title");
            Check(TitleOf(hashChildren[5].Get(), &fileArray) == L"*", L"ShellExt COM: hash child 5 title");
            Check(StateOf(hashChildren[3].Get(), &fileArray) == ECS_ENABLED, L"ShellExt COM: hash child enabled");
        }
        ComPtr<IEnumExplorerCommand> hashEnum;
        Check(hashChildren[0]->EnumSubCommands(hashEnum.GetAddressOf()) == E_NOTIMPL && !hashEnum, L"ShellExt COM: leaf EnumSubCommands returns E_NOTIMPL");

        // ---- canonical names ----
        GUID childGuid = GUID_NULL;
        GUID childGuid2 = GUID_NULL;
        GUID hashGuid = GUID_NULL;
        children[5]->GetCanonicalName(&childGuid);
        children[5]->GetCanonicalName(&childGuid2);
        children[8]->GetCanonicalName(&hashGuid);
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
                GUID secondCanonical = GUID_NULL;
                children[2]->GetCanonicalName(&secondCanonical);
                third->GetCanonicalName(&thirdCanonical);
                Check(IsEqualGUID(thirdCanonical, secondCanonical), L"ShellExt COM: skipped to third command (ExtractToFolder)");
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
                    GUID extractHereGuid = GUID_NULL;
                    children[1]->GetCanonicalName(&extractHereGuid);
                    clonedFirst->GetCanonicalName(&clonedGuid);
                    Check(clonedFetched == 1 && IsEqualGUID(clonedGuid, extractHereGuid), L"ShellExt COM: clone preserves position");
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
            Check(exhaustedHr == S_FALSE && exhaustedFetched == 9, L"ShellExt COM: Next returns S_FALSE and fetched count at end");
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
        children.clear();
        hashChildren.clear();
        hashEnum.Reset();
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