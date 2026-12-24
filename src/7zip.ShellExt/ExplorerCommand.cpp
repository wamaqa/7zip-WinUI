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
#include <string>
#include <vector>

#include "CommandTable.h"

using namespace Microsoft::WRL;
using namespace SevenZip::ShellExt;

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
        const std::wstring directory = GetModuleDirectory();
        if (directory.empty())
        {
            return {};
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
        return {};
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

    bool ShellExecuteFile(const std::wstring& file, const std::wstring& arguments, const std::wstring& directory)
    {
        if (file.empty())
        {
            return false;
        }
        SHELLEXECUTEINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
        info.lpVerb = L"open";
        info.lpFile = file.c_str();
        info.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
        info.lpDirectory = directory.empty() ? nullptr : directory.c_str();
        info.nShow = SW_SHOWNORMAL;
        return ::ShellExecuteExW(&info) != FALSE;
    }

    bool LaunchInvocation(const Invocation& invocation)
    {
        const std::wstring exe = ResolveExecutable(invocation.executable);
        if (!exe.empty())
        {
            // Run 7zG/7zFM from its own folder so self-contained Windows App SDK runtime files resolve.
            if (ShellExecuteFile(exe, invocation.arguments, ParentDirectoryOf(exe)))
            {
                return true;
            }
        }
        // Fallback: AppExecutionAlias declared in the package manifest (7zG.exe / 7zFM.exe on PATH).
        return ShellExecuteFile(invocation.executable, invocation.arguments, {});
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

    HRESULT CopyString(const std::wstring& value, LPWSTR* out)
    {
        if (out == nullptr)
        {
            return E_POINTER;
        }
        if (value.empty())
        {
            *out = nullptr;
            return S_FALSE;
        }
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
                return S_FALSE;
            }
            const SelectionInfo selection = LoadSelection(psiItemArray);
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
                return S_FALSE;
            }
            const std::wstring icon = GetIconPath();
            if (icon.empty())
            {
                return S_FALSE;
            }
            return ::SHStrDupW(icon.c_str(), ppszIcon);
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
                return S_FALSE;
            }
            const SelectionInfo selection = LoadSelection(psiItemArray);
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
            const SelectionInfo selection = LoadSelection(psiItemArray);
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
            const SelectionInfo selection = LoadSelection(psiItemArray);
            const std::vector<Invocation> invocations = BuildInvocations(m_id, selection);
            if (invocations.empty())
            {
                return E_FAIL;
            }
            bool launchedAny = false;
            for (const auto& invocation : invocations)
            {
                if (LaunchInvocation(invocation))
                {
                    launchedAny = true;
                }
            }
            return launchedAny ? S_OK : E_FAIL;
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
    };

    CommandId m_id;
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
    return S_OK;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID /*reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}