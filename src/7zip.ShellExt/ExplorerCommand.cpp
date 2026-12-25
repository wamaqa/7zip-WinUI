// Windows 11 modern context menu for 7-Zip (IExplorerCommand / IEnumExplorerCommand).
// The command table (titles, states, command lines) lives in CommandTable.cpp;
// this file implements the COM plumbing, selection inspection and packaged-app launch.

#include <windows.h>
#include <unknwn.h>
#include <shobjidl_core.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "CommandTable.h"

using namespace Microsoft::WRL;
using namespace SevenZip::ShellExt;

namespace
{
    // Live COM object count for DllCanUnloadNow. The packaged COM surrogate
    // (dllhost.exe) calls DllCanUnloadNow while Explorer may still hold interfaces
    // to our command objects; returning S_OK too early unloads the DLL under a live
    // vtable and crashes the surrogate. Every COM object embeds a guard so the DLL
    // only reports itself unloadable once all objects have been destroyed.
    std::atomic<long> g_liveObjectCount{ 0 };

    class LiveObjectGuard
    {
    public:
        LiveObjectGuard()
        {
            g_liveObjectCount.fetch_add(1, std::memory_order_relaxed);
        }

        LiveObjectGuard(const LiveObjectGuard&) = delete;
        LiveObjectGuard& operator=(const LiveObjectGuard&) = delete;

        ~LiveObjectGuard()
        {
            g_liveObjectCount.fetch_sub(1, std::memory_order_release);
        }
    };
}

// {8A2C9F5B-1E6D-4B3F-9C2D-7A4B6C8D9E01}
static constexpr GUID CLSID_SevenZipShellExt =
{ 0x8a2c9f5b, 0x1e6d, 0x4b3f, { 0x9c, 0x2d, 0x7a, 0x4b, 0x6c, 0x8d, 0x9e, 0x01 } };

namespace
{
    std::wstring GetThisModulePath()
    {
        HMODULE module = nullptr;
        if (!::GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&GetThisModulePath),
                &module) || module == nullptr)
        {
            return {};
        }
        std::vector<wchar_t> buffer(32768);
        const DWORD length = ::GetModuleFileNameW(module, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0 || length >= buffer.size())
        {
            return {};
        }
        return std::wstring(buffer.data(), length);
    }

    std::wstring GetModuleDirectory()
    {
        const std::wstring modulePath = GetThisModulePath();
        if (modulePath.empty())
        {
            return {};
        }
        const size_t slash = modulePath.find_last_of(L"\\/");
        return slash == std::wstring::npos ? std::wstring{} : modulePath.substr(0, slash);
    }

    std::wstring GetFullPathString(const std::wstring& path)
    {
        if (path.empty())
        {
            return {};
        }
        std::vector<wchar_t> buffer(32768);
        const DWORD length = ::GetFullPathNameW(path.c_str(), static_cast<DWORD>(buffer.size()), buffer.data(), nullptr);
        if (length > 0 && length < buffer.size())
        {
            return std::wstring(buffer.data(), length);
        }
        return path;
    }

    std::wstring GetIconPath()
    {
        // The DLL path never changes for the lifetime of the process, so resolve the
        // icon once instead of hitting the file system on every GetIcon call.
        static const std::wstring resolved = []()
        {
            const std::wstring directory = GetModuleDirectory();
            if (directory.empty())
            {
                return std::wstring{};
            }
            const std::wstring candidates[] = {
                directory + L"\\..\\Assets\\7zip.ico",
                directory + L"\\Assets\\7zip.ico",
            };
            for (const auto& candidate : candidates)
            {
                const std::wstring full = GetFullPathString(candidate);
                if (::GetFileAttributesW(full.c_str()) != INVALID_FILE_ATTRIBUTES)
                {
                    return full;
                }
            }
            return std::wstring{};
        }();
        return resolved;
    }

    std::wstring ParentDirectoryOf(const std::wstring& path)
    {
        const size_t slash = path.find_last_of(L"\\/");
        return slash == std::wstring::npos ? std::wstring{} : path.substr(0, slash);
    }

    // 7zipShellExt.dll lives in <package>\FM, 7zFM.exe beside it, 7zG.exe in <package>\Gui.
    std::wstring ResolveExecutable(const std::wstring& exeName)
    {
        const std::wstring directory = GetModuleDirectory();
        if (directory.empty())
        {
            return {};
        }
        std::wstring candidate;
        if (exeName == L"7zFM.exe")
        {
            candidate = directory + L"\\" + exeName;
        }
        else
        {
            candidate = directory + L"\\..\\Gui\\" + exeName;
        }
        const std::wstring full = GetFullPathString(candidate);
        if (::GetFileAttributesW(full.c_str()) != INVALID_FILE_ATTRIBUTES)
        {
            return full;
        }
        return {};
    }

    // Launch 7zG/7zFM and return the process handle (when available) so the caller can
    // wait for the process before deleting a temporary item-list file.
    HANDLE ShellExecuteFile(const std::wstring& file, const std::wstring& arguments, const std::wstring& directory)
    {
        if (file.empty())
        {
            return nullptr;
        }
        SHELLEXECUTEINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC | SEE_MASK_NOCLOSEPROCESS;
        info.lpVerb = L"open";
        info.lpFile = file.c_str();
        info.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
        info.lpDirectory = directory.empty() ? nullptr : directory.c_str();
        info.nShow = SW_SHOWNORMAL;
        if (!::ShellExecuteExW(&info))
        {
            return nullptr;
        }
        return info.hProcess;
    }

    HANDLE LaunchInvocation(const Invocation& invocation)
    {
        const std::wstring exe = ResolveExecutable(invocation.executable);
        if (!exe.empty())
        {
            // Run 7zG/7zFM from its own folder so self-contained Windows App SDK runtime files resolve.
            if (HANDLE process = ShellExecuteFile(exe, invocation.arguments, ParentDirectoryOf(exe)))
            {
                return process;
            }
        }
        // Fallback: AppExecutionAlias declared in the package manifest (7zG.exe / 7zFM.exe on PATH).
        return ShellExecuteFile(invocation.executable, invocation.arguments, {});
    }

    bool SupportsItemListFile(CommandId id)
    {
        switch (id)
        {
        case CommandId::AddToArchive:
        case CommandId::Compress7z:
        case CommandId::CompressZip:
        case CommandId::HashCRC32:
        case CommandId::HashCRC64:
        case CommandId::HashXXH64:
        case CommandId::HashMD5:
        case CommandId::HashSHA1:
        case CommandId::HashSHA256:
        case CommandId::HashSHA384:
        case CommandId::HashSHA512:
        case CommandId::HashSHA3_256:
        case CommandId::HashBLAKE2sp:
        case CommandId::HashAll:
        case CommandId::HashGenerateSHA256:
            return true;
        default:
            return false;
        }
    }

    // Writes the selected paths as a UTF-16LE list file (BOM included) for "-i@<file>".
    // Keeps the command line far below the 32767-character CreateProcess limit for large
    // selections. Returns an empty string when the file cannot be created.
    std::wstring WriteItemListFile(const SelectionInfo& selection)
    {
        wchar_t tempDir[MAX_PATH + 1]{};
        const DWORD tempLength = ::GetTempPathW(ARRAYSIZE(tempDir), tempDir);
        if (tempLength == 0 || tempLength >= ARRAYSIZE(tempDir))
        {
            return {};
        }
        static std::atomic<unsigned> s_counter{ 0 };
        const unsigned counter = s_counter.fetch_add(1, std::memory_order_relaxed);
        const std::wstring path = std::wstring(tempDir, tempLength) + L"7zipShellExt_" + std::to_wstring(::GetCurrentProcessId())
            + L"_" + std::to_wstring(counter) + L".lst";

        HANDLE file = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            return {};
        }
        std::string bytes;
        bytes.push_back('\xFF');
        bytes.push_back('\xFE');
        for (const auto& item : selection.items)
        {
            for (wchar_t c : item.path)
            {
                bytes.push_back(static_cast<char>(c & 0xFF));
                bytes.push_back(static_cast<char>((c >> 8) & 0xFF));
            }
            bytes.push_back('\r');
            bytes.push_back(0);
            bytes.push_back('\n');
            bytes.push_back(0);
        }
        DWORD written = 0;
        const BOOL ok = ::WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
        ::CloseHandle(file);
        if (!ok || written != bytes.size())
        {
            ::DeleteFileW(path.c_str());
            return {};
        }
        return path;
    }

    SelectionInfo LoadSelection(IShellItemArray* array)
    {
        SelectionInfo selection;
        if (array == nullptr)
        {
            return selection;
        }
        DWORD count = 0;
        if (FAILED(array->GetCount(&count)))
        {
            return selection;
        }
        for (DWORD i = 0; i < count; ++i)
        {
            ComPtr<IShellItem> item;
            if (FAILED(array->GetItemAt(i, &item)) || !item)
            {
                MenuItemInfo info;
                info.isFilesystem = false;
                selection.items.push_back(std::move(info));
                continue;
            }

            MenuItemInfo info;
            PWSTR name = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &name)) && name != nullptr)
            {
                info.path = name;
                ::CoTaskMemFree(name);
            }
            else
            {
                info.isFilesystem = false;
            }

            SFGAOF attributes = 0;
            const HRESULT attrResult = item->GetAttributes(SFGAO_FOLDER | SFGAO_FILESYSTEM, &attributes);
            if (SUCCEEDED(attrResult))
            {
                info.isDirectory = (attributes & SFGAO_FOLDER) != 0;
                // The shell marks browsable archive files such as .zip as SFGAO_FOLDER as
                // well (they open like compressed folders). Only a real directory on disk
                // counts as a folder for the menu rules; keep SFGAO_FOLDER for virtual items.
                if (!info.path.empty())
                {
                    const DWORD fileAttributes = ::GetFileAttributesW(info.path.c_str());
                    if (fileAttributes != INVALID_FILE_ATTRIBUTES)
                    {
                        info.isDirectory = (fileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    }
                }
                if ((attributes & SFGAO_FILESYSTEM) == 0 && info.path.empty())
                {
                    info.isFilesystem = false;
                }
            }
            // Drive roots (e.g. "C:\\") are not offered to compress/hash.
            if (info.path.size() >= 2 && info.path[1] == L':')
            {
                const std::wstring trimmed = (info.path.back() == L'\\') ? info.path.substr(0, info.path.size() - 1) : info.path;
                if (trimmed.size() == 2)
                {
                    info.isDrive = true;
                }
            }
            selection.items.push_back(std::move(info));
        }
        return selection;
    }

    // Explorer asks each command (root, leaves, hash children) for its title/state/icon
    // and passes the same shell item array every time. Inspecting the shell items
    // crosses the process boundary back into Explorer, so remember the last selection
    // instead of re-querying every item 20+ times while a submenu is being built.
    class SelectionCache
    {
    public:
        SelectionInfo Get(IShellItemArray* array)
        {
            if (array == nullptr)
            {
                return {};
            }
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (m_array.Get() == array)
                {
                    return m_selection;
                }
            }

            // Query outside the lock: the callback into the shell must not be able to
            // block other COM calls that need to update the cache.
            SelectionInfo selection = LoadSelection(array);
            ComPtr<IShellItemArray> keep = array;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_array = std::move(keep);
                m_selection = selection;
            }
            return selection;
        }

    private:
        std::mutex m_mutex;
        ComPtr<IShellItemArray> m_array;
        SelectionInfo m_selection;
    };

    SelectionCache& GetSelectionCache()
    {
        // Intentionally leaked: a static destructor would release a cached shell
        // interface pointer during DLL_PROCESS_DETACH, after the host has already
        // torn down COM and CRT state.
        static SelectionCache* cache = new SelectionCache();
        return *cache;
    }

    HRESULT CopyString(const std::wstring& value, LPWSTR* out)
    {
        if (out == nullptr)
        {
            return E_POINTER;
        }
        *out = nullptr;
        // The Windows 11 File Explorer context menu host treats every non-negative
        // HRESULT (including S_FALSE) as success and immediately passes the returned
        // string to a wcslen-based helper. Never pair S_OK/S_FALSE with a null string:
        // allocate an empty string instead.
        return ::SHStrDupW(value.c_str(), out);
    }

    EXPCMDSTATE ToExplorerState(CommandState state)
    {
        switch (state)
        {
        case CommandState::Enabled: return ECS_ENABLED;
        case CommandState::Disabled: return ECS_DISABLED;
        case CommandState::Hidden:
        default: return ECS_HIDDEN;
        }
    }

    GUID CanonicalGuid(CommandId id)
    {
        if (id == CommandId::Root)
        {
            return CLSID_SevenZipShellExt;
        }
        GUID guid = CLSID_SevenZipShellExt;
        guid.Data4[6] = 0x5E;
        guid.Data4[7] = static_cast<unsigned char>(static_cast<int>(id));
        return guid;
    }
}

class ExplorerCommand final
    : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IExplorerCommand>
{
public:
    explicit ExplorerCommand(CommandId id)
        : m_id(id)
    {
    }

    HRESULT __stdcall GetTitle(IShellItemArray* psiItemArray, LPWSTR* ppszName) override
    {
        try
        {
            if (ppszName == nullptr)
            {
                return E_POINTER;
            }
            *ppszName = nullptr;
            if (IsSeparator(m_id))
            {
                // Separators are rendered from ECF_ISSEPARATOR; still return S_OK with
                // an allocated string (see CopyString).
                return CopyString(L"", ppszName);
            }
            const SelectionInfo selection = GetSelectionCache().Get(psiItemArray);
            return CopyString(SevenZip::ShellExt::GetTitle(m_id, selection, GetUserLanguage()), ppszName);
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    HRESULT __stdcall GetIcon(IShellItemArray* /*psiItemArray*/, LPWSTR* ppszIcon) override
    {
        try
        {
            if (ppszIcon == nullptr)
            {
                return E_POINTER;
            }
            *ppszIcon = nullptr;
            if (IsSeparator(m_id))
            {
                return CopyString(L"", ppszIcon);
            }
            return CopyString(GetIconPath(), ppszIcon);
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    HRESULT __stdcall GetToolTip(IShellItemArray* psiItemArray, LPWSTR* ppszInfotip) override
    {
        try
        {
            if (ppszInfotip == nullptr)
            {
                return E_POINTER;
            }
            *ppszInfotip = nullptr;
            if (IsSeparator(m_id))
            {
                return CopyString(L"", ppszInfotip);
            }
            const SelectionInfo selection = GetSelectionCache().Get(psiItemArray);
            return CopyString(SevenZip::ShellExt::GetToolTip(m_id, selection, GetUserLanguage()), ppszInfotip);
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    HRESULT __stdcall GetCanonicalName(GUID* pguidCommandName) override
    {
        if (pguidCommandName == nullptr)
        {
            return E_POINTER;
        }
        *pguidCommandName = CanonicalGuid(m_id);
        return S_OK;
    }

    HRESULT __stdcall GetState(IShellItemArray* psiItemArray, BOOL /*fOkToBeSlow*/, EXPCMDSTATE* pCmdState) override
    {
        try
        {
            if (pCmdState == nullptr)
            {
                return E_POINTER;
            }
            if (IsSeparator(m_id))
            {
                *pCmdState = ECS_ENABLED;
                return S_OK;
            }
            const SelectionInfo selection = GetSelectionCache().Get(psiItemArray);
            *pCmdState = ToExplorerState(SevenZip::ShellExt::GetState(m_id, selection));
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    HRESULT __stdcall Invoke(IShellItemArray* psiItemArray, IBindCtx* /*pbc*/) override
    {
        try
        {
            if (psiItemArray == nullptr)
            {
                return E_INVALIDARG;
            }
            const SelectionInfo selection = GetSelectionCache().Get(psiItemArray);
            std::vector<Invocation> invocations = BuildInvocations(m_id, selection);
            if (invocations.empty())
            {
                return E_FAIL;
            }

            // Large selections are passed via a list file (-i@) instead of the command line.
            std::wstring listFile;
            if (SupportsItemListFile(m_id) && selection.items.size() > 1)
            {
                size_t totalCharacters = 0;
                for (const auto& item : selection.items)
                {
                    totalCharacters += item.path.size() + 3;
                }
                if (totalCharacters > 8000)
                {
                    listFile = WriteItemListFile(selection);
                    if (!listFile.empty())
                    {
                        std::vector<Invocation> withList = BuildInvocations(m_id, selection, listFile);
                        if (!withList.empty())
                        {
                            invocations = std::move(withList);
                        }
                        else
                        {
                            ::DeleteFileW(listFile.c_str());
                            listFile.clear();
                        }
                    }
                }
            }

            // Do not call ShellExecuteExW on the COM call thread: Explorer is waiting
            // for Invoke to return, and launching through the shell can call back into
            // the shell UI (a classic context-menu deadlock/hang). Hand the launch to a
            // detached worker and return immediately. The worker keeps a COM reference
            // to this object so the DLL stays loaded until the launch completes.
            ComPtr<ExplorerCommand> self;
            self.Attach(this);
            self->AddRef();
            std::thread([self = std::move(self), invocations = std::move(invocations), listFile = std::move(listFile)]() mutable
            {
                const HRESULT initResult = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                std::vector<HANDLE> processes;
                for (const auto& invocation : invocations)
                {
                    if (HANDLE process = LaunchInvocation(invocation))
                    {
                        processes.push_back(process);
                    }
                }
                if (!listFile.empty())
                {
                    // The launch may be asynchronous (7zG starts and reads the list file during
                    // startup); wait for the launched processes before deleting the file.
                    for (HANDLE process : processes)
                    {
                        ::WaitForSingleObject(process, 60000);
                    }
                    ::DeleteFileW(listFile.c_str());
                }
                for (HANDLE process : processes)
                {
                    ::CloseHandle(process);
                }
                if (SUCCEEDED(initResult))
                {
                    ::CoUninitialize();
                }
            }).detach();
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    HRESULT __stdcall GetFlags(EXPCMDFLAGS* pFlags) override
    {
        if (pFlags == nullptr)
        {
            return E_POINTER;
        }
        if (IsSeparator(m_id))
        {
            *pFlags = ECF_ISSEPARATOR;
        }
        else if (HasSubCommands(m_id))
        {
            *pFlags = ECF_HASSUBCOMMANDS;
        }
        else
        {
            *pFlags = ECF_DEFAULT;
        }
        return S_OK;
    }

    HRESULT __stdcall EnumSubCommands(IEnumExplorerCommand** ppEnum) override
    {
        try
        {
            if (ppEnum == nullptr)
            {
                return E_POINTER;
            }
            *ppEnum = nullptr;
            if (!HasSubCommands(m_id))
            {
                return E_NOTIMPL;
            }
            std::vector<ComPtr<ExplorerCommand>> children;
            for (CommandId childId : GetSubCommands(m_id))
            {
                ComPtr<ExplorerCommand> child = Make<ExplorerCommand>(childId);
                if (!child)
                {
                    return E_OUTOFMEMORY;
                }
                children.push_back(std::move(child));
            }
            ComPtr<ExplorerCommandEnumerator> enumerator = Make<ExplorerCommandEnumerator>(std::move(children));
            if (!enumerator)
            {
                return E_OUTOFMEMORY;
            }
            return enumerator.CopyTo(ppEnum);
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

private:
    class ExplorerCommandEnumerator final
        : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IEnumExplorerCommand>
    {
    public:
        explicit ExplorerCommandEnumerator(std::vector<ComPtr<ExplorerCommand>> children)
            : m_children(std::move(children))
        {
        }

        ExplorerCommandEnumerator(std::vector<ComPtr<ExplorerCommand>> children, size_t position)
            : m_children(std::move(children)), m_position(position)
        {
        }

        HRESULT __stdcall Next(ULONG celt, IExplorerCommand** rgelt, ULONG* pceltFetched) override
        {
            if (rgelt == nullptr && celt != 0)
            {
                return E_POINTER;
            }
            ULONG fetched = 0;
            for (ULONG i = 0; i < celt; ++i)
            {
                rgelt[i] = nullptr;
            }
            for (ULONG i = 0; i < celt && m_position < m_children.size(); ++i)
            {
                IExplorerCommand* command = m_children[m_position].Get();
                command->AddRef();
                rgelt[i] = command;
                ++m_position;
                ++fetched;
            }
            if (pceltFetched != nullptr)
            {
                *pceltFetched = fetched;
            }
            return fetched == celt ? S_OK : S_FALSE;
        }

        HRESULT __stdcall Skip(ULONG celt) override
        {
            if (celt > m_children.size() - m_position)
            {
                m_position = m_children.size();
                return S_FALSE;
            }
            m_position += celt;
            return S_OK;
        }

        HRESULT __stdcall Reset() override
        {
            m_position = 0;
            return S_OK;
        }

        HRESULT __stdcall Clone(IEnumExplorerCommand** ppenum) override
        {
            if (ppenum == nullptr)
            {
                return E_POINTER;
            }
            *ppenum = nullptr;
            ComPtr<ExplorerCommandEnumerator> clone = Make<ExplorerCommandEnumerator>(m_children, m_position);
            if (!clone)
            {
                return E_OUTOFMEMORY;
            }
            return clone.CopyTo(ppenum);
        }

    private:
        std::vector<ComPtr<ExplorerCommand>> m_children;
        size_t m_position = 0;
        LiveObjectGuard m_lifetime;
    };

    CommandId m_id;
    LiveObjectGuard m_lifetime;
};

class Factory final
    : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IClassFactory>
{
public:
    HRESULT __stdcall CreateInstance(IUnknown* outer, REFIID riid, void** ppvObject) override
    {
        if (outer != nullptr)
        {
            return CLASS_E_NOAGGREGATION;
        }
        if (ppvObject == nullptr)
        {
            return E_POINTER;
        }
        *ppvObject = nullptr;
        ComPtr<ExplorerCommand> command = Make<ExplorerCommand>(CommandId::Root);
        if (!command)
        {
            return E_OUTOFMEMORY;
        }
        return command.CopyTo(riid, ppvObject);
    }

    HRESULT __stdcall LockServer(BOOL /*lock*/) override
    {
        return S_OK;
    }

private:
    LiveObjectGuard m_lifetime;
};

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppvObject)
{
    if (ppvObject == nullptr)
    {
        return E_POINTER;
    }
    *ppvObject = nullptr;
    if (!IsEqualCLSID(rclsid, CLSID_SevenZipShellExt))
    {
        return CLASS_E_CLASSNOTAVAILABLE;
    }
    ComPtr<Factory> factory = Make<Factory>();
    if (!factory)
    {
        return E_OUTOFMEMORY;
    }
    return factory.CopyTo(riid, ppvObject);
}

STDAPI DllCanUnloadNow()
{
    return g_liveObjectCount.load(std::memory_order_acquire) == 0 ? S_OK : S_FALSE;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID /*reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}