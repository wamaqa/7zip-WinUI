#include "pch.h"
#include "MainWindow.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

#include <algorithm>
#include <appmodel.h>
#include <coroutine>
#include <cwchar>

#include <shlobj.h>
#include <shlguid.h>
#include <shobjidl_core.h>
#include <shlwapi.h>
#include <shellapi.h>

#include "AppInfo.h"
#include "CompressSettings.h"
#include "CoreApi.h"
#include "FileItem.h"
#include "Formatting.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Input;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::ApplicationModel::DataTransfer;

namespace
{
    std::wstring ToStd(hstring const& value)
    {
        return std::wstring(value.c_str(), value.size());
    }

    hstring H(std::wstring const& value)
    {
        return hstring(value.c_str(), static_cast<uint32_t>(value.size()));
    }

    int CompareNoCase(std::wstring const& a, std::wstring const& b)
    {
        const int result = ::CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE);
        return result - CSTR_EQUAL;
    }

    bool StartsWithNoCase(std::wstring const& text, std::wstring const& prefix)
    {
        if (prefix.empty())
        {
            return true;
        }
        if (text.size() < prefix.size())
        {
            return false;
        }
        return ::CompareStringOrdinal(text.c_str(), static_cast<int>(prefix.size()), prefix.c_str(), static_cast<int>(prefix.size()), TRUE) == CSTR_EQUAL;
    }

    bool ContainsNoCase(const std::wstring& text, const std::wstring& value)
    {
        if (value.empty())
        {
            return true;
        }
        auto lower = [](std::wstring s)
        {
            std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            return s;
        };
        return lower(text).find(lower(value)) != std::wstring::npos;
    }

    std::wstring TrimText(const std::wstring& value)
    {
        size_t begin = 0;
        size_t end = value.size();
        while (begin < end && (value[begin] == L' ' || value[begin] == L'\t' || value[begin] == L'\r' || value[begin] == L'\n'))
        {
            ++begin;
        }
        while (end > begin && (value[end - 1] == L' ' || value[end - 1] == L'\t' || value[end - 1] == L'\r' || value[end - 1] == L'\n'))
        {
            --end;
        }
        return value.substr(begin, end - begin);
    }

    bool EqualsNoCase(const std::wstring& a, const std::wstring& b)
    {
        return CompareNoCase(a, b) == 0;
    }

    bool EndsWithNoCase(const std::wstring& text, const std::wstring& suffix)
    {
        if (suffix.empty() || text.size() < suffix.size())
        {
            return false;
        }
        return ::CompareStringOrdinal(text.c_str() + (text.size() - suffix.size()), static_cast<int>(suffix.size()), suffix.c_str(), static_cast<int>(suffix.size()), TRUE) == CSTR_EQUAL;
    }

    bool CopyDirectoryRecursive(const std::wstring& source, const std::wstring& destination)
    {
        if (!::CreateDirectoryW(destination.c_str(), nullptr) && ::GetLastError() != ERROR_ALREADY_EXISTS)
        {
            return false;
        }
        auto listing = Core::ListDirectory(source);
        if (!listing.ok)
        {
            return false;
        }
        for (const auto& entry : listing.entries)
        {
            const std::wstring src = entry.fullPath;
            const std::wstring dst = UI::JoinPath(destination, entry.name);
            if (entry.isDir && !entry.isReparsePoint)
            {
                if (!CopyDirectoryRecursive(src, dst))
                {
                    return false;
                }
            }
            else
            {
                if (!::CopyFileW(src.c_str(), dst.c_str(), FALSE))
                {
                    return false;
                }
            }
        }
        return true;
    }

    bool DeletePathRecursive(const std::wstring& path)
    {
        const DWORD attrs = ::GetFileAttributesW(path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES)
        {
            return true;
        }
        if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            ::SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
            return ::DeleteFileW(path.c_str()) != 0;
        }
        if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) == 0)
        {
            auto listing = Core::ListDirectory(path);
            if (listing.ok)
            {
                for (const auto& entry : listing.entries)
                {
                    DeletePathRecursive(entry.fullPath);
                }
            }
        }
        ::SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_DIRECTORY);
        return ::RemoveDirectoryW(path.c_str()) != 0;
    }

    std::wstring EscapeXml(const std::wstring& value)
    {
        std::wstring out;
        out.reserve(value.size() + 16);
        for (wchar_t c : value)
        {
            switch (c)
            {
            case L'&': out += L"&amp;"; break;
            case L'<': out += L"&lt;"; break;
            case L'>': out += L"&gt;"; break;
            case L'"': out += L"&quot;"; break;
            case L'\'': out += L"&apos;"; break;
            default: out.push_back(c); break;
            }
        }
        return out;
    }

    void ShowToastNotification(const std::wstring& title, const std::wstring& body)
    {
        try
        {
            const std::wstring xml = L"<toast><visual><binding template=\"ToastGeneric\"><text>" + EscapeXml(title) + L"</text><text>" + EscapeXml(body) + L"</text></binding></visual></toast>";
            winrt::Windows::Data::Xml::Dom::XmlDocument document;
            document.LoadXml(H(xml));
            winrt::Windows::UI::Notifications::ToastNotification toast(document);
            winrt::Windows::UI::Notifications::ToastNotificationManager::CreateToastNotifier().Show(toast);
        }
        catch (...)
        {
        }
    }

    bool HasPackageIdentity()
    {
        UINT32 length = 0;
        return ::GetCurrentPackageFullName(&length, nullptr) != APPMODEL_ERROR_NO_PACKAGE;
    }

    std::wstring ResolveSettingsFilePath()
    {
        std::wstring directory;
        // ApplicationData::Current() throws winrt::hresult_error when the process is
        // unpackaged; check package identity first so startup does not raise a
        // first-chance exception in the debugger.
        if (HasPackageIdentity())
        {
            try
            {
                const auto localFolder = winrt::Windows::Storage::ApplicationData::Current().LocalFolder();
                if (localFolder)
                {
                    directory = ToStd(localFolder.Path());
                }
            }
            catch (...)
            {
            }
        }
        if (directory.empty())
        {
            directory = UI::GetFallbackSettingsDirectory();
        }
        if (directory.empty())
        {
            return {};
        }
        return UI::JoinPath(directory, L"settings.json");
    }

    bool ConfirmMessage(const std::wstring& text, const std::wstring& caption)
    {
        return ::MessageBoxW(nullptr, text.c_str(), caption.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
    }

    // Awaitable that resumes a C++/WinRT coroutine on the given UI dispatcher queue.
#if defined(__cpp_lib_coroutine)
    using CoroHandle = std::coroutine_handle<>;
#else
    using CoroHandle = std::experimental::coroutine_handle<>;
#endif

    template <typename TQueue>
    struct ResumeOnQueue
    {
        TQueue queue;

        bool await_ready() const noexcept { return false; }
        void await_suspend(CoroHandle handle) const
        {
            queue.TryEnqueue([handle]() { handle(); });
        }
        void await_resume() const noexcept {}
    };

    std::wstring MakeFullPath(std::wstring path)
    {
        path = UI::NormalizeSeparators(UI::TrimTrailingSeparators(path));
        if (path.empty())
        {
            return path;
        }
        wchar_t buffer[32768]{};
        const DWORD length = ::GetFullPathNameW(path.c_str(), static_cast<DWORD>(std::size(buffer)), buffer, nullptr);
        if (length > 0 && length < std::size(buffer))
        {
            path.assign(buffer, length);
        }
        // Strip trailing separators except for roots like "C:\".
        while (path.size() > 1 && (path.back() == L'\\' || path.back() == L'/'))
        {
            if (path.size() == 3 && path[1] == L':')
            {
                break;
            }
            path.pop_back();
        }
        return path;
    }

    bool IsKnownArchiveExtension(const std::wstring& path)
    {
        static const wchar_t* const kExts[] = {
            L".7z", L".zip", L".rar", L".tar", L".gz", L".bz2", L".xz", L".zst",
            L".cab", L".iso", L".wim", L".arj", L".lzh", L".lha", L".tgz", L".tbz",
            L".tbz2", L".txz", L".jar", L".war", L".apk", L".xpi", L".epub",
            L".docx", L".xlsx", L".pptx", L".odt", L".ods", L".odp", L".001", L".img",
            L".dmg", L".cpio", L".rpm", L".deb", L".lzma", L".z", L".lz4", L".br"
        };
        const std::wstring ext = UI::GetExtensionLower(path);
        for (const wchar_t* known : kExts)
        {
            if (ext == known)
            {
                return true;
            }
        }
        return false;
    }

    // 7-Zip's kExtractExcludeExtensions heuristic: a file is an archive candidate unless
    // its extension is a known document/media/source type. Mirrors CommandTable.cpp.
    bool IsArchiveCandidatePath(const std::wstring& path)
    {
        static const wchar_t* const kExcluded[] = {
            L"3gp", L"aac", L"ans", L"ape", L"asc", L"asm", L"asp", L"aspx", L"avi", L"awk",
            L"bas", L"bat", L"bmp",
            L"c", L"cs", L"cls", L"clw", L"cmd", L"cpp", L"csproj", L"css", L"ctl", L"cxx",
            L"def", L"dep", L"dlg", L"dsp", L"dsw",
            L"eps",
            L"f", L"f77", L"f90", L"f95", L"fla", L"flac", L"frm",
            L"gif",
            L"h", L"hpp", L"hta", L"htm", L"html", L"hxx",
            L"ico", L"idl", L"inc", L"ini", L"inl",
            L"java", L"jpeg", L"jpg", L"js",
            L"la", L"lnk", L"log",
            L"mak", L"manifest", L"wmv", L"mov", L"mp3", L"mp4", L"mpe", L"mpeg", L"mpg", L"m4a",
            L"ofr", L"ogg",
            L"pac", L"pas", L"pdf", L"php", L"php3", L"php4", L"php5", L"phptml", L"pl", L"pm", L"png", L"ps", L"py", L"pyo",
            L"ra", L"rb", L"rc", L"reg", L"rka", L"rm", L"rtf",
            L"sed", L"sh", L"shn", L"shtml", L"sln", L"sql", L"srt", L"swa",
            L"tcl", L"tex", L"tiff", L"tta", L"txt",
            L"vb", L"vcproj", L"vbs",
            L"mkv", L"wav", L"webm", L"wma", L"wv",
            L"xml", L"xsd", L"xsl", L"xslt",
        };
        const std::wstring leaf = UI::GetLeafName(path);
        const size_t dot = leaf.find_last_of(L'.');
        if (dot == std::wstring::npos || dot == 0)
        {
            return true;
        }
        const std::wstring ext = UI::GetExtensionLower(leaf);
        if (ext.size() <= 1 || ext.size() > 33)
        {
            return true;
        }
        const std::wstring bare = ext.substr(1);
        for (const wchar_t* excluded : kExcluded)
        {
            if (bare == excluded)
            {
                return false;
            }
        }
        return true;
    }

    std::wstring SanitizeName(std::wstring name)
    {
        for (wchar_t& c : name)
        {
            if (c < 0x20 || c == L'<' || c == L'>' || c == L':' || c == L'"' || c == L'/' || c == L'\\' || c == L'|' || c == L'?' || c == L'*')
            {
                c = L'_';
            }
        }
        while (!name.empty() && (name.back() == L' ' || name.back() == L'.'))
        {
            name.pop_back();
        }
        while (!name.empty() && name.front() == L' ')
        {
            name.erase(name.begin());
        }
        return name.empty() ? std::wstring(L"_") : name;
    }

    // 7-Zip's GetSubFolderNameForExtract (used by "Extract to \"<name>\\\"").
    std::wstring ComputeExtractFolderName(const std::wstring& archivePath)
    {
        const std::wstring leaf = UI::GetLeafName(archivePath);
        const size_t dotPos = leaf.find_last_of(L'.');
        if (dotPos == std::wstring::npos || dotPos == 0)
        {
            return SanitizeName(leaf) + L"~";
        }
        const std::wstring ext = UI::GetExtensionLower(leaf);
        std::wstring res = leaf.substr(0, dotPos);
        const size_t dotPos2 = res.find_last_of(L'.');
        if (dotPos2 != std::wstring::npos && dotPos2 > 0)
        {
            const std::wstring ext2 = UI::GetExtensionLower(res);
            const std::wstring ext2Bare = ext2.size() > 1 ? ext2.substr(1) : std::wstring();
            const bool arcExt = (ext2Bare == L"7z" || ext2Bare == L"bz2" || ext2Bare == L"gz" || ext2Bare == L"rar" || ext2Bare == L"zip");
            if ((ext == L".001" && arcExt)
                || (ext == L".rar" && (ext2Bare == L"part001" || ext2Bare == L"part01" || ext2Bare == L"part1")))
            {
                res.erase(dotPos2);
            }
        }
        if (res.empty())
        {
            res = leaf;
        }
        return SanitizeName(res);
    }

    // 7-Zip's CreateArchiveName with "name_2" collision suffix.
    std::wstring ComputeArchiveBaseName(const std::vector<std::wstring>& paths, bool isHash)
    {
        if (paths.empty())
        {
            return L"Archive";
        }
        std::wstring name;
        if (paths.size() == 1)
        {
            name = UI::GetLeafName(paths[0]);
            const bool isDir = ::GetFileAttributesW(paths[0].c_str()) != INVALID_FILE_ATTRIBUTES
                && (::GetFileAttributesW(paths[0].c_str()) & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (!isDir && !isHash)
            {
                const size_t firstDot = name.find(L'.');
                if (firstDot != std::wstring::npos && firstDot > 0 && name.find(L'.', firstDot + 1) == std::wstring::npos)
                {
                    name.erase(firstDot);
                }
            }
        }
        else
        {
            std::wstring dir = UI::TrimTrailingSeparators(UI::GetParentPath(paths[0]));
            if (UI::IsRootPath(dir))
            {
                if (dir.size() >= 2 && dir[1] == L':')
                {
                    name.assign(1, dir[0]);
                }
            }
            else
            {
                const std::wstring leaf = UI::GetLeafName(dir);
                if (!leaf.empty())
                {
                    name = leaf;
                }
            }
        }
        if (name.empty())
        {
            name = L"Archive";
        }
        name = SanitizeName(name);

        static const wchar_t* const kArcExts[] = { L"7z", L"zip", L"tar", L"wim" };
        static const wchar_t* const kHashExts[] = { L"sha256" };
        const wchar_t* const* exts = isHash ? kHashExts : kArcExts;
        const size_t extCount = isHash ? 1 : 4;

        bool simpleAllowed = true;
        std::vector<unsigned> ids;
        for (const auto& path : paths)
        {
            const std::wstring leaf = UI::GetLeafName(path);
            if (leaf.size() <= name.size() || !StartsWithNoCase(leaf, name))
            {
                continue;
            }
            const std::wstring remainder = leaf.substr(name.size());
            for (size_t e = 0; e < extCount; ++e)
            {
                const std::wstring ext = exts[e];
                if (remainder.size() <= ext.size() || !EndsWithNoCase(remainder, ext))
                {
                    continue;
                }
                std::wstring stem = remainder.substr(0, remainder.size() - ext.size());
                if (stem.empty() || stem.back() != L'.')
                {
                    continue;
                }
                stem.pop_back();
                if (stem.empty())
                {
                    simpleAllowed = false;
                    break;
                }
                if (stem.size() < 2 || stem[0] != L'_')
                {
                    continue;
                }
                const std::wstring digits = stem.substr(1);
                bool allDigits = true;
                for (wchar_t c : digits)
                {
                    if (c < L'0' || c > L'9')
                    {
                        allDigits = false;
                        break;
                    }
                }
                if (!allDigits)
                {
                    continue;
                }
                ids.push_back(static_cast<unsigned>(std::wcstoul(digits.c_str(), nullptr, 10)));
                break;
            }
        }
        if (!simpleAllowed)
        {
            std::sort(ids.begin(), ids.end());
            unsigned value = 2;
            for (unsigned id : ids)
            {
                if (id > value)
                {
                    break;
                }
                if (id == value)
                {
                    ++value;
                }
            }
            name += L"_" + std::to_wstring(value);
        }
        return name;
    }

    std::wstring ComputeArchiveTargetPath(const std::vector<std::wstring>& paths, const std::wstring& extension)
    {
        const std::wstring parent = paths.empty() ? std::wstring() : UI::GetParentPath(paths[0]);
        const std::wstring name = ComputeArchiveBaseName(paths, false) + extension;
        return parent.empty() ? name : UI::JoinPath(parent, name);
    }

    std::wstring ComputeHashTargetPath(const std::vector<std::wstring>& paths)
    {
        const std::wstring parent = paths.empty() ? std::wstring() : UI::GetParentPath(paths[0]);
        const std::wstring name = ComputeArchiveBaseName(paths, true) + L".sha256";
        return parent.empty() ? name : UI::JoinPath(parent, name);
    }

    using MenuItemList = winrt::Windows::Foundation::Collections::IVector<MenuFlyoutItemBase>;

    MenuFlyoutItem MakeMenuItem(const std::wstring& text, bool enabled, std::function<void()> action)
    {
        MenuFlyoutItem item;
        item.Text(H(text));
        item.IsEnabled(enabled);
        if (action)
        {
            item.Click([action = std::move(action)](winrt::Windows::Foundation::IInspectable const&, RoutedEventArgs const&)
            {
                action();
            });
        }
        return item;
    }

    void AppendMenuItem(MenuItemList const& items, const std::wstring& text, bool enabled, std::function<void()> action, bool& lastWasSeparator)
    {
        if (action)
        {
            items.Append(MakeMenuItem(text, enabled, std::move(action)));
        }
        else
        {
            MenuFlyoutItem item;
            item.Text(H(text));
            item.IsEnabled(enabled);
            items.Append(item);
        }
        lastWasSeparator = false;
    }

    void AppendMenuSeparator(MenuItemList const& items, bool& lastWasSeparator)
    {
        if (items.Size() == 0 || lastWasSeparator)
        {
            return;
        }
        items.Append(MenuFlyoutSeparator());
        lastWasSeparator = true;
    }

    bool IsAllDigitsName(const std::wstring& text)
    {
        if (text.empty())
        {
            return false;
        }
        for (wchar_t c : text)
        {
            if (c < L'0' || c > L'9')
            {
                return false;
            }
        }
        return true;
    }

    std::wstring StripAmpersands(std::wstring text)
    {
        std::wstring result;
        result.reserve(text.size());
        for (size_t i = 0; i < text.size(); ++i)
        {
            if (text[i] == L'&')
            {
                if (i + 1 < text.size() && text[i + 1] == L'&')
                {
                    result.push_back(L'&');
                    ++i;
                }
                continue;
            }
            result.push_back(text[i]);
        }
        return result;
    }

    std::wstring DefaultInitialDirectory()
    {
        wchar_t buffer[32768]{};
        DWORD length = ::GetEnvironmentVariableW(L"USERPROFILE", buffer, static_cast<DWORD>(std::size(buffer)));
        if (length > 0 && length < std::size(buffer) && Core::IsDirectory(buffer))
        {
            return buffer;
        }
        length = ::GetCurrentDirectoryW(static_cast<DWORD>(std::size(buffer)), buffer);
        if (length > 0 && length < std::size(buffer) && Core::IsDirectory(buffer))
        {
            return buffer;
        }
        return L"C:\\";
    }
}

namespace winrt::SevenZip::Fm::implementation
{
    // ------------------------------------------------------------------
    // Construction / lifecycle
    // ------------------------------------------------------------------

    MainWindow::MainWindow()
    {
        InitializeComponent();

        m_dispatcher = this->DispatcherQueue();
        Closed({ this, &MainWindow::OnClosed });

        m_settingsPath = ResolveSettingsFilePath();
        LoadSettings();
        m_uiLanguage = UI::ResolveUiLanguage(m_settings.language);
        m_sortColumn = m_settings.sortColumn;
        m_sortAscending = m_settings.sortAscending;

        InitializeTaskbar();
        ApplyBackdrop();
        ApplyTheme();
        ApplyLanguage();
        ApplyWindowSizeFromSettings();
        CenterWindowOnScreen();
        RootGrid().Loaded([this, alive = m_alive](IInspectable const&, RoutedEventArgs const&)
        {
            if (alive->load())
            {
                CenterWindowOnScreen();
            }
        });
        SetupKeyboardAccelerators();

        PopulateDrives();
        StatusText().Text(H(UI::GetUiString(UI::UiString::StatusReady, m_uiLanguage)));
        NavigateInitial();
        UpdateJumpListAsync();
    }

    void MainWindow::OnClosed(IInspectable const&, WindowEventArgs const&)
    {
        try
        {
            SaveSettings();
        }
        catch (...)
        {
        }
        m_closed = true;
        m_alive->store(false);

        // Unblock any worker waiting on a prompt and stop running extraction.
        if (m_pendingPassword)
        {
            auto request = m_pendingPassword;
            m_pendingPassword = nullptr;
            request->TryResolve(false, L"");
        }
        if (m_pendingOverwrite)
        {
            auto request = m_pendingOverwrite;
            m_pendingOverwrite = nullptr;
            request->TryResolve(Core::OverwriteAnswer::Cancel);
        }
        if (m_inputCallback)
        {
            auto callback = std::move(m_inputCallback);
            m_inputCallback = nullptr;
            callback(false, L"");
        }
        m_extract.Cancel();
        m_extract.Wait();
        m_update.Cancel();
        m_update.Wait();
    }

    void MainWindow::PopulateDrives()
    {
        m_suppressDriveEvent = true;
        DrivesCombo().Items().Clear();
        m_driveRoots.clear();

        const auto drives = Core::GetDrives();
        for (const auto& drive : drives)
        {
            m_driveRoots.push_back(drive.rootPath);
            DrivesCombo().Items().Append(winrt::box_value(H(drive.displayName)));
        }
        m_suppressDriveEvent = false;
    }

    void MainWindow::NavigateInitial()
    {
        std::wstring openPath;
        std::wstring archiveType;
        const auto args = Core::SplitCommandLine(::GetCommandLineW());
        for (size_t i = 1; i + 1 < args.size(); ++i)
        {
            if (args[i] == L"--open")
            {
                openPath = args[i + 1];
                break;
            }
        }
        // "-t<type>" (as passed by the shell extension's "Open archive as ...").
        for (size_t i = 1; i < args.size(); ++i)
        {
            if (args[i].size() > 2 && args[i][0] == L'-' && (args[i][1] == L't' || args[i][1] == L'T'))
            {
                archiveType = args[i].substr(2);
                break;
            }
            if (args[i] == L"-t" && i + 1 < args.size())
            {
                archiveType = args[i + 1];
                break;
            }
        }
        if (openPath.empty())
        {
            // File association / shell launch passes the path as a plain argument.
            for (size_t i = 1; i < args.size(); ++i)
            {
                if (!args[i].empty() && args[i][0] != L'-' && Core::PathExists(args[i]))
                {
                    openPath = args[i];
                    break;
                }
            }
        }

        const std::wstring defaultDir = DefaultInitialDirectory();
        if (openPath.empty())
        {
            NavigateLocal(defaultDir, false);
            return;
        }

        const std::wstring full = MakeFullPath(openPath);
        if (Core::IsDirectory(full))
        {
            NavigateLocal(full, false);
            return;
        }

        const std::wstring parent = UI::GetParentPath(full);
        NavigateLocal((!parent.empty() && Core::IsDirectory(parent)) ? parent : defaultDir, false);
        OpenArchiveAsync(full, L"", false, false, archiveType);
    }

    // ------------------------------------------------------------------
    // Navigation
    // ------------------------------------------------------------------

    void MainWindow::NavigateLocal(std::wstring path, bool addHistory)
    {
        path = MakeFullPath(std::move(path));
        if (path.empty())
        {
            return;
        }

        auto listing = Core::ListDirectory(path);
        if (!listing.ok)
        {
            StatusText().Text(H(L"Cannot open folder: " + listing.error));
            return;
        }

        if (addHistory && m_navStarted)
        {
            m_history.PushBack(m_location);
        }

        m_location.path = path;
        m_location.isArchive = false;
        m_location.innerPath.clear();
        m_inArchive = false;
        m_archivePath.clear();
        m_archiveType.clear();
        m_archiveListing = {};
        m_archivePassword.clear();

        m_entries.clear();
        m_entries.reserve(listing.entries.size());
        for (const auto& entry : listing.entries)
        {
            RawEntry raw;
            raw.name = entry.name;
            raw.fullPath = entry.fullPath;
            raw.isDir = entry.isDir;
            raw.isReparsePoint = entry.isReparsePoint;
            raw.hidden = (entry.attributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0;
            raw.fromArchive = false;
            raw.sizeDefined = !entry.isDir;
            raw.size = entry.size;
            raw.modifiedDefined = entry.mtime != 0;
            raw.modified = entry.mtime;
            raw.attributesDefined = true;
            raw.attributes = entry.attributes;
            m_entries.push_back(std::move(raw));
        }

        m_navStarted = true;
        RebuildView();
        SyncLocationUi();
    }

    void MainWindow::LoadArchiveInner(std::wstring innerPath)
    {
        std::wstring inner = UI::NormalizeSeparators(innerPath);
        while (!inner.empty() && (inner.front() == L'\\' || inner.front() == L'/'))
        {
            inner.erase(inner.begin());
        }
        while (!inner.empty() && (inner.back() == L'\\' || inner.back() == L'/'))
        {
            inner.pop_back();
        }

        m_location.path = m_archivePath;
        m_location.isArchive = true;
        m_location.innerPath = inner;
        m_inArchive = true;

        m_entries.clear();
        const std::wstring prefix = inner.empty() ? L"" : inner + L"\\";
        std::vector<std::wstring> seen;
        auto alreadySeen = [&seen](const std::wstring& name)
        {
            for (const auto& value : seen)
            {
                if (CompareNoCase(value, name) == 0)
                {
                    return true;
                }
            }
            seen.push_back(name);
            return false;
        };

        for (const auto& entry : m_archiveListing.entries)
        {
            const std::wstring& path = entry.path;
            if (path.empty() || !StartsWithNoCase(path, prefix))
            {
                continue;
            }
            const std::wstring rest = path.substr(prefix.size());
            if (rest.empty())
            {
                continue;
            }

            const size_t sep = rest.find(L'\\');
            if (sep == std::wstring::npos)
            {
                if (alreadySeen(rest))
                {
                    continue;
                }
                RawEntry raw;
                raw.name = rest;
                raw.fullPath = path;
                raw.isDir = entry.isDir;
                raw.fromArchive = true;
                raw.encrypted = entry.encrypted;
                raw.sizeDefined = entry.sizeDefined;
                raw.size = entry.size;
                raw.modifiedDefined = entry.mtimeDefined;
                raw.modified = entry.mtime;
                raw.attributesDefined = entry.attribDefined;
                raw.attributes = entry.attributes;
                raw.crcDefined = entry.crcDefined;
                raw.crc = entry.crc;
                raw.method = entry.method;
                m_entries.push_back(std::move(raw));
            }
            else
            {
                // Synthesize a folder for path components that have no explicit entry.
                const std::wstring first = rest.substr(0, sep);
                if (alreadySeen(first))
                {
                    continue;
                }
                RawEntry raw;
                raw.name = first;
                raw.fullPath = inner.empty() ? first : inner + L"\\" + first;
                raw.isDir = true;
                raw.fromArchive = true;
                m_entries.push_back(std::move(raw));
            }
        }

        m_navStarted = true;
        RebuildView();
        SyncLocationUi();
    }

    void MainWindow::NavigateArchiveInner(std::wstring innerPath, bool addHistory)
    {
        if (addHistory && m_navStarted)
        {
            m_history.PushBack(m_location);
        }
        LoadArchiveInner(std::move(innerPath));
    }

    fire_and_forget MainWindow::OpenArchiveAsync(std::wstring archivePath, std::wstring innerPath, bool addHistory, bool launchOnFailure, std::wstring archiveType)
    {
        auto lifetime = get_strong();
        if (m_openingArchive)
        {
            co_return;
        }
        m_openingArchive = true;

        auto alive = m_alive;
        auto dispatcher = m_dispatcher;
        auto lastPassword = std::make_shared<std::wstring>();
        StatusText().Text(L"Opening archive...");

        co_await winrt::resume_background();
        Core::PasswordCallback passwordCallback = [this, alive, lastPassword](std::wstring& outPassword, bool previousFailed) -> bool
        {
            if (!alive->load())
            {
                return false;
            }
            if (PromptPasswordBlocking(previousFailed, outPassword))
            {
                *lastPassword = outPassword;
                return true;
            }
            return false;
        };
        Core::ArchiveListing listing = Core::ListArchive(archivePath, passwordCallback, archiveType);

        co_await ResumeOnQueue<decltype(dispatcher)>{ dispatcher };
        if (!alive->load())
        {
            co_return;
        }
        m_openingArchive = false;

        if (!listing.ok)
        {
            if (listing.canceled)
            {
                StatusText().Text(L"Opening archive was canceled");
            }
            else if (launchOnFailure)
            {
                LaunchShell(archivePath);
            }
            else
            {
                ShowInfo(L"Cannot open archive", listing.error + L"\n" + archivePath);
            }
            co_return;
        }

        if (addHistory && m_navStarted)
        {
            m_history.PushBack(m_location);
        }

        m_archivePath = archivePath;
        m_archiveType = archiveType;
        m_archiveListing = std::move(listing);
        m_archivePassword = *lastPassword;
        AddRecentFileAndSave(archivePath);
        UpdateJumpListAsync();
        LoadArchiveInner(std::move(innerPath));
    }

    bool MainWindow::NavigateUp()
    {
        if (m_inArchive)
        {
            if (m_location.innerPath.empty())
            {
                const std::wstring parent = UI::GetParentPath(m_archivePath);
                if (!parent.empty() && parent != m_archivePath)
                {
                    NavigateLocal(parent, true);
                    return true;
                }
                return false;
            }
            const std::wstring parent = UI::GetParentPath(m_location.innerPath);
            NavigateArchiveInner(parent, true);
            return true;
        }

        const std::wstring parent = UI::GetParentPath(m_location.path);
        if (parent.empty() || parent == m_location.path)
        {
            return false;
        }
        NavigateLocal(parent, true);
        return true;
    }

    void MainWindow::OnBackClick(IInspectable const&, RoutedEventArgs const&)
    {
        Location target;
        if (!m_history.GoBack(m_location, target))
        {
            return;
        }
        if (target.isArchive)
        {
            if (target.path == m_archivePath && m_archiveListing.ok)
            {
                LoadArchiveInner(target.innerPath);
            }
            else
            {
                OpenArchiveAsync(target.path, target.innerPath, false, false);
            }
        }
        else
        {
            NavigateLocal(target.path, false);
        }
    }

    void MainWindow::OnForwardClick(IInspectable const&, RoutedEventArgs const&)
    {
        Location target;
        if (!m_history.GoForward(m_location, target))
        {
            return;
        }
        if (target.isArchive)
        {
            if (target.path == m_archivePath && m_archiveListing.ok)
            {
                LoadArchiveInner(target.innerPath);
            }
            else
            {
                OpenArchiveAsync(target.path, target.innerPath, false, false);
            }
        }
        else
        {
            NavigateLocal(target.path, false);
        }
    }

    void MainWindow::OnUpClick(IInspectable const&, RoutedEventArgs const&)
    {
        NavigateUp();
    }

    void MainWindow::OnRefreshClick(IInspectable const&, RoutedEventArgs const&)
    {
        if (m_inArchive)
        {
            const std::wstring archivePath = m_archivePath;
            const std::wstring inner = m_location.innerPath;
            const std::wstring archiveType = m_archiveType;
            m_archiveListing = {};
            OpenArchiveAsync(archivePath, inner, false, false, archiveType);
        }
        else
        {
            NavigateLocal(m_location.path, false);
        }
    }

    void MainWindow::OnAddressQuerySubmitted(AutoSuggestBox const&, AutoSuggestBoxQuerySubmittedEventArgs const& args)
    {
        std::wstring text = ToStd(args.QueryText());
        while (!text.empty() && (text.front() == L' ' || text.front() == L'\t'))
        {
            text.erase(text.begin());
        }
        while (!text.empty() && (text.back() == L' ' || text.back() == L'\t'))
        {
            text.pop_back();
        }
        if (text.empty())
        {
            UpdateAddress();
            return;
        }

        // Strip quotes if the user pasted a quoted path.
        if (text.size() >= 2 && text.front() == L'"' && text.back() == L'"')
        {
            text = text.substr(1, text.size() - 2);
        }

        if (Core::IsDirectory(text))
        {
            NavigateLocal(text, true);
        }
        else if (Core::PathExists(text))
        {
            OpenArchiveAsync(MakeFullPath(text), L"", true, false);
        }
        else
        {
            StatusText().Text(H(L"Path not found: " + text));
            UpdateAddress();
        }
    }

    void MainWindow::OnDriveChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (m_suppressDriveEvent)
        {
            return;
        }
        const int index = DrivesCombo().SelectedIndex();
        if (index >= 0 && static_cast<size_t>(index) < m_driveRoots.size())
        {
            NavigateLocal(m_driveRoots[static_cast<size_t>(index)], true);
        }
    }

    // ------------------------------------------------------------------
    // View building
    // ------------------------------------------------------------------

    void MainWindow::RebuildView()
    {
        std::vector<RawEntry> sorted = m_entries;
        const int column = m_sortColumn;
        const bool ascending = m_sortAscending;

        std::stable_sort(sorted.begin(), sorted.end(), [column, ascending](const RawEntry& a, const RawEntry& b)
        {
            if (a.isDir != b.isDir)
            {
                return a.isDir;
            }
            int cmp = 0;
            switch (column)
            {
            case 1: // Size
                cmp = (a.size < b.size) ? -1 : (a.size > b.size ? 1 : 0);
                break;
            case 2: // Modified
                cmp = (a.modified < b.modified) ? -1 : (a.modified > b.modified ? 1 : 0);
                break;
            case 3: // Attributes
                cmp = (a.attributes < b.attributes) ? -1 : (a.attributes > b.attributes ? 1 : 0);
                break;
            case 4: // CRC
                cmp = (a.crc < b.crc) ? -1 : (a.crc > b.crc ? 1 : 0);
                break;
            case 0:
            default:
                cmp = CompareNoCase(a.name, b.name);
                break;
            }
            if (cmp != 0)
            {
                return ascending ? (cmp < 0) : (cmp > 0);
            }
            return CompareNoCase(a.name, b.name) < 0;
        });

        auto items = winrt::single_threaded_observable_vector<winrt::SevenZip::Fm::FileItem>();
        m_visibleCount = 0;
        for (const RawEntry& raw : sorted)
        {
            if (!m_settings.showHiddenFiles && !raw.fromArchive && raw.hidden)
            {
                continue;
            }
            if (!UI::MatchesFilter(raw.name, m_filter))
            {
                continue;
            }

            winrt::SevenZip::Fm::FileItem item = winrt::make<winrt::SevenZip::Fm::implementation::FileItem>();
            auto* impl = winrt::get_self<winrt::SevenZip::Fm::implementation::FileItem>(item);
            impl->m_name = raw.name;
            impl->m_fullPath = raw.fullPath;
            impl->m_isDirectory = raw.isDir;
            impl->m_isReparsePoint = raw.isReparsePoint;
            impl->m_isEncrypted = raw.encrypted;
            impl->m_hasCrc = raw.crcDefined;
            impl->m_crc = raw.crc;
            impl->m_size = raw.size;
            impl->m_modified = raw.modified;
            impl->m_sizeText = raw.isDir ? L"" : (raw.sizeDefined ? UI::FormatByteSize(raw.size) : L"");
            impl->m_modifiedText = raw.modifiedDefined ? UI::FormatFileTimeShort(raw.modified) : L"";
            const std::uint32_t attrs = raw.attributesDefined ? raw.attributes : (raw.isDir ? FILE_ATTRIBUTE_DIRECTORY : 0u);
            impl->m_attributesText = UI::FormatAttributes(attrs, raw.isDir);
            impl->m_crcText = UI::FormatCrc32(raw.crcDefined, raw.crc);
            impl->m_methodText = raw.method;
            if (raw.isDir)
            {
                impl->m_iconGlyph = L"\uE8B7"; // Folder
            }
            else if (raw.isReparsePoint)
            {
                impl->m_iconGlyph = L"\uE71B"; // Link
            }
            else if (raw.fromArchive)
            {
                impl->m_iconGlyph = L"\uE7C3"; // Page
            }
            else
            {
                impl->m_iconGlyph = IsKnownArchiveExtension(raw.name) ? L"\uE7B8" : L"\uE7C3";
            }

            items.Append(item);
            ++m_visibleCount;
        }

        FileList().ItemsSource(items.as<IInspectable>());
        UpdateStatus();
    }

    void MainWindow::SyncLocationUi()
    {
        UpdateAddress();
        UpdateBreadcrumb();
        UpdateNavigationButtons();
        UpdateSortIndicators();

        ExtractButton().IsEnabled(m_inArchive);
        TestButton().IsEnabled(m_inArchive);
        AddButton().IsEnabled(!m_inArchive);

        // Keep the drive selector in sync with the folder on screen.
        std::wstring drivePath = m_inArchive ? m_archivePath : m_location.path;
        if (drivePath.size() >= 2 && drivePath[1] == L':')
        {
            const std::wstring root = drivePath.substr(0, 3);
            for (size_t i = 0; i < m_driveRoots.size(); ++i)
            {
                if (CompareNoCase(m_driveRoots[i], root) == 0)
                {
                    m_suppressDriveEvent = true;
                    DrivesCombo().SelectedIndex(static_cast<int32_t>(i));
                    m_suppressDriveEvent = false;
                    break;
                }
            }
        }
    }

    std::wstring MainWindow::CurrentDisplayPath() const
    {
        if (m_location.isArchive)
        {
            if (m_location.innerPath.empty())
            {
                return m_location.path;
            }
            return m_location.path + L"\\" + m_location.innerPath;
        }
        return m_location.path;
    }

    void MainWindow::UpdateAddress()
    {
        AddressBox().Text(H(CurrentDisplayPath()));
    }

    void MainWindow::UpdateBreadcrumb()
    {
        BreadcrumbPanel().Children().Clear();

        auto addCrumb = [this](const std::wstring& label, std::function<void()> action)
        {
            if (BreadcrumbPanel().Children().Size() > 0)
            {
                TextBlock sep;
                sep.Text(L"\u203A");
                sep.VerticalAlignment(VerticalAlignment::Center);
                sep.Opacity(0.6);
                BreadcrumbPanel().Children().Append(sep);
            }
            HyperlinkButton button;
            button.Content(winrt::box_value(H(label)));
            button.Click([action](IInspectable const&, RoutedEventArgs const&)
            {
                action();
            });
            BreadcrumbPanel().Children().Append(button);
        };

        if (!m_location.isArchive)
        {
            const std::wstring& path = m_location.path;
            std::wstring root;
            if (path.size() >= 2 && path[1] == L':')
            {
                root = path.substr(0, 3);
            }
            else if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\')
            {
                const size_t a = path.find(L'\\', 2);
                const size_t b = (a == std::wstring::npos) ? std::wstring::npos : path.find(L'\\', a + 1);
                root = (b == std::wstring::npos) ? path : path.substr(0, b + 1);
            }
            else
            {
                root = path;
            }

            addCrumb(root, [this, root]() { NavigateLocal(root, true); });

            std::wstring accum = root;
            if (path.size() > root.size())
            {
                for (const std::wstring& part : UI::SplitArchivePath(path.substr(root.size())))
                {
                    accum = UI::JoinPath(accum, part);
                    const std::wstring target = accum;
                    addCrumb(part, [this, target]() { NavigateLocal(target, true); });
                }
            }
        }
        else
        {
            addCrumb(UI::GetLeafName(m_archivePath), [this]() { NavigateArchiveInner(L"", true); });

            std::wstring accum;
            for (const std::wstring& part : UI::SplitArchivePath(m_location.innerPath))
            {
                accum = accum.empty() ? part : accum + L"\\" + part;
                const std::wstring target = accum;
                addCrumb(part, [this, target]() { NavigateArchiveInner(target, true); });
            }
        }
    }

    void MainWindow::UpdateNavigationButtons()
    {
        BackButton().IsEnabled(m_history.CanGoBack());
        ForwardButton().IsEnabled(m_history.CanGoForward());
        UpButton().IsEnabled(m_inArchive ? (!m_location.innerPath.empty() || UI::GetParentPath(m_archivePath) != m_archivePath)
                                         : !UI::IsRootPath(m_location.path));
    }

    void MainWindow::UpdateSortIndicators()
    {
        auto label = [this](int column, UI::UiString baseId, TextBlock const& target)
        {
            std::wstring text = UI::GetUiString(baseId, m_uiLanguage);
            if (m_sortColumn == column)
            {
                text += m_sortAscending ? L" \u25B2" : L" \u25BC";
            }
            target.Text(H(text));
        };
        label(0, UI::UiString::HeaderName, NameHeaderText());
        label(1, UI::UiString::HeaderSize, SizeHeaderText());
        label(2, UI::UiString::HeaderModified, ModifiedHeaderText());
        label(3, UI::UiString::HeaderAttributes, AttributesHeaderText());
        label(4, UI::UiString::HeaderCRC, CRCHeaderText());
    }

    void MainWindow::UpdateStatus()
    {
        std::wstring text = UI::FormatCount(m_visibleCount);
        if (m_visibleCount != m_entries.size())
        {
            text += L" of " + UI::FormatCount(m_entries.size());
        }
        text += (m_visibleCount == 1) ? L" item" : L" items";
        if (m_inArchive)
        {
            text += L" in archive";
            if (!m_archiveListing.formatName.empty())
            {
                text += L" (" + m_archiveListing.formatName + L")";
            }
        }

        const auto selected = SelectedItems();
        if (!selected.empty())
        {
            std::uint64_t selectedBytes = 0;
            for (const auto& item : selected)
            {
                if (!item.IsDirectory())
                {
                    selectedBytes += item.Size();
                }
            }
            text += L" - " + UI::FormatCount(selected.size()) + L" selected";
            if (selectedBytes > 0)
            {
                text += L", " + UI::FormatByteSize(selectedBytes);
            }
        }
        StatusText().Text(H(text));
    }

    void MainWindow::OnFilterChanged(IInspectable const&, TextChangedEventArgs const&)
    {
        m_filter = ToStd(FilterBox().Text());
        RebuildView();
    }

    void MainWindow::OnSortHeaderClick(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto button = sender.try_as<FrameworkElement>();
        if (!button)
        {
            return;
        }
        const std::wstring tag = ToStd(winrt::unbox_value_or<hstring>(button.Tag(), L"Name"));
        int column = 0;
        if (tag == L"Size") column = 1;
        else if (tag == L"Modified") column = 2;
        else if (tag == L"Attributes") column = 3;
        else if (tag == L"CRC") column = 4;

        if (m_sortColumn == column)
        {
            m_sortAscending = !m_sortAscending;
        }
        else
        {
            m_sortColumn = column;
            m_sortAscending = true;
        }
        m_settings.sortColumn = m_sortColumn;
        m_settings.sortAscending = m_sortAscending;
        UpdateSortIndicators();
        RebuildView();
    }

    void MainWindow::OnSelectionChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        UpdateStatus();
    }

    // ------------------------------------------------------------------
    // Opening items
    // ------------------------------------------------------------------

    winrt::SevenZip::Fm::FileItem MainWindow::SelectedItem()
    {
        return FileList().SelectedItem().try_as<winrt::SevenZip::Fm::FileItem>();
    }

    std::vector<winrt::SevenZip::Fm::FileItem> MainWindow::SelectedItems()
    {
        std::vector<winrt::SevenZip::Fm::FileItem> result;
        for (const auto& object : FileList().SelectedItems())
        {
            if (auto item = object.try_as<winrt::SevenZip::Fm::FileItem>())
            {
                result.push_back(item);
            }
        }
        return result;
    }

    void MainWindow::OpenItem(winrt::SevenZip::Fm::FileItem const& item)
    {
        if (!item)
        {
            return;
        }
        const std::wstring fullPath = ToStd(item.FullPath());
        if (m_inArchive)
        {
            if (item.IsDirectory())
            {
                NavigateArchiveInner(fullPath, true);
            }
            else
            {
                StatusText().Text(L"This item is inside an archive. Extract it to open it.");
            }
            return;
        }

        if (item.IsDirectory())
        {
            NavigateLocal(fullPath, true);
        }
        else
        {
            OpenArchiveAsync(fullPath, L"", true, true);
        }
    }

    void MainWindow::OnItemDoubleTapped(IInspectable const&, DoubleTappedRoutedEventArgs const&)
    {
        OpenItem(SelectedItem());
    }

    void MainWindow::OnListKeyDown(IInspectable const&, KeyRoutedEventArgs const& args)
    {
        if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
        {
            OpenItem(SelectedItem());
            args.Handled(true);
        }
    }

    void MainWindow::OnMenuOpenClick(IInspectable const&, RoutedEventArgs const&)
    {
        OpenItem(SelectedItem());
    }

    void MainWindow::LaunchShell(const std::wstring& path)
    {
        const HINSTANCE result = ::ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) <= 32)
        {
            ShowInfo(L"Cannot open file", L"Windows could not open:\n" + path);
        }
    }

    // ------------------------------------------------------------------
    // Context menu / clipboard / properties
    // ------------------------------------------------------------------

    void MainWindow::OnContextMenuOpening(IInspectable const&, IInspectable const&)
    {
        BuildContextMenu(FileMenuFlyout());
    }

    void MainWindow::OnExtractToFolderClick(IInspectable const&, RoutedEventArgs const&)
    {
        PickFolderAndExtractAsync();
    }

    void MainWindow::OnExtractHereClick(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_inArchive)
        {
            return;
        }
        const std::wstring parent = UI::GetParentPath(m_archivePath);
        StartExtraction(SelectedArchivePaths(), parent.empty() ? m_archivePath : parent, false);
    }

    void MainWindow::OnExtractToNameClick(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_inArchive)
        {
            return;
        }
        const std::wstring parent = UI::GetParentPath(m_archivePath);
        const std::wstring folder = UI::StripExtension(UI::GetLeafName(m_archivePath));
        StartExtraction(SelectedArchivePaths(), UI::JoinPath(parent, folder), false);
    }

    void MainWindow::OnTestMenuClick(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_inArchive)
        {
            return;
        }
        StartExtraction(SelectedArchivePaths(), L"", true);
    }

    void MainWindow::OnExtractClick(IInspectable const&, RoutedEventArgs const&)
    {
        PickFolderAndExtractAsync();
    }

    void MainWindow::OnTestClick(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_inArchive)
        {
            return;
        }
        StartExtraction(SelectedArchivePaths(), L"", true);
    }

    void MainWindow::OnCopyPathClick(IInspectable const&, RoutedEventArgs const&)
    {
        std::wstring path;
        if (auto item = SelectedItem())
        {
            path = ToStd(item.FullPath());
            if (m_inArchive && !path.empty())
            {
                path = m_archivePath + L"\\" + path;
            }
        }
        else
        {
            path = CurrentDisplayPath();
        }
        if (path.empty())
        {
            return;
        }
        DataPackage package;
        package.SetText(H(path));
        Clipboard::SetContent(package);
        Clipboard::Flush();
        StatusText().Text(H(L"Copied path: " + path));
    }

    void MainWindow::OnPropertiesClick(IInspectable const&, RoutedEventArgs const&)
    {
        const auto item = SelectedItem();
        if (!item)
        {
            const std::wstring text =
                L"Location: " + CurrentDisplayPath() + L"\n" +
                L"Type: " + (m_inArchive ? std::wstring(L"Archive") : std::wstring(L"Folder")) + L"\n" +
                L"Items: " + std::to_wstring(m_entries.size()) +
                (m_inArchive && !m_archiveListing.formatName.empty() ? (L"\nFormat: " + m_archiveListing.formatName) : L"");
            ShowInfo(L"Properties", text);
            return;
        }

        std::wstring text;
        text += L"Name: " + ToStd(item.Name()) + L"\n";
        text += L"Path: " + ToStd(item.FullPath()) + L"\n";
        text += L"Type: " + std::wstring(item.IsDirectory() ? L"Folder" : L"File") + L"\n";
        if (!item.IsDirectory())
        {
            text += L"Size: " + UI::FormatCount(item.Size()) + L" bytes (" + UI::FormatByteSize(item.Size()) + L")\n";
        }
        if (!ToStd(item.ModifiedText()).empty())
        {
            text += L"Modified: " + UI::FormatFileTime(item.Modified()) + L"\n";
        }
        if (!ToStd(item.AttributesText()).empty())
        {
            text += L"Attributes: " + ToStd(item.AttributesText()) + L"\n";
        }
        if (item.HasCrc())
        {
            text += L"CRC-32: " + UI::FormatCrc32(true, item.Crc()) + L"\n";
        }
        if (item.IsEncrypted())
        {
            text += L"Encrypted: yes\n";
        }
        if (!ToStd(item.MethodText()).empty())
        {
            text += L"Method: " + ToStd(item.MethodText()) + L"\n";
        }
        if (item.IsReparsePoint())
        {
            text += L"Reparse point: yes\n";
        }
        ShowInfo(L"Properties", text);
    }

    void MainWindow::ShowInfo(std::wstring title, std::wstring text)
    {
        InfoTitle().Text(H(title));
        InfoText().Text(H(text));
        InfoOverlay().Visibility(Visibility::Visible);
    }

    void MainWindow::OnInfoCloseClick(IInspectable const&, RoutedEventArgs const&)
    {
        InfoOverlay().Visibility(Visibility::Collapsed);
    }

    // ------------------------------------------------------------------
    // Extraction
    // ------------------------------------------------------------------

    std::vector<std::wstring> MainWindow::SelectedArchivePaths()
    {
        std::vector<std::wstring> paths;
        for (const auto& item : SelectedItems())
        {
            std::wstring path = ToStd(item.FullPath());
            if (!path.empty())
            {
                paths.push_back(std::move(path));
            }
        }
        return paths;
    }

    fire_and_forget MainWindow::PickFolderAndExtractAsync()
    {
        auto lifetime = get_strong();
        if (!m_inArchive || m_extractActive)
        {
            co_return;
        }
        auto items = SelectedArchivePaths();

        std::wstring picked;
        try
        {
            const std::wstring startFolder = UI::GetParentPath(m_archivePath);
            winrt::Microsoft::Windows::Storage::Pickers::FolderPicker picker(this->AppWindow().Id());
            picker.CommitButtonText(L"Extract here");
            if (!startFolder.empty() && Core::IsDirectory(startFolder))
            {
                try
                {
                    picker.SuggestedStartFolder(H(startFolder));
                }
                catch (...)
                {
                }
            }
            const auto result = co_await picker.PickSingleFolderAsync();
            if (result)
            {
                picked = ToStd(result.Path());
            }
        }
        catch (...)
        {
            StatusText().Text(L"Folder picker is not available");
            co_return;
        }
        if (!picked.empty())
        {
            StartExtraction(items, picked, false);
        }
    }

    void MainWindow::StartExtraction(std::vector<std::wstring> items, std::wstring outputDir, bool testMode)
    {
        if (!m_inArchive || m_archivePath.empty())
        {
            return;
        }
        StartExtractionFrom(m_archivePath, std::move(items), std::move(outputDir), testMode, m_archivePassword);
    }

    void MainWindow::StartExtractionFrom(std::wstring archivePath, std::vector<std::wstring> items, std::wstring outputDir, bool testMode, std::wstring password)
    {
        if (archivePath.empty())
        {
            return;
        }
        if (m_extractActive || m_updateActive || m_extract.IsRunning() || m_update.IsRunning())
        {
            StatusText().Text(L"Another operation is already running");
            return;
        }

        Core::ExtractRequest request;
        request.archivePath = archivePath;
        request.outputDir = testMode ? L"" : outputDir;
        request.testMode = testMode;
        request.overwriteMode = Core::OverwriteMode::Ask;
        request.items = std::move(items);
        if (!password.empty())
        {
            request.passwordDefined = true;
            request.password = password;
        }

        auto alive = m_alive;
        auto dispatcher = m_dispatcher;

        Core::ExtractCallbacks callbacks;
        callbacks.getPassword = [this, alive](std::wstring& outPassword, bool previousFailed) -> bool
        {
            if (!alive->load())
            {
                return false;
            }
            return PromptPasswordBlocking(previousFailed, outPassword);
        };
        callbacks.askOverwrite = [this, alive](const Core::OverwriteQuery& query) -> Core::OverwriteAnswer
        {
            if (!alive->load())
            {
                return Core::OverwriteAnswer::Cancel;
            }
            return PromptOverwriteBlocking(query);
        };
        callbacks.onProgress = [this, alive, dispatcher](const Core::ExtractProgress& progress)
        {
            dispatcher.TryEnqueue([this, alive, progress]()
            {
                if (!alive->load())
                {
                    return;
                }
                OnProgressUpdate(progress);
            });
        };
        callbacks.onMessage = [this, alive, dispatcher](const std::wstring& message)
        {
            dispatcher.TryEnqueue([this, alive, message]()
            {
                if (!alive->load())
                {
                    return;
                }
                AppendExtractMessage(message);
            });
        };

        m_extractActive = true;
        m_extractTestMode = testMode;
        m_extractArchivePath = archivePath;
        m_extractOutputDir = outputDir;
        m_extractMessages.clear();
        ShowProgressOverlay(testMode);

        m_extract.Start(std::move(request), std::move(callbacks),
            [this, alive, dispatcher](const Core::ExtractResult& result)
            {
                dispatcher.TryEnqueue([this, alive, result]()
                {
                    if (!alive->load())
                    {
                        return;
                    }
                    OnExtractDone(result);
                });
            });
    }

    void MainWindow::ShowProgressOverlay(bool testMode)
    {
        ProgressTitle().Text(testMode ? L"Testing archive" : L"Extracting archive");
        ProgressItem().Text(H(m_extractArchivePath));
        ProgressBar().IsIndeterminate(true);
        ProgressBar().Value(0);
        ProgressStatus().Text(L"Preparing...");
        ProgressMessage().Text(L"");
        ProgressMessage().Visibility(Visibility::Collapsed);
        CancelProgressButton().IsEnabled(true);
        CancelProgressButton().Visibility(Visibility::Visible);
        CloseProgressButton().Visibility(Visibility::Collapsed);
        OpenFolderButton().Visibility(Visibility::Collapsed);
        ProgressOverlay().Visibility(Visibility::Visible);
        if (!m_taskbarHwndReady) InitializeTaskbar();
        m_taskbar.SetIndeterminate();
    }

    void MainWindow::OnProgressUpdate(const Core::ExtractProgress& progress)
    {
        if (!m_extractActive)
        {
            return;
        }
        if (!progress.currentItem.empty())
        {
            ProgressItem().Text(H(progress.currentItem));
        }
        if (progress.totalBytes > 0)
        {
            ProgressBar().IsIndeterminate(false);
            const double percent = 100.0 * static_cast<double>(progress.completedBytes) / static_cast<double>(progress.totalBytes);
            ProgressBar().Value((std::min)(100.0, (std::max)(0.0, percent)));
            m_taskbar.SetProgress(progress.completedBytes, progress.totalBytes);
        }
        else
        {
            ProgressBar().IsIndeterminate(true);
            m_taskbar.SetIndeterminate();
        }

        std::wstring status = UI::FormatByteSize(progress.completedBytes);
        if (progress.totalBytes > 0)
        {
            status += L" / " + UI::FormatByteSize(progress.totalBytes);
            const std::wstring percent = UI::FormatPercent(progress.completedBytes, progress.totalBytes);
            if (!percent.empty())
            {
                status += L"  (" + percent + L")";
            }
        }
        if (progress.completedFiles > 0)
        {
            status += L"  -  " + UI::FormatCount(progress.completedFiles) + L" items";
        }
        ProgressStatus().Text(H(status));
    }

    void MainWindow::AppendExtractMessage(const std::wstring& message)
    {
        m_extractMessages.push_back(message);
        std::wstring text;
        for (const auto& item : m_extractMessages)
        {
            if (!text.empty())
            {
                text += L"\n";
            }
            text += item;
        }
        ProgressMessage().Text(H(text));
        ProgressMessage().Visibility(Visibility::Visible);
    }

    void MainWindow::OnExtractDone(const Core::ExtractResult& result)
    {
        m_extractActive = false;
        m_taskbar.Clear();
        CancelProgressButton().Visibility(Visibility::Collapsed);
        CloseProgressButton().Visibility(Visibility::Visible);
        ProgressBar().IsIndeterminate(false);

        if (result.ok)
        {
            ProgressBar().Value(100);
            ProgressItem().Text(L"");
            std::wstring status;
            if (result.testMode)
            {
                status = L"Archive test completed successfully.";
            }
            else
            {
                status = L"Extraction completed successfully.";
            }
            status += L"  " + UI::FormatCount(result.files) + L" files, "
                + UI::FormatCount(result.folders) + L" folders, "
                + UI::FormatByteSize(result.unpackSize) + L".";
            if (result.errors > 0 || result.warnings > 0)
            {
                status += L" Warnings: " + std::to_wstring(result.warnings) + L", errors: " + std::to_wstring(result.errors) + L".";
            }
            ProgressStatus().Text(H(status));
            OpenFolderButton().Visibility((!result.testMode && !m_extractOutputDir.empty()) ? Visibility::Visible : Visibility::Collapsed);
            ShowToastNotification(UI::GetUiString(result.testMode ? UI::UiString::TitleTesting : UI::UiString::TitleExtracting, m_uiLanguage), status);
        }
        else if (result.canceled)
        {
            ProgressStatus().Text(L"Operation canceled by user.");
        }
        else
        {
            std::wstring status = L"Operation failed (" + UI::FormatExitCode(result.exitCode) + L"): " + result.errorMessage;
            ProgressStatus().Text(H(status));
            if (m_extractMessages.empty() && !result.errorMessage.empty())
            {
                AppendExtractMessage(result.errorMessage);
            }
        }

        // Refresh the current view in case an archive was modified externally.
        UpdateStatus();
    }

    void MainWindow::OnCancelProgressClick(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_extractActive && !m_updateActive)
        {
            return;
        }
        CancelProgressButton().IsEnabled(false);
        ProgressStatus().Text(L"Canceling...");
        if (m_updateActive)
        {
            m_update.Cancel();
        }
        else
        {
            m_extract.Cancel();
        }
    }

    void MainWindow::OnCloseProgressClick(IInspectable const&, RoutedEventArgs const&)
    {
        ProgressOverlay().Visibility(Visibility::Collapsed);
    }

    void MainWindow::OnOpenFolderClick(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_extractOutputDir.empty() && Core::IsDirectory(m_extractOutputDir))
        {
            const HINSTANCE res = ::ShellExecuteW(nullptr, L"open", m_extractOutputDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            (void)res;
        }
        else
        {
            ShowInfo(L"Folder not found", m_extractOutputDir);
        }
    }

    // ------------------------------------------------------------------
    // Password / overwrite prompts
    // ------------------------------------------------------------------

    bool MainWindow::PromptPasswordBlocking(bool previousFailed, std::wstring& outPassword)
    {
        if (!m_alive->load())
        {
            return false;
        }
        auto request = std::make_shared<PasswordPromptRequest>();
        auto future = request->promise.get_future();
        const bool enqueued = m_dispatcher.TryEnqueue([this, alive = m_alive, request, previousFailed]()
        {
            if (!alive->load())
            {
                request->TryResolve(false, L"");
                return;
            }
            PresentPasswordPrompt(request, previousFailed);
        });
        if (!enqueued)
        {
            return false;
        }
        auto answer = future.get();
        if (!answer.first)
        {
            return false;
        }
        outPassword = std::move(answer.second);
        return true;
    }

    Core::OverwriteAnswer MainWindow::PromptOverwriteBlocking(const Core::OverwriteQuery& query)
    {
        if (!m_alive->load())
        {
            return Core::OverwriteAnswer::Cancel;
        }
        auto request = std::make_shared<OverwritePromptRequest>();
        auto future = request->promise.get_future();
        const bool enqueued = m_dispatcher.TryEnqueue([this, alive = m_alive, request, query]()
        {
            if (!alive->load())
            {
                request->TryResolve(Core::OverwriteAnswer::Cancel);
                return;
            }
            PresentOverwritePrompt(request, query);
        });
        if (!enqueued)
        {
            return Core::OverwriteAnswer::Cancel;
        }
        return future.get();
    }

    void MainWindow::PresentPasswordPrompt(std::shared_ptr<PasswordPromptRequest> request, bool previousFailed)
    {
        if (m_pendingPassword)
        {
            m_pendingPassword->TryResolve(false, L"");
        }
        m_pendingPassword = std::move(request);
        PasswordMessage().Text(H(UI::GetUiString(previousFailed ? UI::UiString::MessageWrongPassword : UI::UiString::MessageEnterPassword, m_uiLanguage)));
        PasswordInput().Password(L"");
        PasswordOverlay().Visibility(Visibility::Visible);
        PasswordInput().Focus(FocusState::Programmatic);
    }

    void MainWindow::PresentOverwritePrompt(std::shared_ptr<OverwritePromptRequest> request, const Core::OverwriteQuery& query)
    {
        if (m_pendingOverwrite)
        {
            m_pendingOverwrite->TryResolve(Core::OverwriteAnswer::Cancel);
        }
        m_pendingOverwrite = std::move(request);

        const bool zh = (m_uiLanguage == UI::UiLanguage::Chinese);
        const std::wstring sizeLabel = zh ? L"大小: " : L"Size: ";
        const std::wstring modifiedLabel = zh ? L"修改时间: " : L"Modified: ";
        std::wstring text = (zh ? L"文件已存在:\n" : L"The file already exists:\n") + query.existingPath + L"\n";
        if (query.existingSizeDefined)
        {
            text += sizeLabel + UI::FormatByteSize(query.existingSize) + L"  ";
        }
        if (query.existingTimeDefined)
        {
            text += modifiedLabel + UI::FormatFileTimeShort(query.existingTime);
        }
        text += (zh ? L"\n\n是否替换为压缩包中的项目:\n" : L"\n\nReplace it with the archive item:\n") + query.newPath + L"\n";
        if (query.newSizeDefined)
        {
            text += sizeLabel + UI::FormatByteSize(query.newSize) + L"  ";
        }
        if (query.newTimeDefined)
        {
            text += modifiedLabel + UI::FormatFileTimeShort(query.newTime);
        }
        OverwriteText().Text(H(text));
        OverwriteOverlay().Visibility(Visibility::Visible);
    }

    void MainWindow::OnPasswordOkClick(IInspectable const&, RoutedEventArgs const&)
    {
        auto request = m_pendingPassword;
        m_pendingPassword = nullptr;
        PasswordOverlay().Visibility(Visibility::Collapsed);
        if (request)
        {
            request->TryResolve(true, ToStd(PasswordInput().Password()));
        }
    }

    void MainWindow::OnPasswordCancelClick(IInspectable const&, RoutedEventArgs const&)
    {
        auto request = m_pendingPassword;
        m_pendingPassword = nullptr;
        PasswordOverlay().Visibility(Visibility::Collapsed);
        if (request)
        {
            request->TryResolve(false, L"");
        }
    }

    void MainWindow::OnPasswordKeyDown(IInspectable const&, KeyRoutedEventArgs const& args)
    {
        if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
        {
            OnPasswordOkClick(nullptr, nullptr);
            args.Handled(true);
        }
        else if (args.Key() == winrt::Windows::System::VirtualKey::Escape)
        {
            OnPasswordCancelClick(nullptr, nullptr);
            args.Handled(true);
        }
    }

    void MainWindow::OnOverwriteButtonClick(IInspectable const& sender, RoutedEventArgs const&)
    {
        auto request = m_pendingOverwrite;
        m_pendingOverwrite = nullptr;
        OverwriteOverlay().Visibility(Visibility::Collapsed);
        if (!request)
        {
            return;
        }
        Core::OverwriteAnswer answer = Core::OverwriteAnswer::Cancel;
        if (const auto button = sender.try_as<FrameworkElement>())
        {
            const std::wstring tag = ToStd(winrt::unbox_value_or<hstring>(button.Tag(), L"Cancel"));
            if (tag == L"Yes") answer = Core::OverwriteAnswer::Yes;
            else if (tag == L"YesToAll") answer = Core::OverwriteAnswer::YesToAll;
            else if (tag == L"No") answer = Core::OverwriteAnswer::No;
            else if (tag == L"NoToAll") answer = Core::OverwriteAnswer::NoToAll;
            else if (tag == L"AutoRename") answer = Core::OverwriteAnswer::AutoRename;
            else answer = Core::OverwriteAnswer::Cancel;
        }
        request->TryResolve(answer);
    }

    // ------------------------------------------------------------------
    // Drag & drop
    // ------------------------------------------------------------------

    void MainWindow::OnRootDragOver(IInspectable const&, DragEventArgs const& args)
    {
        if (args.DataView().Contains(StandardDataFormats::StorageItems()))
        {
            args.AcceptedOperation(DataPackageOperation::Copy);
            args.DragUIOverride().Caption(L"Open with 7zip-WinUI");
        }
        else
        {
            args.AcceptedOperation(DataPackageOperation::None);
        }
    }

    void MainWindow::OnRootDrop(IInspectable const&, DragEventArgs const& args)
    {
        const auto view = args.DataView();
        const auto deferral = args.GetDeferral();
        DropAsync(view, deferral);
    }

    fire_and_forget MainWindow::DropAsync(DataPackageView view, DragOperationDeferral deferral)
    {
        auto lifetime = get_strong();
        auto alive = m_alive;
        std::wstring path;
        bool isFolder = false;
        try
        {
            if (view.Contains(StandardDataFormats::StorageItems()))
            {
                const auto items = co_await view.GetStorageItemsAsync();
                if (items.Size() == 1)
                {
                    if (const auto folder = items.GetAt(0).try_as<winrt::Windows::Storage::StorageFolder>())
                    {
                        path = ToStd(folder.Path());
                        isFolder = true;
                    }
                    else if (const auto file = items.GetAt(0).try_as<winrt::Windows::Storage::StorageFile>())
                    {
                        path = ToStd(file.Path());
                    }
                }
                else if (items.Size() > 1)
                {
                    if (alive->load())
                    {
                        StatusText().Text(L"Drop a single folder or archive to open it");
                    }
                }
            }
        }
        catch (...)
        {
        }
        deferral.Complete();

        if (!alive->load() || path.empty())
        {
            co_return;
        }
        if (isFolder)
        {
            NavigateLocal(path, true);
        }
        else
        {
            OpenArchiveAsync(path, L"", true, true);
        }
    }

    void MainWindow::OnDragItemsStarting(IInspectable const&, DragItemsStartingEventArgs const& args)
    {
        if (m_inArchive)
        {
            args.Cancel(true);
            return;
        }
        std::vector<std::wstring> paths;
        for (const auto& item : SelectedItems())
        {
            paths.push_back(ToStd(item.FullPath()));
        }
        if (paths.empty())
        {
            args.Cancel(true);
            return;
        }
        auto data = args.Data();
        data.RequestedOperation(DataPackageOperation::Copy);
        DragOutAsync(std::move(data), std::move(paths));
    }

    fire_and_forget MainWindow::DragOutAsync(DataPackage data, std::vector<std::wstring> paths)
    {
        auto lifetime = get_strong();
        try
        {
            auto storageItems = winrt::single_threaded_vector<winrt::Windows::Storage::IStorageItem>();
            for (const auto& path : paths)
            {
                try
                {
                    if (Core::IsDirectory(path))
                    {
                        storageItems.Append(co_await winrt::Windows::Storage::StorageFolder::GetFolderFromPathAsync(H(path)));
                    }
                    else if (Core::PathExists(path))
                    {
                        storageItems.Append(co_await winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(H(path)));
                    }
                }
                catch (...)
                {
                }
            }
            if (storageItems.Size() > 0)
            {
                data.SetStorageItems(storageItems);
            }
        }
        catch (...)
        {
        }
    }

    // ------------------------------------------------------------------
    // Phase 2: archive update, clipboard, compress dialog
    // ------------------------------------------------------------------

    void MainWindow::OnAddClick(IInspectable const&, RoutedEventArgs const&)
    {
        StartCompressDialog({});
    }

    void MainWindow::OnMenuAddToArchiveClick(IInspectable const&, RoutedEventArgs const&)
    {
        StartCompressDialog(CurrentSelectionLocalPaths());
    }

    std::vector<std::wstring> MainWindow::CurrentSelectionLocalPaths()
    {
        std::vector<std::wstring> paths;
        if (m_inArchive)
        {
            return paths;
        }
        for (const auto& item : SelectedItems())
        {
            paths.push_back(ToStd(item.FullPath()));
        }
        return paths;
    }

    void MainWindow::RefreshCompressLocalizedLists()
    {
        const bool zh = (m_uiLanguage == UI::UiLanguage::Chinese);
        auto fill = [zh](ComboBox const& combo, std::initializer_list<const wchar_t*> english, std::initializer_list<const wchar_t*> chinese)
        {
            const int previous = combo.SelectedIndex();
            combo.Items().Clear();
            auto en = english.begin();
            auto cn = chinese.begin();
            for (; en != english.end() && cn != chinese.end(); ++en, ++cn)
            {
                combo.Items().Append(winrt::box_value(H(zh ? *cn : *en)));
            }
            const int count = static_cast<int>(combo.Items().Size());
            combo.SelectedIndex(previous >= 0 && previous < count ? previous : 0);
        };

        fill(UpdateModeCombo(),
            { L"Add and replace files", L"Update and add files", L"Freshen existing files", L"Sync archive contents" },
            { L"添加并替换文件", L"更新并添加文件", L"只刷新已存在的文件", L"同步压缩包内容" });
        fill(PathModeCombo(),
            { L"Relative paths", L"Full paths", L"Absolute paths" },
            { L"相对路径", L"完整路径", L"绝对路径" });
        fill(SolidSizeCombo(),
            { L"Auto", L"Off", L"4m", L"16m", L"64m", L"256m", L"1g" },
            { L"自动", L"关闭", L"4m", L"16m", L"64m", L"256m", L"1g" });
        fill(MemUseCombo(),
            { L"No limit", L"50%", L"75%", L"80%", L"90%", L"100%" },
            { L"不限制", L"50%", L"75%", L"80%", L"90%", L"100%" });
    }

    void MainWindow::RefreshCompressHistoryUi()
    {
        const bool wasUpdating = m_compressUpdating;
        m_compressUpdating = true;
        ArchiveHistoryCombo().Items().Clear();
        for (const auto& entry : m_settings.archiveHistory)
        {
            ArchiveHistoryCombo().Items().Append(winrt::box_value(H(entry)));
        }
        ArchiveHistoryCombo().SelectedIndex(-1);
        m_compressUpdating = wasUpdating;
    }

    void MainWindow::RefreshCompressEncryptionUi(const UI::CompressFormatInfo& format, bool resetSelection)
    {
        std::wstring previous;
        if (!resetSelection)
        {
            const int idx = EncryptAlgoCombo().SelectedIndex();
            if (idx >= 0)
            {
                previous = ToStd(winrt::unbox_value_or<hstring>(EncryptAlgoCombo().SelectedItem(), L""));
            }
        }
        EncryptAlgoCombo().Items().Clear();
        if (format.supportsZipAes)
        {
            EncryptAlgoCombo().Items().Append(winrt::box_value(H(L"ZipCrypto")));
            EncryptAlgoCombo().Items().Append(winrt::box_value(H(L"AES-256")));
            int select = m_settings.compressZipAes ? 1 : 0;
            if (EqualsNoCase(previous, L"ZipCrypto")) select = 0;
            else if (EqualsNoCase(previous, L"AES-256")) select = 1;
            EncryptAlgoCombo().SelectedIndex(select);
        }
        else if (format.supportsEncryption)
        {
            EncryptAlgoCombo().Items().Append(winrt::box_value(H(L"AES-256")));
            EncryptAlgoCombo().SelectedIndex(0);
        }
        else
        {
            EncryptAlgoCombo().SelectedIndex(-1);
        }

        const Visibility encVisibility = format.supportsEncryption ? Visibility::Visible : Visibility::Collapsed;
        LabelEncryptAlgo().Visibility(encVisibility);
        EncryptAlgoCombo().Visibility(encVisibility);
        EncryptAlgoCombo().IsEnabled(format.supportsEncryption);
        ShowPasswordCheck().Visibility(encVisibility);
        HeaderEncCheck().Visibility(format.supportsHeaderEncryption ? Visibility::Visible : Visibility::Collapsed);
        if (!format.supportsEncryption)
        {
            EncryptCheck().IsChecked(false);
        }
        if (!format.supportsHeaderEncryption)
        {
            HeaderEncCheck().IsChecked(false);
        }
    }

    void MainWindow::StartCompressDialog(std::vector<std::wstring> sources)
    {
        if (m_inArchive)
        {
            ShowInfo(L"Add to archive", L"Adding files to an archive is only available from a local folder.");
            return;
        }
        if (m_extractActive || m_updateActive)
        {
            StatusText().Text(L"Another operation is already running");
            return;
        }
        if (sources.empty())
        {
            for (const auto& entry : m_entries)
            {
                if (!entry.fromArchive)
                {
                    sources.push_back(entry.fullPath);
                }
            }
        }
        if (sources.empty())
        {
            StatusText().Text(L"No items to add");
            return;
        }
        m_compressSources = std::move(sources);

        std::wstring baseName = L"Archive";
        if (m_compressSources.size() == 1)
        {
            baseName = UI::StripExtension(UI::GetLeafName(m_compressSources[0]));
        }
        else
        {
            const std::wstring leaf = UI::GetLeafName(m_location.path);
            if (!leaf.empty())
            {
                baseName = leaf;
            }
        }

        const auto& formats = UI::GetCompressFormats();
        int defaultFormatIndex = 0;
        for (size_t i = 0; i < formats.size(); ++i)
        {
            if (EqualsNoCase(formats[i].id, m_settings.compressFormat))
            {
                defaultFormatIndex = static_cast<int>(i);
                break;
            }
        }

        m_compressUpdating = true;
        m_compressFormatInitializing = true;
        FormatCombo().Items().Clear();
        for (const auto& format : formats)
        {
            FormatCombo().Items().Append(winrt::box_value(H(format.displayName)));
        }
        FormatCombo().SelectedIndex(defaultFormatIndex);
        m_compressFormatInitializing = false;

        RefreshCompressLevelAndThreadItems();
        static const int kLevels[] = { 0, 1, 3, 5, 7, 9 };
        int levelIndex = 3;
        for (int i = 0; i < 6; ++i)
        {
            if (kLevels[i] == m_settings.compressLevel)
            {
                levelIndex = i;
                break;
            }
        }
        LevelCombo().SelectedIndex(levelIndex);
        static const int kThreads[] = { -1, 1, 2, 4, 8, 16 };
        int threadsIndex = 0;
        for (int i = 0; i < 6; ++i)
        {
            if (kThreads[i] == m_settings.compressThreads)
            {
                threadsIndex = i;
                break;
            }
        }
        ThreadsCombo().SelectedIndex(threadsIndex);

        RefreshCompressLocalizedLists();
        UpdateModeCombo().SelectedIndex(0);
        PathModeCombo().SelectedIndex(0);
        SolidSizeCombo().SelectedIndex(0);
        MemUseCombo().SelectedIndex(3); // 80% (7-Zip's auto memory limit)

        m_compressCurrentExt = UI::GetFormatExtension(formats[static_cast<size_t>(defaultFormatIndex)].id);
        ArchiveNameBox().Text(H(UI::JoinPath(m_location.path, baseName + m_compressCurrentExt)));
        RefreshCompressHistoryUi();
        SolidCheck().IsChecked(m_settings.compressSolid);
        EncryptCheck().IsChecked(false);
        HeaderEncCheck().IsChecked(m_settings.compressEncryptHeaders);
        PasswordBox().Password(L"");
        PasswordConfirmBox().Password(L"");
        PasswordBox().PasswordRevealMode(PasswordRevealMode::Hidden);
        PasswordConfirmBox().PasswordRevealMode(PasswordRevealMode::Hidden);
        ShowPasswordCheck().IsChecked(false);
        DictionaryBox().Text(L"");
        WordSizeBox().Text(L"");
        VolumeBox().Text(L"");
        AdvancedBox().Text(L"");
        m_compressSfxAvailable = !UI::FindSfxModulePath().empty();
        SfxCheck().IsChecked(false);
        SharedFilesCheck().IsChecked(false);
        DeleteSourceCheck().IsChecked(false);
        CompressOptSymLinksCheck().IsChecked(false);
        CompressOptHardLinksCheck().IsChecked(false);
        CompressOptAltStreamsCheck().IsChecked(false);
        CompressOptSecurityCheck().IsChecked(false);
        CompressOptSetArcMTimeCheck().IsChecked(false);
        CompressOptPreserveATimeCheck().IsChecked(false);
        CompressOptionsOverlay().Visibility(Visibility::Collapsed);
        CompressHelpOverlay().Visibility(Visibility::Collapsed);
        CompressErrorText().Text(L"");
        CompressErrorText().Visibility(Visibility::Collapsed);
        CompressTitle().Text(H(UI::GetUiString(UI::UiString::TitleAddToArchive, m_uiLanguage)));
        CompressSubtitle().Text(H(LocalizedItemCount(m_compressSources.size())));

        m_compressUpdating = false;
        RefreshCompressFormatUi(false);
        UpdateCompressMemoryEstimate();
        CompressOverlay().Visibility(Visibility::Visible);
        ArchiveNameBox().Focus(FocusState::Programmatic);
    }

    void MainWindow::RefreshCompressFormatUi(bool updateExtension)
    {
        const auto& formats = UI::GetCompressFormats();
        const int index = FormatCombo().SelectedIndex();
        if (index < 0 || static_cast<size_t>(index) >= formats.size())
        {
            return;
        }
        const auto& format = formats[static_cast<size_t>(index)];
        const bool wasUpdating = m_compressUpdating;
        m_compressUpdating = true;

        // Remember current method selection (by name) across format changes.
        std::wstring previousMethod;
        {
            const int methodIndex = MethodCombo().SelectedIndex();
            if (methodIndex > 0)
            {
                const auto selected = winrt::unbox_value_or<hstring>(MethodCombo().SelectedItem(), L"");
                previousMethod = ToStd(selected);
            }
        }

        MethodCombo().Items().Clear();
        MethodCombo().Items().Append(winrt::box_value(H(UI::GetUiString(UI::UiString::MethodDefault, m_uiLanguage))));
        for (const auto& method : format.methods)
        {
            MethodCombo().Items().Append(winrt::box_value(H(method)));
        }
        int newMethodIndex = 0;
        if (!previousMethod.empty())
        {
            for (size_t i = 0; i < format.methods.size(); ++i)
            {
                if (EqualsNoCase(format.methods[i], previousMethod))
                {
                    newMethodIndex = static_cast<int>(i + 1);
                    break;
                }
            }
        }
        MethodCombo().SelectedIndex(newMethodIndex);
        MethodCombo().IsEnabled(format.supportsMethods);

        SolidCheck().IsEnabled(format.supportsSolid);
        SolidCheck().IsChecked(format.supportsSolid);
        SolidSizeCombo().IsEnabled(format.supportsSolid);
        if (!format.supportsSolid)
        {
            SolidSizeCombo().SelectedIndex(0);
        }

        RefreshCompressEncryptionUi(format, false);

        // SFX is only available for 7z and when 7z.sfx can be found next to the exe.
        const bool sfxAllowed = (format.id == L"7z") && m_compressSfxAvailable;
        SfxCheck().IsEnabled(sfxAllowed);
        if (!sfxAllowed)
        {
            SfxCheck().IsChecked(false);
        }

        const std::wstring newExt = UI::GetFormatExtension(format.id);
        if (updateExtension)
        {
            const bool sfxChecked = SfxCheck().IsChecked() != nullptr && SfxCheck().IsChecked().Value();
            const std::wstring desiredExt = sfxChecked ? std::wstring(L".exe") : newExt;
            std::wstring name = ToStd(ArchiveNameBox().Text());
            if (!name.empty() && !m_compressCurrentExt.empty() && EndsWithNoCase(name, m_compressCurrentExt))
            {
                name = name.substr(0, name.size() - m_compressCurrentExt.size()) + desiredExt;
                ArchiveNameBox().Text(H(name));
            }
        }
        m_compressCurrentExt = newExt;
        m_compressUpdating = wasUpdating;
        UpdateCompressMemoryEstimate();
    }

    void MainWindow::OnCompressFormatChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (m_compressFormatInitializing || m_compressUpdating)
        {
            return;
        }
        RefreshCompressFormatUi(true);
    }

    void MainWindow::OnCompressOptionChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (m_compressUpdating)
        {
            return;
        }
        UpdateCompressMemoryEstimate();
    }

    void MainWindow::OnCompressOptionTextChanged(IInspectable const&, TextChangedEventArgs const&)
    {
        if (m_compressUpdating)
        {
            return;
        }
        UpdateCompressMemoryEstimate();
    }

    void MainWindow::OnCompressCheckChanged(IInspectable const&, RoutedEventArgs const&)
    {
        if (m_compressUpdating)
        {
            return;
        }
        UpdateCompressMemoryEstimate();
    }

    void MainWindow::OnSfxCheckChanged(IInspectable const&, RoutedEventArgs const&)
    {
        if (m_compressUpdating)
        {
            return;
        }
        const auto& formats = UI::GetCompressFormats();
        const int index = FormatCombo().SelectedIndex();
        if (index < 0 || static_cast<size_t>(index) >= formats.size())
        {
            return;
        }
        const std::wstring formatExt = UI::GetFormatExtension(formats[static_cast<size_t>(index)].id);
        const bool checked = SfxCheck().IsChecked() != nullptr && SfxCheck().IsChecked().Value();
        const std::wstring fromExt = checked ? formatExt : std::wstring(L".exe");
        const std::wstring toExt = checked ? std::wstring(L".exe") : formatExt;
        std::wstring name = ToStd(ArchiveNameBox().Text());
        if (!name.empty())
        {
            if (EndsWithNoCase(name, fromExt))
            {
                name = name.substr(0, name.size() - fromExt.size()) + toExt;
            }
            else if (name.find(L'.') == std::wstring::npos || EndsWithNoCase(name, L".exe"))
            {
                name += toExt;
            }
            ArchiveNameBox().Text(H(name));
        }
        UpdateCompressMemoryEstimate();
    }

    void MainWindow::OnShowPasswordChanged(IInspectable const&, RoutedEventArgs const&)
    {
        const bool show = ShowPasswordCheck().IsChecked() != nullptr && ShowPasswordCheck().IsChecked().Value();
        const PasswordRevealMode mode = show ? PasswordRevealMode::Visible : PasswordRevealMode::Hidden;
        PasswordBox().PasswordRevealMode(mode);
        PasswordConfirmBox().PasswordRevealMode(mode);
    }

    void MainWindow::OnArchiveHistoryChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (m_compressUpdating)
        {
            return;
        }
        const int index = ArchiveHistoryCombo().SelectedIndex();
        if (index >= 0)
        {
            const auto item = winrt::unbox_value_or<hstring>(ArchiveHistoryCombo().SelectedItem(), L"");
            if (!item.empty())
            {
                ArchiveNameBox().Text(item);
            }
        }
    }

    void MainWindow::OnArchiveBrowseClick(IInspectable const&, RoutedEventArgs const&)
    {
        const auto& formats = UI::GetCompressFormats();
        const int index = FormatCombo().SelectedIndex();
        if (index < 0 || static_cast<size_t>(index) >= formats.size())
        {
            return;
        }
        const auto& format = formats[static_cast<size_t>(index)];
        const bool sfx = SfxCheck().IsChecked() != nullptr && SfxCheck().IsChecked().Value();
        const std::wstring pattern = sfx ? std::wstring(L"*.exe") : (L"*" + UI::GetFormatExtension(format.id));
        const std::wstring chosen = UI::ShowSaveFileDialog(
            ToStd(ArchiveNameBox().Text()),
            m_uiLanguage == UI::UiLanguage::Chinese ? L"压缩包" : L"Archive",
            pattern);
        if (!chosen.empty())
        {
            ArchiveNameBox().Text(H(chosen));
        }
    }

    void MainWindow::OnCompressOptionsClick(IInspectable const&, RoutedEventArgs const&)
    {
        CompressOptionsOverlay().Visibility(Visibility::Visible);
    }

    void MainWindow::OnCompressOptionsOkClick(IInspectable const&, RoutedEventArgs const&)
    {
        CompressOptionsOverlay().Visibility(Visibility::Collapsed);
    }

    void MainWindow::OnCompressOptionsCancelClick(IInspectable const&, RoutedEventArgs const&)
    {
        CompressOptionsOverlay().Visibility(Visibility::Collapsed);
    }

    void MainWindow::OnCompressHelpClick(IInspectable const&, RoutedEventArgs const&)
    {
        CompressHelpOverlay().Visibility(Visibility::Visible);
    }

    void MainWindow::OnCompressHelpCloseClick(IInspectable const&, RoutedEventArgs const&)
    {
        CompressHelpOverlay().Visibility(Visibility::Collapsed);
    }

    void MainWindow::UpdateCompressMemoryEstimate()
    {
        UI::CompressSettings settings;
        std::wstring error;
        ReadCompressSettingsFromUi(settings, error);
        const UI::MemoryEstimate estimate = UI::EstimateCompressMemory(settings);
        const bool zh = (m_uiLanguage == UI::UiLanguage::Chinese);
        std::wstring text;
        if (!estimate.known || estimate.compressBytes == 0)
        {
            text = zh ? L"压缩所需内存: ?    解压所需内存: ?" : L"Compress memory: ?    Decompress memory: ?";
        }
        else
        {
            text += zh ? L"压缩所需内存: " : L"Compress memory: ";
            text += UI::FormatMemorySize(estimate.compressBytes);
            const std::uint64_t ram = UI::GetSystemRamBytes();
            if (ram > 0)
            {
                const int percent = settings.memUsePercent > 0 ? settings.memUsePercent : 80;
                text += L" / " + UI::FormatMemorySize(ram / 100 * static_cast<std::uint64_t>(percent));
                text += L" / " + UI::FormatMemorySize(ram);
            }
            text += zh ? L"    解压所需内存: " : L"    Decompress memory: ";
            text += UI::FormatMemorySize(estimate.decompressBytes);
        }
        CompressMemoryText().Text(H(text));
    }

    bool MainWindow::ReadCompressSettingsFromUi(UI::CompressSettings& settings, std::wstring& error)
    {
        const auto& formats = UI::GetCompressFormats();
        const int formatIndex = FormatCombo().SelectedIndex();
        if (formatIndex < 0 || static_cast<size_t>(formatIndex) >= formats.size())
        {
            error = L"Select an archive format.";
            return false;
        }
        const auto& format = formats[static_cast<size_t>(formatIndex)];
        settings.format = format.id;

        static const int kLevels[] = { 0, 1, 3, 5, 7, 9 };
        const int levelIndex = LevelCombo().SelectedIndex();
        settings.level = (levelIndex >= 0 && levelIndex < static_cast<int>(std::size(kLevels))) ? kLevels[levelIndex] : 5;

        if (format.supportsMethods)
        {
            const int methodIndex = MethodCombo().SelectedIndex();
            if (methodIndex > 0 && static_cast<size_t>(methodIndex - 1) < format.methods.size())
            {
                settings.method = format.methods[static_cast<size_t>(methodIndex - 1)];
            }
        }
        settings.dictionarySize = TrimText(ToStd(DictionaryBox().Text()));
        settings.wordSize = TrimText(ToStd(WordSizeBox().Text()));

        settings.solid = SolidCheck().IsChecked() != nullptr && SolidCheck().IsChecked().Value();
        if (!format.supportsSolid)
        {
            settings.solid = false;
        }
        static const wchar_t* const kSolidSizes[] = { L"", L"off", L"4m", L"16m", L"64m", L"256m", L"1g" };
        const int solidIndex = SolidSizeCombo().SelectedIndex();
        if (format.supportsSolid && solidIndex >= 0 && solidIndex < static_cast<int>(std::size(kSolidSizes)))
        {
            const std::wstring value = kSolidSizes[solidIndex];
            if (value == L"off")
            {
                settings.solid = false;
                settings.solidSize.clear();
            }
            else if (!value.empty())
            {
                settings.solid = true;
                settings.solidSize = value;
            }
        }

        static const int kThreads[] = { -1, 1, 2, 4, 8, 16 };
        const int threadsIndex = ThreadsCombo().SelectedIndex();
        settings.threads = (threadsIndex >= 0 && threadsIndex < static_cast<int>(std::size(kThreads))) ? kThreads[threadsIndex] : -1;

        static const int kMemUse[] = { 0, 50, 75, 80, 90, 100 };
        const int memIndex = MemUseCombo().SelectedIndex();
        settings.memUsePercent = (memIndex >= 0 && memIndex < static_cast<int>(std::size(kMemUse))) ? kMemUse[memIndex] : 80;

        static const Core::UpdateMode kUpdateModes[] = {
            Core::UpdateMode::AddAndReplace, Core::UpdateMode::UpdateAndAdd,
            Core::UpdateMode::FreshenExisting, Core::UpdateMode::Synchronize };
        const int updateIndex = UpdateModeCombo().SelectedIndex();
        settings.updateMode = (updateIndex >= 0 && updateIndex < 4) ? kUpdateModes[updateIndex] : Core::UpdateMode::AddAndReplace;

        static const Core::UpdatePathMode kPathModes[] = {
            Core::UpdatePathMode::Relative, Core::UpdatePathMode::Full, Core::UpdatePathMode::Absolute };
        const int pathIndex = PathModeCombo().SelectedIndex();
        settings.pathMode = (pathIndex >= 0 && pathIndex < 3) ? kPathModes[pathIndex] : Core::UpdatePathMode::Relative;

        settings.encryptHeaders = false;
        settings.zipAes = false;
        settings.passwordDefined = false;
        settings.password.clear();
        if (EncryptCheck().IsChecked() != nullptr && EncryptCheck().IsChecked().Value() && format.supportsEncryption)
        {
            const std::wstring password = ToStd(PasswordBox().Password());
            const std::wstring confirm = ToStd(PasswordConfirmBox().Password());
            if (password.empty())
            {
                error = L"Enter a password or clear the Encrypt option.";
                return false;
            }
            if (password != confirm)
            {
                error = L"The passwords do not match.";
                return false;
            }
            settings.encrypt = true;
            settings.passwordDefined = true;
            settings.password = password;
            settings.encryptHeaders = format.supportsHeaderEncryption && HeaderEncCheck().IsChecked() != nullptr && HeaderEncCheck().IsChecked().Value();
            if (format.supportsZipAes)
            {
                settings.zipAes = EncryptAlgoCombo().SelectedIndex() == 1; // AES-256 vs ZipCrypto
            }
            else
            {
                settings.zipAes = true;
            }
        }

        settings.volumeSize = 0;
        const std::wstring volumeText = TrimText(ToStd(VolumeBox().Text()));
        if (!volumeText.empty())
        {
            std::uint64_t volumeSize = 0;
            if (!UI::ParseSizeText(volumeText, volumeSize) || volumeSize == 0)
            {
                error = L"Invalid volume size: " + volumeText;
                return false;
            }
            settings.volumeSize = volumeSize;
        }

        settings.advancedProperties = UI::ParseAdvancedProperties(ToStd(AdvancedBox().Text()));
        settings.compressSharedFiles = SharedFilesCheck().IsChecked() != nullptr && SharedFilesCheck().IsChecked().Value();
        settings.deleteAfterCompressing = DeleteSourceCheck().IsChecked() != nullptr && DeleteSourceCheck().IsChecked().Value();
        settings.sfx = SfxCheck().IsChecked() != nullptr && SfxCheck().IsChecked().Value() && format.id == L"7z" && m_compressSfxAvailable;
        settings.storeSymLinks = CompressOptSymLinksCheck().IsChecked() != nullptr && CompressOptSymLinksCheck().IsChecked().Value();
        settings.storeHardLinks = CompressOptHardLinksCheck().IsChecked() != nullptr && CompressOptHardLinksCheck().IsChecked().Value();
        settings.storeAltStreams = CompressOptAltStreamsCheck().IsChecked() != nullptr && CompressOptAltStreamsCheck().IsChecked().Value();
        settings.storeSecurity = CompressOptSecurityCheck().IsChecked() != nullptr && CompressOptSecurityCheck().IsChecked().Value();
        settings.setArcMTime = CompressOptSetArcMTimeCheck().IsChecked() != nullptr && CompressOptSetArcMTimeCheck().IsChecked().Value();
        settings.preserveATime = CompressOptPreserveATimeCheck().IsChecked() != nullptr && CompressOptPreserveATimeCheck().IsChecked().Value();

        if (settings.deleteAfterCompressing && settings.updateMode != Core::UpdateMode::AddAndReplace)
        {
            error = L"Delete files after compression is only supported in 'Add and replace files' mode.";
            return false;
        }
        return true;
    }

    void MainWindow::ShowCompressError(const std::wstring& message)
    {
        CompressErrorText().Text(H(message));
        CompressErrorText().Visibility(Visibility::Visible);
    }

    void MainWindow::OnCompressCancelClick(IInspectable const&, RoutedEventArgs const&)
    {
        CompressOptionsOverlay().Visibility(Visibility::Collapsed);
        CompressHelpOverlay().Visibility(Visibility::Collapsed);
        CompressOverlay().Visibility(Visibility::Collapsed);
    }

    void MainWindow::OnCompressOkClick(IInspectable const&, RoutedEventArgs const&)
    {
        const auto& formats = UI::GetCompressFormats();
        const int formatIndex = FormatCombo().SelectedIndex();
        if (formatIndex < 0 || static_cast<size_t>(formatIndex) >= formats.size())
        {
            return;
        }
        const auto& format = formats[static_cast<size_t>(formatIndex)];

        std::wstring archiveName = TrimText(ToStd(ArchiveNameBox().Text()));
        if (archiveName.empty())
        {
            ShowCompressError(L"Enter an archive file name.");
            return;
        }
        if (archiveName.find(L'\\') == std::wstring::npos && archiveName.find(L'/') == std::wstring::npos && !(archiveName.size() >= 2 && archiveName[1] == L':'))
        {
            archiveName = UI::JoinPath(m_location.path, archiveName);
        }
        archiveName = MakeFullPath(archiveName);

        UI::CompressSettings settings;
        std::wstring error;
        if (!ReadCompressSettingsFromUi(settings, error))
        {
            ShowCompressError(error);
            return;
        }

        if (settings.sfx && !EndsWithNoCase(archiveName, L".exe"))
        {
            const std::wstring formatExt = UI::GetFormatExtension(format.id);
            if (EndsWithNoCase(archiveName, formatExt))
            {
                archiveName = archiveName.substr(0, archiveName.size() - formatExt.size());
            }
            archiveName += L".exe";
        }

        Core::UpdateRequest request;
        request.archivePath = archiveName;
        request.action = Core::UpdateAction::Add;
        request.items = m_compressSources;
        UI::ApplyCompressSettings(request, settings);

        m_settings.compressFormat = format.id;
        m_settings.compressLevel = settings.level;
        m_settings.compressThreads = settings.threads;
        m_settings.compressSolid = settings.solid;
        m_settings.compressZipAes = format.supportsZipAes ? (EncryptAlgoCombo().SelectedIndex() == 1) : m_settings.compressZipAes;
        m_settings.compressEncryptHeaders = HeaderEncCheck().IsChecked() != nullptr && HeaderEncCheck().IsChecked().Value();
        UI::AddArchiveHistory(m_settings, archiveName);
        SaveSettings();

        CompressOptionsOverlay().Visibility(Visibility::Collapsed);
        CompressHelpOverlay().Visibility(Visibility::Collapsed);
        CompressOverlay().Visibility(Visibility::Collapsed);
        StartUpdate(std::move(request), false);
    }

    // ---- input overlay ----

    void MainWindow::PromptInput(std::wstring title, std::wstring hint, std::wstring initial, std::function<void(bool, std::wstring)> callback)
    {
        m_inputCallback = std::move(callback);
        InputTitle().Text(H(title));
        InputHint().Text(H(hint));
        InputBox().Text(H(initial));
        InputOverlay().Visibility(Visibility::Visible);
        InputBox().Focus(FocusState::Programmatic);
        InputBox().SelectAll();
    }

    void MainWindow::FinishInput(bool ok, const std::wstring& text)
    {
        auto callback = std::move(m_inputCallback);
        m_inputCallback = nullptr;
        InputOverlay().Visibility(Visibility::Collapsed);
        if (callback)
        {
            callback(ok, text);
        }
    }

    void MainWindow::OnInputOkClick(IInspectable const&, RoutedEventArgs const&)
    {
        FinishInput(true, ToStd(InputBox().Text()));
    }

    void MainWindow::OnInputCancelClick(IInspectable const&, RoutedEventArgs const&)
    {
        FinishInput(false, L"");
    }

    void MainWindow::OnInputKeyDown(IInspectable const&, KeyRoutedEventArgs const& args)
    {
        if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
        {
            FinishInput(true, ToStd(InputBox().Text()));
            args.Handled(true);
        }
        else if (args.Key() == winrt::Windows::System::VirtualKey::Escape)
        {
            FinishInput(false, L"");
            args.Handled(true);
        }
    }

    // ---- rename / delete / copy / cut / paste ----

    void MainWindow::OnMenuRenameClick(IInspectable const&, RoutedEventArgs const&)
    {
        BeginRename();
    }

    void MainWindow::BeginRename()
    {
        const auto selected = SelectedItems();
        if (selected.size() != 1)
        {
            StatusText().Text(L"Select a single item to rename");
            return;
        }
        const auto item = selected[0];
        const std::wstring oldPath = ToStd(item.FullPath());
        const std::wstring currentName = ToStd(item.Name());
        const bool inArchive = m_inArchive;
        const std::wstring archivePath = m_archivePath;
        const std::wstring archiveFormat = m_archiveListing.formatName;

        PromptInput(UI::GetUiString(UI::UiString::TitleRename, m_uiLanguage), UI::GetUiString(UI::UiString::HintEnterNewName, m_uiLanguage), currentName,
            [this, oldPath, currentName, inArchive, archivePath, archiveFormat](bool ok, std::wstring newName)
        {
            if (!ok)
            {
                return;
            }
            newName = TrimText(newName);
            if (newName.empty() || newName == currentName)
            {
                return;
            }
            if (newName.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos)
            {
                ShowInfo(L"Rename", L"The name contains characters that are not allowed:\n" + newName);
                return;
            }
            if (inArchive)
            {
                const std::wstring parent = UI::GetParentPath(oldPath);
                const std::wstring newInner = parent.empty() ? newName : parent + L"\\" + newName;
                Core::UpdateRequest request;
                request.archivePath = archivePath;
                request.action = Core::UpdateAction::Rename;
                request.renames.push_back({ oldPath, newInner });
                request.compress.format = archiveFormat;
                StartUpdate(std::move(request), true);
            }
            else
            {
                const std::wstring parent = UI::GetParentPath(oldPath);
                const std::wstring target = UI::JoinPath(parent, newName);
                if (Core::PathExists(target))
                {
                    ShowInfo(L"Rename", L"An item with this name already exists:\n" + target);
                    return;
                }
                if (!::MoveFileW(oldPath.c_str(), target.c_str()))
                {
                    ShowInfo(L"Rename", L"Cannot rename the item. Windows error: " + std::to_wstring(::GetLastError()));
                    return;
                }
                NavigateLocal(m_location.path, false);
                StatusText().Text(H(L"Renamed to " + newName));
            }
        });
    }

    void MainWindow::OnMenuDeleteClick(IInspectable const&, RoutedEventArgs const&)
    {
        DeleteSelected();
    }

    void MainWindow::DeleteSelected()
    {
        const auto selected = SelectedItems();
        if (selected.empty())
        {
            return;
        }
        if (m_inArchive)
        {
            std::vector<std::wstring> items;
            for (const auto& item : selected)
            {
                items.push_back(ToStd(item.FullPath()));
            }
            const std::wstring text = items.size() == 1
                ? (L"Delete \"" + ToStd(selected[0].Name()) + L"\" from the archive?")
                : (L"Delete the " + std::to_wstring(items.size()) + L" selected items from the archive?");
            if (!ConfirmMessage(text, L"7zip-WinUI"))
            {
                return;
            }
            Core::UpdateRequest request;
            request.archivePath = m_archivePath;
            request.action = Core::UpdateAction::Delete;
            request.items = std::move(items);
            request.wildcardItems = false;
            request.compress.format = m_archiveListing.formatName;
            StartUpdate(std::move(request), true);
        }
        else
        {
            const std::wstring text = selected.size() == 1
                ? (L"Delete \"" + ToStd(selected[0].Name()) + L"\"?")
                : (L"Delete the " + std::to_wstring(selected.size()) + L" selected items?");
            if (!ConfirmMessage(text, L"7zip-WinUI"))
            {
                return;
            }
            int failed = 0;
            for (const auto& item : selected)
            {
                if (!DeletePathRecursive(ToStd(item.FullPath())))
                {
                    ++failed;
                }
            }
            NavigateLocal(m_location.path, false);
            if (failed > 0)
            {
                ShowInfo(L"Delete", std::to_wstring(failed) + L" item(s) could not be deleted.");
            }
            else
            {
                StatusText().Text(L"Deleted");
            }
        }
    }

    void MainWindow::OnCopyClick(IInspectable const&, RoutedEventArgs const&)
    {
        CopySelected(false);
    }

    void MainWindow::OnCutClick(IInspectable const&, RoutedEventArgs const&)
    {
        CopySelected(true);
    }

    void MainWindow::CopySelected(bool cut)
    {
        const auto selected = SelectedItems();
        if (selected.empty())
        {
            return;
        }
        if (cut && m_inArchive)
        {
            StatusText().Text(L"Cut is not available inside an archive");
            return;
        }
        m_clipboard.entries.clear();
        for (const auto& item : selected)
        {
            ClipboardEntry entry;
            if (m_inArchive)
            {
                entry.archivePath = m_archivePath;
                entry.innerPath = ToStd(item.FullPath());
            }
            else
            {
                entry.innerPath = ToStd(item.FullPath());
            }
            m_clipboard.entries.push_back(std::move(entry));
        }
        m_clipboard.cut = cut;
        StatusText().Text(H((cut ? L"Cut " : L"Copied ") + std::to_wstring(m_clipboard.entries.size()) + (m_clipboard.entries.size() == 1 ? L" item" : L" items")));
    }

    void MainWindow::OnPasteClick(IInspectable const&, RoutedEventArgs const&)
    {
        PasteIntoCurrent();
    }

    bool MainWindow::PasteLocalItem(const std::wstring& sourcePath, const std::wstring& targetDir, bool move, std::wstring& resultPath)
    {
        const std::wstring source = MakeFullPath(sourcePath);
        const std::wstring target = MakeFullPath(targetDir);
        if (EqualsNoCase(source, target))
        {
            resultPath = target;
            return true;
        }
        const std::wstring name = UI::GetLeafName(source);
        std::wstring destination = UI::JoinPath(target, name);
        if (EqualsNoCase(MakeFullPath(destination), source))
        {
            resultPath = destination;
            return true;
        }
        if (Core::PathExists(destination))
        {
            std::wstring base = name;
            std::wstring extension;
            const size_t dot = name.find_last_of(L'.');
            if (dot != std::wstring::npos && dot > 0)
            {
                base = name.substr(0, dot);
                extension = name.substr(dot);
            }
            bool found = false;
            for (int i = 2; i < 10000; ++i)
            {
                const std::wstring candidate = UI::JoinPath(target, base + L" (" + std::to_wstring(i) + L")" + extension);
                if (!Core::PathExists(candidate))
                {
                    destination = candidate;
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                return false;
            }
        }

        const bool isDir = Core::IsDirectory(source);
        if (isDir)
        {
            if (move && ::MoveFileExW(source.c_str(), destination.c_str(), 0))
            {
                resultPath = destination;
                return true;
            }
            if (!CopyDirectoryRecursive(source, destination))
            {
                return false;
            }
            if (move)
            {
                DeletePathRecursive(source);
            }
        }
        else
        {
            if (move)
            {
                if (!::MoveFileExW(source.c_str(), destination.c_str(), 0))
                {
                    if (!::CopyFileW(source.c_str(), destination.c_str(), FALSE))
                    {
                        return false;
                    }
                    ::SetFileAttributesW(source.c_str(), FILE_ATTRIBUTE_NORMAL);
                    ::DeleteFileW(source.c_str());
                }
            }
            else
            {
                if (!::CopyFileW(source.c_str(), destination.c_str(), FALSE))
                {
                    return false;
                }
            }
        }
        resultPath = destination;
        return true;
    }

    void MainWindow::PasteIntoCurrent()
    {
        if (m_clipboard.entries.empty())
        {
            return;
        }
        if (m_extractActive || m_updateActive)
        {
            StatusText().Text(L"Another operation is already running");
            return;
        }

        if (m_inArchive)
        {
            std::vector<std::wstring> localPaths;
            for (const auto& entry : m_clipboard.entries)
            {
                if (!entry.archivePath.empty())
                {
                    StatusText().Text(L"Pasting archive items into an archive is not supported yet");
                    return;
                }
                localPaths.push_back(entry.innerPath);
            }
            Core::UpdateRequest request;
            request.archivePath = m_archivePath;
            request.action = Core::UpdateAction::Add;
            request.items = std::move(localPaths);
            request.deleteAfterCompressing = m_clipboard.cut;
            request.compress.format = m_archiveListing.formatName;
            const bool cut = m_clipboard.cut;
            if (cut)
            {
                m_clipboard.entries.clear();
            }
            StartUpdate(std::move(request), true);
            return;
        }

        // Local folder target.
        bool hasArchiveEntries = false;
        bool hasLocalEntries = false;
        for (const auto& entry : m_clipboard.entries)
        {
            if (entry.archivePath.empty()) hasLocalEntries = true;
            else hasArchiveEntries = true;
        }

        if (hasArchiveEntries)
        {
            const std::wstring archivePath = m_clipboard.entries.front().archivePath;
            std::vector<std::wstring> innerItems;
            for (const auto& entry : m_clipboard.entries)
            {
                if (!EqualsNoCase(entry.archivePath, archivePath))
                {
                    StatusText().Text(L"Paste items from one archive at a time");
                    return;
                }
                innerItems.push_back(entry.innerPath);
            }
            StartExtractionFrom(archivePath, std::move(innerItems), m_location.path, false, archivePath == m_archivePath ? m_archivePassword : L"");
            return;
        }

        if (hasLocalEntries)
        {
            const bool move = m_clipboard.cut;
            int failed = 0;
            for (const auto& entry : m_clipboard.entries)
            {
                std::wstring result;
                if (!PasteLocalItem(entry.innerPath, m_location.path, move, result))
                {
                    ++failed;
                }
            }
            if (move && failed == 0)
            {
                m_clipboard.entries.clear();
                m_clipboard.cut = false;
            }
            NavigateLocal(m_location.path, false);
            if (failed > 0)
            {
                ShowInfo(L"Paste", std::to_wstring(failed) + L" item(s) could not be pasted.");
            }
            else
            {
                StatusText().Text(move ? L"Moved items" : L"Pasted items");
            }
        }
    }

    // ---- archive update execution ----

    void MainWindow::ShowUpdateOverlay(const std::wstring& title, const std::wstring& subtitle, const std::wstring& archivePath)
    {
        ProgressTitle().Text(H(title));
        ProgressItem().Text(H(archivePath));
        ProgressBar().IsIndeterminate(true);
        ProgressBar().Value(0);
        ProgressStatus().Text(H(subtitle));
        ProgressMessage().Text(L"");
        ProgressMessage().Visibility(Visibility::Collapsed);
        CancelProgressButton().IsEnabled(true);
        CancelProgressButton().Visibility(Visibility::Visible);
        CloseProgressButton().Visibility(Visibility::Collapsed);
        OpenFolderButton().Visibility(Visibility::Collapsed);
        ProgressOverlay().Visibility(Visibility::Visible);
        if (!m_taskbarHwndReady) InitializeTaskbar();
        m_taskbar.SetIndeterminate();
    }

    void MainWindow::StartUpdate(Core::UpdateRequest request, bool reloadArchiveAfter)
    {
        if (m_updateActive || m_extractActive || m_update.IsRunning() || m_extract.IsRunning())
        {
            StatusText().Text(L"Another operation is already running");
            return;
        }
        m_updateActive = true;
        m_updateAction = request.action;
        m_updateArchivePath = request.archivePath;
        m_updateReloadArchive = reloadArchiveAfter;
        m_updateOutputDir = UI::GetParentPath(request.archivePath);
        m_extractOutputDir = m_updateOutputDir;
        m_updateMessages.clear();

        std::wstring title = L"Updating archive";
        switch (request.action)
        {
        case Core::UpdateAction::Add: title = L"Adding to archive"; break;
        case Core::UpdateAction::Update: title = L"Updating archive"; break;
        case Core::UpdateAction::Delete: title = L"Deleting items"; break;
        case Core::UpdateAction::Rename: title = L"Renaming items"; break;
        }
        ShowUpdateOverlay(title, L"Preparing...", request.archivePath);

        auto alive = m_alive;
        auto dispatcher = m_dispatcher;

        Core::UpdateCallbacks callbacks;
        callbacks.getPassword = [this, alive](std::wstring& outPassword, bool previousFailed) -> bool
        {
            if (!alive->load())
            {
                return false;
            }
            return PromptPasswordBlocking(previousFailed, outPassword);
        };
        callbacks.onProgress = [this, alive, dispatcher](const Core::UpdateProgress& progress)
        {
            dispatcher.TryEnqueue([this, alive, progress]()
            {
                if (!alive->load())
                {
                    return;
                }
                OnUpdateProgress(progress);
            });
        };
        callbacks.onMessage = [this, alive, dispatcher](const std::wstring& message)
        {
            dispatcher.TryEnqueue([this, alive, message]()
            {
                if (!alive->load())
                {
                    return;
                }
                if (m_updateMessages.size() < 50)
                {
                    m_updateMessages.push_back(message);
                }
                std::wstring text;
                for (const auto& item : m_updateMessages)
                {
                    if (!text.empty())
                    {
                        text += L"\n";
                    }
                    text += item;
                }
                ProgressMessage().Text(H(text));
                ProgressMessage().Visibility(Visibility::Visible);
            });
        };

        m_update.Start(std::move(request), std::move(callbacks),
            [this, alive, dispatcher](const Core::UpdateResult& result)
            {
                dispatcher.TryEnqueue([this, alive, result]()
                {
                    if (!alive->load())
                    {
                        return;
                    }
                    OnUpdateDone(result);
                });
            });
    }

    void MainWindow::OnUpdateProgress(const Core::UpdateProgress& progress)
    {
        if (!m_updateActive)
        {
            return;
        }
        if (!progress.phase.empty())
        {
            ProgressTitle().Text(H(progress.phase));
        }
        if (!progress.currentItem.empty())
        {
            ProgressItem().Text(H(progress.currentItem));
        }
        if (progress.totalBytes > 0)
        {
            ProgressBar().IsIndeterminate(false);
            const double percent = 100.0 * static_cast<double>(progress.completedBytes) / static_cast<double>(progress.totalBytes);
            ProgressBar().Value((std::min)(100.0, (std::max)(0.0, percent)));
            m_taskbar.SetProgress(progress.completedBytes, progress.totalBytes);
            std::wstring status = UI::FormatByteSize(progress.completedBytes) + L" / " + UI::FormatByteSize(progress.totalBytes);
            const std::wstring percentText = UI::FormatPercent(progress.completedBytes, progress.totalBytes);
            if (!percentText.empty())
            {
                status += L"  (" + percentText + L")";
            }
            ProgressStatus().Text(H(status));
        }
        else
        {
            ProgressBar().IsIndeterminate(true);
            m_taskbar.SetIndeterminate();
            ProgressStatus().Text(H(progress.phase));
        }
    }

    void MainWindow::OnUpdateDone(const Core::UpdateResult& result)
    {
        m_updateActive = false;
        m_taskbar.Clear();
        CancelProgressButton().Visibility(Visibility::Collapsed);
        CloseProgressButton().Visibility(Visibility::Visible);
        ProgressBar().IsIndeterminate(false);

        if (result.ok)
        {
            ProgressBar().Value(100);
            ProgressTitle().Text(L"Completed");
            ProgressItem().Text(L"");
            std::wstring status;
            switch (m_updateAction)
            {
            case Core::UpdateAction::Add:
            case Core::UpdateAction::Update:
                status = L"Operation completed successfully.  Added: " + std::to_wstring(result.added) + L", updated: " + std::to_wstring(result.updated);
                if (result.archiveSize > 0)
                {
                    status += L", archive size: " + UI::FormatByteSize(result.archiveSize);
                }
                if (result.numVolumes > 1)
                {
                    status += L", volumes: " + std::to_wstring(result.numVolumes);
                }
                status += L".";
                break;
            case Core::UpdateAction::Delete:
                status = L"Deleted " + std::to_wstring(result.deleted) + L" item(s) from the archive.";
                break;
            case Core::UpdateAction::Rename:
                status = L"Renamed successfully.";
                break;
            }
            if (result.errors > 0)
            {
                status += L" Warnings: " + std::to_wstring(result.errors) + L".";
            }
            ProgressStatus().Text(H(status));
            OpenFolderButton().Visibility((!m_updateOutputDir.empty() && Core::IsDirectory(m_updateOutputDir)) ? Visibility::Visible : Visibility::Collapsed);
        }
        else if (result.canceled)
        {
            ProgressTitle().Text(L"Canceled");
            ProgressStatus().Text(L"Operation canceled by user.");
        }
        else
        {
            ProgressTitle().Text(L"Failed");
            std::wstring status = L"Operation failed (" + UI::FormatExitCode(result.exitCode) + L"): " + result.errorMessage;
            ProgressStatus().Text(H(status));
            if (m_updateMessages.empty() && !result.errorMessage.empty())
            {
                ProgressMessage().Text(H(result.errorMessage));
                ProgressMessage().Visibility(Visibility::Visible);
            }
        }

        if (!result.canceled)
        {
            const std::wstring toastTitle = UI::GetUiString(result.ok ? UI::UiString::TitleAddToArchive : UI::UiString::StatusFailed, m_uiLanguage);
            ShowToastNotification(toastTitle, result.ok ? L"" : result.errorMessage);
        }
        if (result.ok && m_updateReloadArchive && m_inArchive)
        {
            OpenArchiveAsync(m_archivePath, m_location.innerPath, false, false);
        }
        else if (result.ok && !m_inArchive && (m_updateAction == Core::UpdateAction::Add || m_updateAction == Core::UpdateAction::Update))
        {
            NavigateLocal(m_location.path, false);
        }
    }

    // ------------------------------------------------------------------
    // Phase 3: About dialog
    // ------------------------------------------------------------------

    void MainWindow::OnAboutClick(IInspectable const&, RoutedEventArgs const&)
    {
        auto T = [this](UI::UiString id) { return UI::GetUiString(id, m_uiLanguage); };
        const bool zh = (m_uiLanguage == UI::UiLanguage::Chinese);
        std::wstring text = UI::GetAboutText();
        text += L"\n";
        text += T(UI::UiString::AboutSubtitle) + L"\n\n";
        text += (zh ? L"7-Zip 核心版本: " : L"7-Zip core version: ") + Core::Get7ZipVersion() + L"\n";
        text += (zh ? L"架构: x64\n" : L"Architecture: x64\n");
        text += L"UI: WinUI 3 / Windows App SDK 2.7.2 / C++/WinRT\n\n";
        text += T(UI::UiString::AboutDescription) + L"\n\n";
        text += T(UI::UiString::AboutLicense);
        ShowInfo(T(UI::UiString::AboutTitle), text);
    }

    // ------------------------------------------------------------------
    // Phase 5: settings, theme, localization, shortcuts, taskbar, jump list
    // ------------------------------------------------------------------

    void MainWindow::LoadSettings()
    {
        if (!m_settingsPath.empty())
        {
            UI::LoadSettingsFile(m_settingsPath, m_settings);
        }
        UI::NormalizeSettings(m_settings);
    }

    void MainWindow::SaveSettings()
    {
        if (m_settingsPath.empty())
        {
            return;
        }
        try
        {
            const auto size = this->AppWindow().Size();
            if (size.Width >= 640 && size.Height >= 420)
            {
                m_settings.windowWidth = size.Width;
                m_settings.windowHeight = size.Height;
            }
        }
        catch (...)
        {
        }
        m_settings.sortColumn = m_sortColumn;
        m_settings.sortAscending = m_sortAscending;
        UI::NormalizeSettings(m_settings);
        UI::SaveSettingsFile(m_settingsPath, m_settings);
    }

    void MainWindow::ApplySettingsToUi()
    {
        m_sortColumn = m_settings.sortColumn;
        m_sortAscending = m_settings.sortAscending;
        m_uiLanguage = UI::ResolveUiLanguage(m_settings.language);
        ApplyTheme();
        ApplyLanguage();
        RebuildView();
    }

    void MainWindow::ApplyBackdrop()
    {
        try
        {
            this->SystemBackdrop(winrt::Microsoft::UI::Xaml::Media::MicaBackdrop());
        }
        catch (...)
        {
        }
    }

    void MainWindow::ApplyTheme()
    {
        ElementTheme theme = ElementTheme::Default;
        if (m_settings.theme == UI::ThemeMode::Light)
        {
            theme = ElementTheme::Light;
        }
        else if (m_settings.theme == UI::ThemeMode::Dark)
        {
            theme = ElementTheme::Dark;
        }
        RootGrid().RequestedTheme(theme);
    }

    void MainWindow::ApplyWindowSizeFromSettings()
    {
        try
        {
            winrt::Windows::Graphics::SizeInt32 size{};
            size.Width = m_settings.windowWidth;
            size.Height = m_settings.windowHeight;
            this->AppWindow().Resize(size);
        }
        catch (...)
        {
        }
    }

    void MainWindow::CenterWindowOnScreen()
    {
        try
        {
            const auto appWindow = this->AppWindow();
            const auto displayArea = winrt::Microsoft::UI::Windowing::DisplayArea::GetFromWindowId(
                appWindow.Id(), winrt::Microsoft::UI::Windowing::DisplayAreaFallback::Primary);
            if (!displayArea)
            {
                return;
            }
            const auto workArea = displayArea.WorkArea();
            const auto size = appWindow.Size();
            const std::int32_t x = workArea.X + (workArea.Width - size.Width) / 2;
            const std::int32_t y = workArea.Y + (workArea.Height - size.Height) / 2;
            appWindow.Move(winrt::Windows::Graphics::PointInt32{ x, y });
        }
        catch (...)
        {
        }
    }

    void MainWindow::InitializeTaskbar()
    {
        try
        {
            using PfnGetWindowFromWindowId = HRESULT(STDAPICALLTYPE*)(std::uint64_t windowId, HWND* hwnd);
            HMODULE udk = ::GetModuleHandleW(L"Microsoft.Internal.FrameworkUdk.dll");
            if (udk == nullptr)
            {
                udk = ::LoadLibraryW(L"Microsoft.Internal.FrameworkUdk.dll");
            }
            if (udk == nullptr)
            {
                return;
            }
            const auto getWindow = reinterpret_cast<PfnGetWindowFromWindowId>(::GetProcAddress(udk, "Windowing_GetWindowFromWindowId"));
            if (getWindow == nullptr)
            {
                return;
            }
            HWND hwnd = nullptr;
            if (SUCCEEDED(getWindow(this->AppWindow().Id().Value, &hwnd)) && hwnd != nullptr)
            {
                m_taskbar.SetWindow(hwnd);
                m_taskbarHwndReady = true;
            }
        }
        catch (...)
        {
        }
    }

    std::wstring MainWindow::LocalizedExtractToTitle(const std::wstring& name) const
    {
        return (m_uiLanguage == UI::UiLanguage::Chinese ? std::wstring(L"解压到 \"") : std::wstring(L"Extract to \"")) + name + L"\\\"";
    }

    std::wstring MainWindow::LocalizedItemCount(size_t count) const
    {
        return UI::FormatCount(count) + L" " + UI::GetUiString(count == 1 ? UI::UiString::ItemSelected : UI::UiString::ItemsSelected, m_uiLanguage);
    }

    void MainWindow::ApplyLanguage()
    {
        m_uiLanguage = UI::ResolveUiLanguage(m_settings.language);
        auto T = [this](UI::UiString id) { return UI::GetUiString(id, m_uiLanguage); };
        auto setTip = [](auto const& element, const std::wstring& text)
        {
            ToolTipService::SetToolTip(element, winrt::box_value(H(text)));
        };
        auto setName = [](auto const& element, const std::wstring& text)
        {
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(element, H(text));
        };

        setTip(BackButton(), T(UI::UiString::TooltipBack));
        setName(BackButton(), T(UI::UiString::TooltipBack));
        setTip(ForwardButton(), T(UI::UiString::TooltipForward));
        setName(ForwardButton(), T(UI::UiString::TooltipForward));
        setTip(UpButton(), T(UI::UiString::TooltipUp));
        setName(UpButton(), T(UI::UiString::TooltipUp));
        setTip(RefreshButton(), T(UI::UiString::TooltipRefresh));
        setName(RefreshButton(), T(UI::UiString::TooltipRefresh));
        setTip(ExtractButton(), T(UI::UiString::TooltipExtract));
        setName(ExtractButton(), T(UI::UiString::TooltipExtract));
        ExtractButtonText().Text(H(T(UI::UiString::ButtonExtract)));
        setTip(TestButton(), T(UI::UiString::TooltipTest));
        setName(TestButton(), T(UI::UiString::TooltipTest));
        TestButtonText().Text(H(T(UI::UiString::ButtonTest)));
        setTip(AddButton(), T(UI::UiString::TooltipAdd));
        setName(AddButton(), T(UI::UiString::TooltipAdd));
        AddButtonText().Text(H(T(UI::UiString::ButtonAdd)));
        setTip(AboutButton(), T(UI::UiString::TooltipAbout));
        setName(AboutButton(), T(UI::UiString::TooltipAbout));
        setTip(SettingsButton(), T(UI::UiString::TooltipSettings));
        setName(SettingsButton(), T(UI::UiString::TooltipSettings));

        AddressBox().PlaceholderText(H(T(UI::UiString::PlaceholderPath)));
        setName(AddressBox(), T(UI::UiString::PlaceholderPath));
        DrivesCombo().PlaceholderText(H(T(UI::UiString::PlaceholderDrives)));
        setName(DrivesCombo(), T(UI::UiString::PlaceholderDrives));
        FilterBox().PlaceholderText(H(T(UI::UiString::PlaceholderFilter)));
        setName(FilterBox(), T(UI::UiString::PlaceholderFilter));
        setName(FileList(), m_uiLanguage == UI::UiLanguage::Chinese ? L"文件列表" : L"File list");

        OpenFolderButton().Content(winrt::box_value(H(T(UI::UiString::ButtonOpenFolder))));
        CancelProgressButton().Content(winrt::box_value(H(T(UI::UiString::ButtonCancel))));
        CloseProgressButton().Content(winrt::box_value(H(T(UI::UiString::ButtonClose))));

        PasswordTitle().Text(H(T(UI::UiString::TitlePasswordRequired)));
        PasswordInput().PlaceholderText(H(T(UI::UiString::PasswordPlaceholder)));
        PasswordOkButton().Content(winrt::box_value(H(T(UI::UiString::ButtonOk))));
        PasswordCancelButton().Content(winrt::box_value(H(T(UI::UiString::ButtonCancel))));

        OverwriteTitle().Text(H(T(UI::UiString::TitleConfirmReplace)));
        OverwriteYesButton().Content(winrt::box_value(H(T(UI::UiString::ButtonYes))));
        OverwriteYesToAllButton().Content(winrt::box_value(H(T(UI::UiString::ButtonYesToAll))));
        OverwriteAutoRenameButton().Content(winrt::box_value(H(T(UI::UiString::ButtonAutoRename))));
        OverwriteNoToAllButton().Content(winrt::box_value(H(T(UI::UiString::ButtonNoToAll))));
        OverwriteNoButton().Content(winrt::box_value(H(T(UI::UiString::ButtonNo))));
        OverwriteCancelButton().Content(winrt::box_value(H(T(UI::UiString::ButtonCancel))));

        InfoCloseButton().Content(winrt::box_value(H(T(UI::UiString::ButtonClose))));
        InputOkButton().Content(winrt::box_value(H(T(UI::UiString::ButtonOk))));
        InputCancelButton().Content(winrt::box_value(H(T(UI::UiString::ButtonCancel))));

        ApplyLanguageToCompressDialog();

        SettingsTitle().Text(H(T(UI::UiString::TitleSettings)));
        SettingsThemeLabel().Text(H(T(UI::UiString::LabelTheme)));
        SettingsLanguageLabel().Text(H(T(UI::UiString::LabelLanguage)));
        SettingsShowHiddenCheck().Content(winrt::box_value(H(T(UI::UiString::LabelShowHiddenFiles))));
        SettingsFormatLabel().Text(H(T(UI::UiString::LabelDefaultCompressFormat)));
        SettingsLevelLabel().Text(H(T(UI::UiString::LabelDefaultCompressLevel)));
        SettingsHashLabel().Text(H(T(UI::UiString::LabelDefaultHashMethods)));
        SettingsHashMethodsBox().PlaceholderText(H(T(UI::UiString::PlaceholderHashMethods)));
        SettingsOkButton().Content(winrt::box_value(H(T(UI::UiString::ButtonOk))));
        SettingsCancelButton().Content(winrt::box_value(H(T(UI::UiString::ButtonCancel))));

        {
            const int themeIdx = SettingsThemeCombo().SelectedIndex();
            SettingsThemeCombo().Items().Clear();
            SettingsThemeCombo().Items().Append(winrt::box_value(H(T(UI::UiString::ThemeSystem))));
            SettingsThemeCombo().Items().Append(winrt::box_value(H(T(UI::UiString::ThemeLight))));
            SettingsThemeCombo().Items().Append(winrt::box_value(H(T(UI::UiString::ThemeDark))));
            SettingsThemeCombo().SelectedIndex(themeIdx >= 0 && themeIdx < 3 ? themeIdx : 0);

            const int langIdx = SettingsLanguageCombo().SelectedIndex();
            SettingsLanguageCombo().Items().Clear();
            SettingsLanguageCombo().Items().Append(winrt::box_value(H(T(UI::UiString::LanguageSystem))));
            SettingsLanguageCombo().Items().Append(winrt::box_value(H(T(UI::UiString::LanguageEnglish))));
            SettingsLanguageCombo().Items().Append(winrt::box_value(H(T(UI::UiString::LanguageChinese))));
            SettingsLanguageCombo().SelectedIndex(langIdx >= 0 && langIdx < 3 ? langIdx : 0);

            const int fmtIdx = SettingsFormatCombo().SelectedIndex();
            SettingsFormatCombo().Items().Clear();
            for (const auto& format : UI::GetCompressFormats())
            {
                SettingsFormatCombo().Items().Append(winrt::box_value(H(format.displayName)));
            }
            SettingsFormatCombo().SelectedIndex(fmtIdx >= 0 && static_cast<size_t>(fmtIdx) < UI::GetCompressFormats().size() ? fmtIdx : 0);

            const int levelIdx = SettingsLevelCombo().SelectedIndex();
            SettingsLevelCombo().Items().Clear();
            for (UI::UiString id : { UI::UiString::LevelStore, UI::UiString::LevelFastest, UI::UiString::LevelFast, UI::UiString::LevelNormal, UI::UiString::LevelMaximum, UI::UiString::LevelUltra })
            {
                SettingsLevelCombo().Items().Append(winrt::box_value(H(T(id))));
            }
            SettingsLevelCombo().SelectedIndex(levelIdx >= 0 && levelIdx < 6 ? levelIdx : 3);
        }

        UpdateSortIndicators();
    }

    void MainWindow::RefreshCompressLevelAndThreadItems()
    {
        auto T = [this](UI::UiString id) { return UI::GetUiString(id, m_uiLanguage); };
        const int levelIdx = LevelCombo().SelectedIndex();
        LevelCombo().Items().Clear();
        for (UI::UiString id : { UI::UiString::LevelStore, UI::UiString::LevelFastest, UI::UiString::LevelFast, UI::UiString::LevelNormal, UI::UiString::LevelMaximum, UI::UiString::LevelUltra })
        {
            LevelCombo().Items().Append(winrt::box_value(H(T(id))));
        }
        LevelCombo().SelectedIndex(levelIdx >= 0 && levelIdx < 6 ? levelIdx : 3);

        const int threadsIdx = ThreadsCombo().SelectedIndex();
        ThreadsCombo().Items().Clear();
        ThreadsCombo().Items().Append(winrt::box_value(H(T(UI::UiString::ThreadsAuto))));
        for (const wchar_t* value : { L"1", L"2", L"4", L"8", L"16" })
        {
            ThreadsCombo().Items().Append(winrt::box_value(H(value)));
        }
        ThreadsCombo().SelectedIndex(threadsIdx >= 0 && threadsIdx < 6 ? threadsIdx : 0);
    }

    void MainWindow::ApplyLanguageToCompressDialog()
    {
        auto T = [this](UI::UiString id) { return UI::GetUiString(id, m_uiLanguage); };
        const bool zh = (m_uiLanguage == UI::UiLanguage::Chinese);
        LabelArchiveName().Text(H(T(UI::UiString::LabelArchiveName)));
        ArchiveNameBox().PlaceholderText(H(T(UI::UiString::PlaceholderArchiveName)));
        ToolTipService::SetToolTip(ArchiveBrowseButton(), winrt::box_value(H(zh ? L"浏览压缩包文件" : L"Browse for the archive file")));
        ArchiveHistoryCombo().PlaceholderText(H(zh ? L"历史记录" : L"History"));
        LabelUpdateMode().Text(H(zh ? L"更新方式(U)" : L"Update mode"));
        LabelPathMode().Text(H(zh ? L"路径模式" : L"Path mode"));
        LabelArchiveFormat().Text(H(T(UI::UiString::LabelArchiveFormat)));
        LabelCompressionLevel().Text(H(T(UI::UiString::LabelCompressionLevel)));
        LabelMethod().Text(H(T(UI::UiString::LabelMethod)));
        LabelDictionary().Text(H(T(UI::UiString::LabelDictionarySize)));
        DictionaryBox().PlaceholderText(H(T(UI::UiString::PlaceholderAuto)));
        LabelWordSize().Text(H(T(UI::UiString::LabelWordSize)));
        WordSizeBox().PlaceholderText(H(T(UI::UiString::PlaceholderAuto)));
        LabelThreads().Text(H(T(UI::UiString::LabelThreads)));
        LabelVolume().Text(H(T(UI::UiString::LabelVolumeSize)));
        VolumeBox().PlaceholderText(H(T(UI::UiString::PlaceholderSingleFile)));
        LabelSolidSize().Text(H(zh ? L"固实数据大小" : L"Solid block size"));
        LabelMemUse().Text(H(zh ? L"内存使用限制" : L"Memory usage limit"));
        LabelEncryptAlgo().Text(H(zh ? L"加密算法" : L"Encryption method"));
        SolidCheck().Content(winrt::box_value(H(T(UI::UiString::LabelSolidBlock))));
        EncryptCheck().Content(winrt::box_value(H(T(UI::UiString::LabelEncryptWithPassword))));
        PasswordBox().PlaceholderText(H(T(UI::UiString::PasswordPlaceholder)));
        PasswordConfirmBox().PlaceholderText(H(T(UI::UiString::PasswordConfirmPlaceholder)));
        HeaderEncCheck().Content(winrt::box_value(H(T(UI::UiString::LabelEncryptHeaders))));
        ShowPasswordCheck().Content(winrt::box_value(H(zh ? L"显示密码(S)" : L"Show password")));
        SfxCheck().Content(winrt::box_value(H(zh ? L"创建自解压程序(X)" : L"Create SFX archive")));
        SharedFilesCheck().Content(winrt::box_value(H(zh ? L"压缩共享文件" : L"Compress shared files")));
        DeleteSourceCheck().Content(winrt::box_value(H(zh ? L"操作完成后删除源文件" : L"Delete files after compression")));
        LabelAdvanced().Text(H(T(UI::UiString::LabelAdvancedParams)));
        AdvancedBox().PlaceholderText(H(T(UI::UiString::PlaceholderAdvancedParams)));
        CompressOptionsButton().Content(winrt::box_value(H(zh ? L"选项" : L"Options")));
        CompressHelpButton().Content(winrt::box_value(H(zh ? L"帮助" : L"Help")));
        CompressOkButton().Content(winrt::box_value(H(T(UI::UiString::ButtonOk))));
        CompressCancelButton().Content(winrt::box_value(H(T(UI::UiString::ButtonCancel))));

        CompressOptionsTitle().Text(H(zh ? L"选项" : L"Options"));
        CompressOptionsNtfsLabel().Text(H(L"NTFS"));
        CompressOptSymLinksCheck().Content(winrt::box_value(H(zh ? L"保存符号链接" : L"Store symbolic links")));
        CompressOptHardLinksCheck().Content(winrt::box_value(H(zh ? L"保存硬链接" : L"Store hard links")));
        CompressOptAltStreamsCheck().Content(winrt::box_value(H(zh ? L"保存交替数据流" : L"Store alternate data streams")));
        CompressOptSecurityCheck().Content(winrt::box_value(H(zh ? L"保存文件安全设置" : L"Store file security")));
        CompressOptionsTimeLabel().Text(H(zh ? L"时间" : L"Time"));
        CompressOptSetArcMTimeCheck().Content(winrt::box_value(H(zh ? L"设置压缩包时间为当前文件时间" : L"Set archive time to latest file time")));
        CompressOptPreserveATimeCheck().Content(winrt::box_value(H(zh ? L"不更改源文件最后访问时间" : L"Do not change source files last access time")));
        CompressOptionsOkButton().Content(winrt::box_value(H(T(UI::UiString::ButtonOk))));
        CompressOptionsCancelButton().Content(winrt::box_value(H(T(UI::UiString::ButtonCancel))));
        CompressHelpTitle().Text(H(zh ? L"添加到压缩包 - 帮助" : L"Add to Archive - Help"));
        CompressHelpCloseButton().Content(winrt::box_value(H(T(UI::UiString::ButtonClose))));
        CompressHelpText().Text(H(zh
            ? L"添加到压缩包\n\n"
              L"• 压缩包 / 压缩格式：选择输出文件与归档格式（7z、zip、tar、gzip、bzip2、xz）。\n"
              L"• 更新方式：添加并替换文件、更新并添加文件、只刷新已存在的文件、同步压缩包内容。\n"
              L"• 路径模式：相对路径（默认）、完整路径（保留盘符与目录结构）、绝对路径。\n"
              L"• 压缩等级 / 压缩方法 / 字典大小 / 单词大小：按所选格式提供的编码器与参数。\n"
              L"• 固实数据大小 / CPU 线程数：7z 固实块大小与并发线程数。\n"
              L"• 压缩所需内存 / 解压所需内存：根据当前设置估算；内存使用限制控制压缩时可占用的内存比例（默认 80%）。\n"
              L"• 分卷大小：把归档拆分为多个分卷，例如 10m、700m。\n"
              L"• 参数：直接附加 7-Zip 方法参数（-m），如 fb=64 mc=24。\n"
              L"• 加密：设置密码后启用加密；zip 可选 ZipCrypto 或 AES-256，7z 可同时加密文件名。\n"
              L"• 创建自解压程序：生成可由 7z.sfx 启动的 .exe 归档（需要 7z.sfx）。\n"
              L"• 压缩共享文件 / 操作完成后删除源文件：对应 -ssw / -sdel。\n"
              L"• “选项”按钮：配置 NTFS 属性保存与时间戳选项。"
            : L"Add to Archive\n\n"
              L"• Archive / Archive format: output file and archive format (7z, zip, tar, gzip, bzip2, xz).\n"
              L"• Update mode: add and replace files, update and add files, freshen existing files, sync archive contents.\n"
              L"• Path mode: relative paths (default), full paths (keep drive and folders), absolute paths.\n"
              L"• Level / Method / Dictionary / Word size: codec and parameters provided by the selected format.\n"
              L"• Solid block size / Threads: 7z solid block size and worker thread count.\n"
              L"• Compress / Decompress memory: estimated from the current settings; the memory usage limit caps compression memory (default 80%).\n"
              L"• Split to volumes: split the archive into volumes such as 10m or 700m.\n"
              L"• Parameters: raw 7-Zip -m method properties, e.g. fb=64 mc=24.\n"
              L"• Encryption: a password enables encryption; zip supports ZipCrypto or AES-256, 7z can also encrypt file names.\n"
              L"• Create SFX archive: produces an .exe archive started by 7z.sfx (requires 7z.sfx).\n"
              L"• Compress shared files / Delete files after compression: -ssw / -sdel.\n"
              L"• Options: NTFS attributes and timestamp options."));

        RefreshCompressLocalizedLists();
        if (CompressOverlay().Visibility() == Visibility::Visible)
        {
            const int levelIdx = LevelCombo().SelectedIndex();
            const int threadsIdx = ThreadsCombo().SelectedIndex();
            RefreshCompressLevelAndThreadItems();
            LevelCombo().SelectedIndex(levelIdx);
            ThreadsCombo().SelectedIndex(threadsIdx);
            RefreshCompressFormatUi(false);
            UpdateCompressMemoryEstimate();
        }
    }

    void MainWindow::SetupKeyboardAccelerators()
    {
        auto add = [this](winrt::Microsoft::UI::Xaml::UIElement const& target, winrt::Windows::System::VirtualKey key, winrt::Windows::System::VirtualKeyModifiers modifiers, std::function<void()> action)
        {
            KeyboardAccelerator accelerator;
            accelerator.Key(key);
            accelerator.Modifiers(modifiers);
            accelerator.Invoked([action](KeyboardAccelerator const&, KeyboardAcceleratorInvokedEventArgs const& args)
            {
                action();
                args.Handled(true);
            });
            target.KeyboardAccelerators().Append(accelerator);
        };

        using VK = winrt::Windows::System::VirtualKey;
        using Mod = winrt::Windows::System::VirtualKeyModifiers;
        add(RootGrid(), VK::F5, Mod::None, [this]() { OnRefreshClick(nullptr, nullptr); });
        add(RootGrid(), VK::L, Mod::Control, [this]() { AddressBox().Focus(FocusState::Programmatic); });
        add(RootGrid(), VK::F, Mod::Control, [this]()
        {
            FilterBox().Focus(FocusState::Programmatic);
            FilterBox().SelectAll();
        });
        add(RootGrid(), VK::Left, Mod::Menu, [this]()
        {
            if (BackButton().IsEnabled()) OnBackClick(nullptr, nullptr);
        });
        add(RootGrid(), VK::Right, Mod::Menu, [this]()
        {
            if (ForwardButton().IsEnabled()) OnForwardClick(nullptr, nullptr);
        });
        add(RootGrid(), VK::Up, Mod::Menu, [this]() { NavigateUp(); });
        add(RootGrid(), VK::N, Mod::Control, [this]() { CreateFolderOrFile(false); });
        add(RootGrid(), VK::F7, Mod::None, [this]() { CreateFolderOrFile(true); });
        add(RootGrid(), VK::E, Mod::Control, [this]()
        {
            if (m_inArchive && ExtractButton().IsEnabled()) PickFolderAndExtractAsync();
        });

        add(FileList(), VK::Enter, Mod::None, [this]() { OpenItem(SelectedItem()); });
        add(FileList(), VK::Enter, Mod::Shift, [this]()
        {
            if (const auto item = SelectedItem(); item && !m_inArchive)
            {
                OpenItemOutside(item, false);
            }
        });
        add(FileList(), VK::PageDown, Mod::Control, [this]()
        {
            const auto item = SelectedItem();
            if (!item)
            {
                return;
            }
            const std::wstring path = ToStd(item.FullPath());
            if (m_inArchive)
            {
                if (item.IsDirectory())
                {
                    NavigateArchiveInner(path, true);
                }
            }
            else if (item.IsDirectory())
            {
                NavigateLocal(path, true);
            }
            else if (IsArchiveCandidatePath(path))
            {
                OpenArchiveAsync(path, L"", true, false);
            }
        });
        add(FileList(), VK::Delete, Mod::None, [this]() { DeleteSelected(); });
        add(FileList(), VK::F2, Mod::None, [this]() { BeginRename(); });
        add(FileList(), VK::F3, Mod::None, [this]()
        {
            if (const auto item = SelectedItem(); item && !item.IsDirectory() && !m_inArchive)
            {
                OpenItemOutside(item, false);
            }
        });
        add(FileList(), VK::F4, Mod::None, [this]()
        {
            if (const auto item = SelectedItem(); item && !item.IsDirectory() && !m_inArchive)
            {
                OpenItemOutside(item, true);
            }
        });
        add(FileList(), VK::C, Mod::Control, [this]() { CopySelected(false); });
        add(FileList(), VK::X, Mod::Control, [this]() { CopySelected(true); });
        add(FileList(), VK::V, Mod::Control, [this]() { PasteIntoCurrent(); });
        add(FileList(), VK::A, Mod::Control, [this]() { FileList().SelectAll(); });
    }

    void MainWindow::AddRecentFileAndSave(const std::wstring& path)
    {
        if (path.empty())
        {
            return;
        }
        UI::AddRecentFile(m_settings, path);
        SaveSettings();
    }

    winrt::fire_and_forget MainWindow::UpdateJumpListAsync()
    {
        auto lifetime = get_strong();
        try
        {
            auto jumpList = co_await winrt::Windows::UI::StartScreen::JumpList::LoadCurrentAsync();
            jumpList.SystemGroupKind(winrt::Windows::UI::StartScreen::JumpListSystemGroupKind::None);
            auto items = jumpList.Items();
            items.Clear();
            const std::wstring groupName = (m_uiLanguage == UI::UiLanguage::Chinese) ? L"最近打开" : L"Recent";
            size_t added = 0;
            for (const auto& path : m_settings.recentFiles)
            {
                if (added >= 10)
                {
                    break;
                }
                if (path.empty())
                {
                    continue;
                }
                auto item = winrt::Windows::UI::StartScreen::JumpListItem::CreateWithArguments(H(L"--open \"" + path + L"\""), H(UI::GetLeafName(path)));
                item.Description(H(path));
                item.GroupName(H(groupName));
                items.Append(item);
                ++added;
            }
            if (added > 0)
            {
                co_await jumpList.SaveAsync();
            }
        }
        catch (...)
        {
        }
    }

    void MainWindow::OnSettingsClick(IInspectable const&, RoutedEventArgs const&)
    {
        m_applyingSettings = true;
        SettingsShowHiddenCheck().IsChecked(m_settings.showHiddenFiles);
        SettingsThemeCombo().SelectedIndex(static_cast<int32_t>(m_settings.theme));
        SettingsLanguageCombo().SelectedIndex(static_cast<int32_t>(m_settings.language));
        int formatIndex = 0;
        const auto& formats = UI::GetCompressFormats();
        for (size_t i = 0; i < formats.size(); ++i)
        {
            if (EqualsNoCase(formats[i].id, m_settings.compressFormat))
            {
                formatIndex = static_cast<int>(i);
                break;
            }
        }
        SettingsFormatCombo().SelectedIndex(formatIndex);
        static const int kLevels[] = { 0, 1, 3, 5, 7, 9 };
        int levelIndex = 3;
        for (int i = 0; i < 6; ++i)
        {
            if (kLevels[i] == m_settings.compressLevel)
            {
                levelIndex = i;
                break;
            }
        }
        SettingsLevelCombo().SelectedIndex(levelIndex);
        SettingsHashMethodsBox().Text(H(m_settings.hashMethods));
        m_applyingSettings = false;
        SettingsOverlay().Visibility(Visibility::Visible);
    }

    void MainWindow::OnSettingsOkClick(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_applyingSettings)
        {
            const int themeIndex = SettingsThemeCombo().SelectedIndex();
            m_settings.theme = static_cast<UI::ThemeMode>(themeIndex >= 0 && themeIndex < 3 ? themeIndex : 0);
            const int languageIndex = SettingsLanguageCombo().SelectedIndex();
            m_settings.language = static_cast<UI::LanguageMode>(languageIndex >= 0 && languageIndex < 3 ? languageIndex : 0);
            m_settings.showHiddenFiles = SettingsShowHiddenCheck().IsChecked() != nullptr && SettingsShowHiddenCheck().IsChecked().Value();

            const auto& formats = UI::GetCompressFormats();
            const int formatIndex = SettingsFormatCombo().SelectedIndex();
            if (formatIndex >= 0 && static_cast<size_t>(formatIndex) < formats.size())
            {
                m_settings.compressFormat = formats[static_cast<size_t>(formatIndex)].id;
            }
            static const int kLevels[] = { 0, 1, 3, 5, 7, 9 };
            const int levelIndex = SettingsLevelCombo().SelectedIndex();
            if (levelIndex >= 0 && levelIndex < 6)
            {
                m_settings.compressLevel = kLevels[levelIndex];
            }
            std::wstring hashMethods = TrimText(ToStd(SettingsHashMethodsBox().Text()));
            m_settings.hashMethods = hashMethods.empty() ? L"SHA256" : hashMethods;
            UI::NormalizeSettings(m_settings);

            ApplySettingsToUi();
            SaveSettings();
            UpdateJumpListAsync();
        }
        SettingsOverlay().Visibility(Visibility::Collapsed);
    }

    void MainWindow::OnSettingsCancelClick(IInspectable const&, RoutedEventArgs const&)
    {
        SettingsOverlay().Visibility(Visibility::Collapsed);
    }

    // ------------------------------------------------------------------
    // In-app context menu (dynamic, modelled on original 7-Zip File Manager)
    // ------------------------------------------------------------------

    void MainWindow::BuildContextMenu(MenuFlyout const& flyout)
    {
        flyout.Items().Clear();
        const bool busy = m_extractActive || m_updateActive;
        const bool zh = (m_uiLanguage == UI::UiLanguage::Chinese);
        const auto selected = SelectedItems();
        std::vector<std::wstring> localPaths;
        if (!m_inArchive)
        {
            for (const auto& item : selected)
            {
                localPaths.push_back(ToStd(item.FullPath()));
            }
        }
        const bool hasSelection = !selected.empty();
        const bool single = selected.size() == 1;

        bool canPaste = !busy && !m_clipboard.entries.empty();
        if (canPaste && m_inArchive)
        {
            for (const auto& entry : m_clipboard.entries)
            {
                if (!entry.archivePath.empty())
                {
                    canPaste = false;
                    break;
                }
            }
        }

        auto const& items = flyout.Items();
        bool lastSep = false;
        auto add = [&](const std::wstring& text, bool enabled, std::function<void()> action)
        {
            AppendMenuItem(items, text, enabled, std::move(action), lastSep);
        };
        auto sep = [&]() { AppendMenuSeparator(items, lastSep); };

        if (!m_inArchive && hasSelection && !busy)
        {
            MenuFlyoutSubItem sevenZip;
            sevenZip.Text(L"7zip-WinUI");
            PopulateSevenZipSubMenu(sevenZip, selected);
            if (sevenZip.Items().Size() > 0)
            {
                items.Append(sevenZip);
                lastSep = false;
            }
        }

        if (m_inArchive)
        {
            // Archive view: item actions + archive extraction.
            if (single)
            {
                const auto first = selected[0];
                add(zh ? L"打开" : L"Open", true, [this]() { OpenItem(SelectedItem()); });
                add(zh ? L"内部打开" : L"Open Inside", first.IsDirectory(), [this, first]()
                {
                    NavigateArchiveInner(ToStd(first.FullPath()), true);
                });
                add(zh ? L"重命名" : L"Rename", !busy, [this]() { BeginRename(); });
            }
            add(zh ? L"删除" : L"Delete", hasSelection && !busy, [this]() { DeleteSelected(); });
            add(zh ? L"复制" : L"Copy", hasSelection && !busy, [this]() { CopySelected(false); });
            add(zh ? L"粘贴" : L"Paste", canPaste, [this]() { PasteIntoCurrent(); });
            sep();
            add(zh ? L"解压到文件夹..." : L"Extract to folder...", !busy, [this]() { PickFolderAndExtractAsync(); });
            add(zh ? L"解压到当前文件夹" : L"Extract Here", !busy, [this]() { OnExtractHereClick(nullptr, nullptr); });
            {
                const std::wstring folderName = UI::StripExtension(UI::GetLeafName(m_archivePath));
                add(LocalizedExtractToTitle(folderName), !busy, [this]() { OnExtractToNameClick(nullptr, nullptr); });
            }
            add(zh ? L"测试压缩包" : L"Test archive", !busy, [this]() { OnTestMenuClick(nullptr, nullptr); });
            sep();
            add(zh ? L"复制路径" : L"Copy path", hasSelection, [this]() { OnCopyPathClick(nullptr, nullptr); });
            add(zh ? L"属性" : L"Properties", true, [this]() { OnPropertiesClick(nullptr, nullptr); });
            return;
        }

        // Local folder view.
        if (!hasSelection)
        {
            add(zh ? L"新建文件夹" : L"Create Folder", !busy, [this]() { CreateFolderOrFile(true); });
            add(zh ? L"新建文件" : L"Create File", !busy, [this]() { CreateFolderOrFile(false); });
            add(zh ? L"粘贴" : L"Paste", canPaste, [this]() { PasteIntoCurrent(); });
            sep();
            add(zh ? L"刷新" : L"Refresh", true, [this]() { OnRefreshClick(nullptr, nullptr); });
            add(zh ? L"属性" : L"Properties", true, [this]() { OnPropertiesClick(nullptr, nullptr); });
            return;
        }

        {
            const auto first = selected[0];
            const bool firstIsDir = first.IsDirectory();
            const bool firstArchive = !firstIsDir && IsArchiveCandidatePath(localPaths[0]);
            add(zh ? L"打开" : L"Open", true, [this]() { OpenItem(SelectedItem()); });
            add(zh ? L"内部打开" : L"Open Inside", single && (firstIsDir || firstArchive), [this, first]()
            {
                const std::wstring path = ToStd(first.FullPath());
                if (first.IsDirectory()) NavigateLocal(path, true);
                else OpenArchiveAsync(path, L"", true, false);
            });
            add(L"Open Inside *", single && firstArchive, [this, first]() { OpenArchiveAsync(ToStd(first.FullPath()), L"", true, false, L"*"); });
            add(L"Open Inside #", single && firstArchive, [this, first]() { OpenArchiveAsync(ToStd(first.FullPath()), L"", true, false, L"#"); });
            add(zh ? L"在外部打开" : L"Open Outside", true, [this, localPaths]()
            {
                for (const auto& path : localPaths)
                {
                    LaunchShell(path);
                }
            });
            add(zh ? L"查看" : L"View", single && !firstIsDir, [this, first]() { OpenItemOutside(first, false); });
            add(zh ? L"编辑" : L"Edit", single && !firstIsDir, [this, first]() { OpenItemOutside(first, true); });
            sep();
            add(zh ? L"重命名" : L"Rename", single && !busy, [this]() { BeginRename(); });
            add(zh ? L"复制到..." : L"Copy To...", hasSelection && !busy, [this, localPaths]() { CopyMoveToFolderAsync(localPaths, false); });
            add(zh ? L"移动到..." : L"Move To...", hasSelection && !busy, [this, localPaths]() { CopyMoveToFolderAsync(localPaths, true); });
            add(zh ? L"删除" : L"Delete", hasSelection && !busy, [this]() { DeleteSelected(); });
            sep();
            add(zh ? L"拆分文件..." : L"Split file...", single && !firstIsDir && !busy, [this]() { SplitSelectedFile(); });
            bool allFiles = true;
            for (const auto& item : selected)
            {
                if (item.IsDirectory())
                {
                    allFiles = false;
                    break;
                }
            }
            add(zh ? L"合并文件..." : L"Combine files...", selected.size() >= 2 && allFiles && !busy, [this]() { CombineSelectedFiles(); });
            sep();
            add(zh ? L"新建文件夹" : L"Create Folder", !busy, [this]() { CreateFolderOrFile(true); });
            add(zh ? L"新建文件" : L"Create File", !busy, [this]() { CreateFolderOrFile(false); });
            add(zh ? L"创建链接..." : L"Link...", single && !busy, [this]() { CreateLinkFromSelection(); });
            sep();
            add(zh ? L"复制" : L"Copy", !busy, [this]() { CopySelected(false); });
            add(zh ? L"剪切" : L"Cut", !busy, [this]() { CopySelected(true); });
            add(zh ? L"粘贴" : L"Paste", canPaste, [this]() { PasteIntoCurrent(); });
            add(zh ? L"复制路径" : L"Copy path", true, [this]() { OnCopyPathClick(nullptr, nullptr); });
            add(zh ? L"属性" : L"Properties", true, [this]() { OnPropertiesClick(nullptr, nullptr); });
            sep();
            if (auto systemMenu = BuildSystemSubMenu(localPaths))
            {
                items.Append(systemMenu);
                lastSep = false;
            }
        }
    }

    void MainWindow::PopulateSevenZipSubMenu(MenuFlyoutSubItem const& menu, const std::vector<winrt::SevenZip::Fm::FileItem>& selected)
    {
        if (m_inArchive || selected.empty())
        {
            return;
        }
        const bool busy = m_extractActive || m_updateActive;
        const bool zh = (m_uiLanguage == UI::UiLanguage::Chinese);
        std::vector<std::wstring> paths;
        for (const auto& item : selected)
        {
            paths.push_back(ToStd(item.FullPath()));
        }

        auto const& items = menu.Items();
        bool lastSep = false;
        auto add = [&](const std::wstring& text, bool enabled, std::function<void()> action)
        {
            AppendMenuItem(items, text, enabled && !busy, std::move(action), lastSep);
        };
        auto sep = [&]() { AppendMenuSeparator(items, lastSep); };

        const bool firstFileArchive = selected.size() == 1 && !selected[0].IsDirectory() && IsArchiveCandidatePath(paths[0]);
        if (firstFileArchive)
        {
            const std::wstring archive = paths[0];
            const std::wstring folderName = ComputeExtractFolderName(archive);
            add(zh ? L"打开压缩包" : L"Open archive", true, [this, archive]() { OpenArchiveAsync(archive, L"", true, false); });
            add(zh ? L"解压文件..." : L"Extract files...", true, [this, archive]() { ExtractLocalArchive(archive, 0); });
            add(zh ? L"解压到当前文件夹" : L"Extract Here", true, [this, archive]() { ExtractLocalArchive(archive, 1); });
            add((zh ? L"解压到 \"" : L"Extract to \"") + folderName + L"\\\"", true, [this, archive]() { ExtractLocalArchive(archive, 2); });
            add(zh ? L"测试压缩包" : L"Test archive", true, [this, archive]() { ExtractLocalArchive(archive, 3); });
            sep();
        }

        add(zh ? L"添加到压缩包..." : L"Add to archive...", true, [this, paths]() { StartCompressDialog(paths); });
        const std::wstring baseName = ComputeArchiveBaseName(paths, false);
        add((zh ? L"添加到 \"" : L"Add to \"") + baseName + L".7z\"", true, [this, paths]() { QuickCompress(paths, L"7z"); });
        add((zh ? L"添加到 \"" : L"Add to \"") + baseName + L".zip\"", true, [this, paths]() { QuickCompress(paths, L"zip"); });
        sep();
        AppendHashSubMenu(menu, paths, true);
    }

    MenuFlyoutSubItem MainWindow::AppendHashSubMenu(MenuFlyoutSubItem const& parent, const std::vector<std::wstring>& paths, bool localFiles)
    {
        if (!localFiles || paths.empty())
        {
            return nullptr;
        }
        const bool busy = m_extractActive || m_updateActive;
        const bool zh = (m_uiLanguage == UI::UiLanguage::Chinese);
        MenuFlyoutSubItem crc;
        crc.Text(L"CRC SHA");
        auto const& items = crc.Items();
        bool lastSep = false;
        auto add = [&](const std::wstring& text, bool enabled, std::function<void()> action)
        {
            AppendMenuItem(items, text, enabled && !busy, std::move(action), lastSep);
        };
        add(L"CRC-32", true, [this, paths]() { StartLocalHash(paths, { L"CRC32" }, false); });
        add(L"CRC-64", true, [this, paths]() { StartLocalHash(paths, { L"CRC64" }, false); });
        add(L"XXH64", true, [this, paths]() { StartLocalHash(paths, { L"XXH64" }, false); });
        add(L"MD5", true, [this, paths]() { StartLocalHash(paths, { L"MD5" }, false); });
        add(L"SHA-1", true, [this, paths]() { StartLocalHash(paths, { L"SHA1" }, false); });
        add(L"SHA-256", true, [this, paths]() { StartLocalHash(paths, { L"SHA256" }, false); });
        add(L"SHA-384", true, [this, paths]() { StartLocalHash(paths, { L"SHA384" }, false); });
        add(L"SHA-512", true, [this, paths]() { StartLocalHash(paths, { L"SHA512" }, false); });
        add(L"SHA3-256", true, [this, paths]() { StartLocalHash(paths, { L"SHA3-256" }, false); });
        add(L"BLAKE2sp", true, [this, paths]() { StartLocalHash(paths, { L"BLAKE2sp" }, false); });
        add(L"*", true, [this, paths]() { StartLocalHash(paths, { L"*" }, false); });
        AppendMenuSeparator(items, lastSep);

        const std::wstring hashTitle = L"SHA-256 -> " + UI::GetLeafName(ComputeHashTargetPath(paths));
        add(hashTitle, true, [this, paths]()
        {
            Core::UpdateRequest request;
            request.archivePath = ComputeHashTargetPath(paths);
            request.action = Core::UpdateAction::Add;
            request.items = paths;
            request.compress.format = L"hash";
            StartUpdate(std::move(request), false);
        });
        add(zh ? L"测试压缩包 : 校验和" : L"Test archive : Checksum", paths.size() == 1, [this, paths]()
        {
            StartExtractionFrom(paths[0], {}, L"", true, L"");
        });

        parent.Items().Append(crc);
        return crc;
    }

    MenuFlyoutSubItem MainWindow::BuildSystemSubMenu(const std::vector<std::wstring>& paths)
    {
        if (paths.empty() || m_inArchive)
        {
            return nullptr;
        }
        using ComPtr = winrt::com_ptr<IContextMenu>;
        (void)sizeof(ComPtr);

        winrt::com_ptr<IShellItemArray> array;
        if (paths.size() == 1)
        {
            winrt::com_ptr<IShellItem> item;
            if (FAILED(::SHCreateItemFromParsingName(paths[0].c_str(), nullptr, IID_PPV_ARGS(item.put()))) || !item)
            {
                return nullptr;
            }
            if (FAILED(::SHCreateShellItemArrayFromShellItem(item.get(), IID_PPV_ARGS(array.put()))) || !array)
            {
                return nullptr;
            }
        }
        else
        {
            std::vector<LPCITEMIDLIST> pidls;
            for (const auto& path : paths)
            {
                PIDLIST_ABSOLUTE pidl = nullptr;
                if (SUCCEEDED(::SHParseDisplayName(path.c_str(), nullptr, &pidl, 0, nullptr)) && pidl != nullptr)
                {
                    pidls.push_back(pidl);
                }
            }
            const HRESULT hr = pidls.empty()
                ? E_FAIL
                : ::SHCreateShellItemArrayFromIDLists(static_cast<UINT>(pidls.size()), pidls.data(), array.put());
            for (LPCITEMIDLIST pidl : pidls)
            {
                ::CoTaskMemFree(const_cast<PIDLIST_ABSOLUTE>(pidl));
            }
            if (FAILED(hr) || !array)
            {
                return nullptr;
            }
        }

        winrt::com_ptr<IContextMenu> contextMenu;
        if (FAILED(array->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(contextMenu.put()))) || !contextMenu)
        {
            return nullptr;
        }
        HMENU menu = ::CreatePopupMenu();
        if (menu == nullptr)
        {
            return nullptr;
        }
        const UINT firstId = 1;
        const HRESULT queryResult = contextMenu->QueryContextMenu(menu, 0, firstId, firstId + 0x6FFF, CMF_NORMAL | CMF_EXPLORE);
        if (FAILED(queryResult))
        {
            ::DestroyMenu(menu);
            return nullptr;
        }

        auto holder = std::make_shared<winrt::com_ptr<IContextMenu>>(contextMenu);
        MenuFlyoutSubItem system;
        system.Text(m_uiLanguage == UI::UiLanguage::Chinese ? L"系统" : L"System");

        std::function<void(MenuItemList const&, HMENU, std::shared_ptr<winrt::com_ptr<IContextMenu>>)> populate;
        populate = [firstId, &populate](MenuItemList const& items, HMENU hmenu, std::shared_ptr<winrt::com_ptr<IContextMenu>> cm)
        {
            bool lastSep = false;
            const int count = ::GetMenuItemCount(hmenu);
            for (int index = 0; index < count; ++index)
            {
                MENUITEMINFOW info{};
                info.cbSize = sizeof(info);
                info.fMask = MIIM_FTYPE | MIIM_ID | MIIM_STATE | MIIM_SUBMENU;
                if (!::GetMenuItemInfoW(hmenu, static_cast<UINT>(index), TRUE, &info))
                {
                    continue;
                }
                if ((info.fType & MFT_SEPARATOR) != 0)
                {
                    AppendMenuSeparator(items, lastSep);
                    continue;
                }
                std::wstring text;
                const int length = ::GetMenuStringW(hmenu, static_cast<UINT>(index), nullptr, 0, MF_BYPOSITION);
                if (length > 0)
                {
                    std::vector<wchar_t> buffer(static_cast<size_t>(length) + 1, L'\0');
                    const int copied = ::GetMenuStringW(hmenu, static_cast<UINT>(index), buffer.data(), length + 1, MF_BYPOSITION);
                    if (copied > 0)
                    {
                        text.assign(buffer.data(), static_cast<size_t>(copied));
                    }
                }
                text = StripAmpersands(text);
                if (text.empty())
                {
                    continue;
                }
                const bool enabled = (info.fState & (MF_GRAYED | MF_DISABLED)) == 0;
                if (info.hSubMenu != nullptr)
                {
                    MenuFlyoutSubItem sub;
                    sub.Text(H(text));
                    sub.IsEnabled(enabled);
                    populate(sub.Items(), info.hSubMenu, cm);
                    if (sub.Items().Size() > 0)
                    {
                        items.Append(sub);
                        lastSep = false;
                    }
                    continue;
                }
                if (info.wID < firstId)
                {
                    continue;
                }
                const UINT commandOffset = info.wID - firstId;
                MenuFlyoutItem item;
                item.Text(H(text));
                item.IsEnabled(enabled);
                item.Click([cm, commandOffset](IInspectable const&, RoutedEventArgs const&)
                {
                    if (!cm || !*cm || !cm->get())
                    {
                        return;
                    }
                    CMINVOKECOMMANDINFO cmd{};
                    cmd.cbSize = sizeof(cmd);
                    cmd.fMask = 0;
                    cmd.hwnd = ::GetActiveWindow();
                    cmd.lpVerb = MAKEINTRESOURCEA(commandOffset);
                    cmd.nShow = SW_SHOWNORMAL;
                    (*cm)->InvokeCommand(&cmd);
                });
                items.Append(item);
                lastSep = false;
            }
        };
        populate(system.Items(), menu, holder);
        ::DestroyMenu(menu);
        if (system.Items().Size() == 0)
        {
            return nullptr;
        }
        return system;
    }

    void MainWindow::StartLocalHash(const std::vector<std::wstring>& paths, const std::vector<std::wstring>& methods, bool showTotalOnly)
    {
        if (paths.empty())
        {
            return;
        }
        if (m_extractActive || m_updateActive)
        {
            StatusText().Text(L"Another operation is already running");
            return;
        }
        auto alive = m_alive;
        auto dispatcher = m_dispatcher;
        const UI::UiLanguage language = m_uiLanguage;
        std::thread([this, alive, dispatcher, language, paths, methods, showTotalOnly]()
        {
            Core::HashRequest request;
            request.methods = methods;
            request.items = paths;
            Core::HashResult result;
            try
            {
                result = Core::ComputeHashes(request, {});
            }
            catch (...)
            {
                result.ok = false;
                result.errorMessage = L"Unexpected error";
            }
            const bool zh = (language == UI::UiLanguage::Chinese);
            std::wstring text;
            if (result.ok)
            {
                if (!showTotalOnly)
                {
                    for (const auto& entry : result.entries)
                    {
                        text += entry.path + L"\r\n";
                        for (const auto& value : entry.hashes)
                        {
                            text += L"  " + value.name + L": " + value.hex + L"\r\n";
                        }
                        text += L"\r\n";
                    }
                }
                if (!result.totalHashes.empty())
                {
                    text += (zh ? L"总计:\r\n" : L"Total:\r\n");
                    for (const auto& value : result.totalHashes)
                    {
                        text += L"  " + value.name + L": " + value.hex + L"\r\n";
                    }
                }
            }
            else
            {
                text = result.errorMessage.empty() ? L"Hashing failed" : result.errorMessage;
            }
            const std::wstring title = zh ? L"校验和" : L"Checksum";
            dispatcher.TryEnqueue([this, alive, title, text]()
            {
                if (alive->load())
                {
                    ShowInfo(title, text);
                }
            });
        }).detach();
    }

    void MainWindow::ShowHashResults(std::wstring title, std::wstring text)
    {
        ShowInfo(std::move(title), std::move(text));
    }

    void MainWindow::QuickCompress(const std::vector<std::wstring>& paths, const std::wstring& format)
    {
        if (paths.empty() || m_inArchive)
        {
            return;
        }
        if (m_extractActive || m_updateActive)
        {
            StatusText().Text(L"Another operation is already running");
            return;
        }
        const std::wstring extension = (format == L"zip") ? L".zip" : L".7z";
        Core::UpdateRequest request;
        request.archivePath = ComputeArchiveTargetPath(paths, extension);
        request.action = Core::UpdateAction::Add;
        request.items = paths;
        request.wildcardItems = true;
        request.compress.format = format;
        request.compress.level = m_settings.compressLevel;
        request.compress.threads = m_settings.compressThreads;
        if (format == L"7z")
        {
            request.compress.solid = m_settings.compressSolid ? 1 : 0;
        }
        StartUpdate(std::move(request), false);
    }

    void MainWindow::ExtractLocalArchive(std::wstring archivePath, int mode)
    {
        if (archivePath.empty())
        {
            return;
        }
        if (m_extractActive || m_updateActive || m_extract.IsRunning() || m_update.IsRunning())
        {
            StatusText().Text(L"Another operation is already running");
            return;
        }
        if (mode == 0)
        {
            PickFolderAndExtractLocalAsync(archivePath);
            return;
        }
        const std::wstring parent = UI::GetParentPath(archivePath);
        if (mode == 3)
        {
            StartExtractionFrom(archivePath, {}, L"", true, L"");
            return;
        }
        const std::wstring outputDir = (mode == 2)
            ? UI::JoinPath(parent, ComputeExtractFolderName(archivePath))
            : parent;
        StartExtractionFrom(archivePath, {}, outputDir, false, L"");
    }

    fire_and_forget MainWindow::PickFolderAndExtractLocalAsync(std::wstring archivePath)
    {
        auto lifetime = get_strong();
        if (m_extractActive || archivePath.empty())
        {
            co_return;
        }
        std::wstring picked;
        try
        {
            const std::wstring startFolder = UI::GetParentPath(archivePath);
            winrt::Microsoft::Windows::Storage::Pickers::FolderPicker picker(this->AppWindow().Id());
            picker.CommitButtonText(L"Extract here");
            if (!startFolder.empty() && Core::IsDirectory(startFolder))
            {
                try
                {
                    picker.SuggestedStartFolder(H(startFolder));
                }
                catch (...)
                {
                }
            }
            const auto result = co_await picker.PickSingleFolderAsync();
            if (result)
            {
                picked = ToStd(result.Path());
            }
        }
        catch (...)
        {
            StatusText().Text(L"Folder picker is not available");
            co_return;
        }
        if (!picked.empty())
        {
            StartExtractionFrom(std::move(archivePath), {}, picked, false, L"");
        }
    }

    fire_and_forget MainWindow::CopyMoveToFolderAsync(std::vector<std::wstring> paths, bool move)
    {
        auto lifetime = get_strong();
        if (paths.empty() || m_inArchive)
        {
            co_return;
        }
        std::wstring picked;
        try
        {
            winrt::Microsoft::Windows::Storage::Pickers::FolderPicker picker(this->AppWindow().Id());
            picker.CommitButtonText(move ? L"Move here" : L"Copy here");
            const auto result = co_await picker.PickSingleFolderAsync();
            if (result)
            {
                picked = ToStd(result.Path());
            }
        }
        catch (...)
        {
            StatusText().Text(L"Folder picker is not available");
            co_return;
        }
        if (picked.empty())
        {
            co_return;
        }
        int failed = 0;
        for (const auto& path : paths)
        {
            std::wstring resultPath;
            if (!PasteLocalItem(path, picked, move, resultPath))
            {
                ++failed;
            }
        }
        if (failed > 0)
        {
            ShowInfo(move ? L"Move To" : L"Copy To", std::to_wstring(failed) + L" item(s) could not be copied or moved.");
        }
        else
        {
            StatusText().Text(H((move ? L"Moved " : L"Copied ") + std::to_wstring(paths.size()) + L" item(s) to " + picked));
        }
    }

    void MainWindow::OpenItemOutside(winrt::SevenZip::Fm::FileItem const& item, bool preferEditVerb)
    {
        if (!item || m_inArchive)
        {
            return;
        }
        const std::wstring path = ToStd(item.FullPath());
        if (preferEditVerb)
        {
            const HINSTANCE result = ::ShellExecuteW(nullptr, L"edit", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            if (reinterpret_cast<INT_PTR>(result) > 32)
            {
                return;
            }
        }
        LaunchShell(path);
    }

    void MainWindow::CreateFolderOrFile(bool isFolder)
    {
        if (m_inArchive || m_extractActive || m_updateActive)
        {
            return;
        }
        const bool zh = (m_uiLanguage == UI::UiLanguage::Chinese);
        PromptInput(isFolder ? (zh ? L"新建文件夹" : L"Create Folder") : (zh ? L"新建文件" : L"Create File"),
            zh ? L"请输入名称:" : L"Enter a name:", L"",
            [this, isFolder](bool ok, std::wstring name)
        {
            if (!ok)
            {
                return;
            }
            name = TrimText(name);
            if (name.empty())
            {
                return;
            }
            if (name.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos)
            {
                ShowInfo(L"Create", L"The name contains characters that are not allowed:\n" + name);
                return;
            }
            const std::wstring target = UI::JoinPath(m_location.path, name);
            if (Core::PathExists(target))
            {
                ShowInfo(L"Create", L"An item with this name already exists:\n" + target);
                return;
            }
            if (isFolder)
            {
                if (!::CreateDirectoryW(target.c_str(), nullptr))
                {
                    ShowInfo(L"Create Folder", L"Cannot create the folder. Windows error: " + std::to_wstring(::GetLastError()));
                    return;
                }
            }
            else
            {
                HANDLE file = ::CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (file == INVALID_HANDLE_VALUE)
                {
                    ShowInfo(L"Create File", L"Cannot create the file. Windows error: " + std::to_wstring(::GetLastError()));
                    return;
                }
                ::CloseHandle(file);
            }
            NavigateLocal(m_location.path, false);
            StatusText().Text(H(L"Created " + name));
        });
    }

    void MainWindow::CreateLinkFromSelection()
    {
        if (m_inArchive || m_extractActive || m_updateActive)
        {
            return;
        }
        const auto selected = SelectedItems();
        if (selected.size() != 1)
        {
            return;
        }
        const auto item = selected[0];
        const std::wstring target = ToStd(item.FullPath());
        const bool isDir = item.IsDirectory();
        const std::wstring defaultLink = UI::JoinPath(m_location.path, L"Link to " + ToStd(item.Name()));
        const bool zh = (m_uiLanguage == UI::UiLanguage::Chinese);
        PromptInput(zh ? L"创建链接" : L"Create Link", zh ? L"请输入链接路径:" : L"Enter the link path:", defaultLink,
            [this, target, isDir](bool ok, std::wstring linkPath)
        {
            if (!ok)
            {
                return;
            }
            linkPath = TrimText(linkPath);
            if (linkPath.empty())
            {
                return;
            }
            if (linkPath.find_first_of(L"\\/:") == std::wstring::npos)
            {
                linkPath = UI::JoinPath(m_location.path, linkPath);
            }
            else
            {
                linkPath = MakeFullPath(linkPath);
            }
            if (Core::PathExists(linkPath))
            {
                ShowInfo(L"Link", L"An item with this name already exists:\n" + linkPath);
                return;
            }
#ifndef SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE
#define SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE 0x2
#endif
            BOOL created = FALSE;
            if (isDir)
            {
                created = ::CreateSymbolicLinkW(linkPath.c_str(), target.c_str(), SYMBOLIC_LINK_FLAG_DIRECTORY | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE);
            }
            else
            {
                created = ::CreateHardLinkW(linkPath.c_str(), target.c_str(), nullptr);
                if (!created)
                {
                    created = ::CreateSymbolicLinkW(linkPath.c_str(), target.c_str(), SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE);
                }
            }
            if (!created)
            {
                ShowInfo(L"Create Link", L"Cannot create the link. Windows error: " + std::to_wstring(::GetLastError()));
                return;
            }
            NavigateLocal(m_location.path, false);
            StatusText().Text(H(L"Created link: " + linkPath));
        });
    }

    void MainWindow::SplitSelectedFile()
    {
        if (m_inArchive || m_extractActive || m_updateActive)
        {
            return;
        }
        const auto selected = SelectedItems();
        if (selected.size() != 1 || selected[0].IsDirectory())
        {
            StatusText().Text(L"Select a single file to split");
            return;
        }
        const std::wstring source = ToStd(selected[0].FullPath());
        const bool zh = (m_uiLanguage == UI::UiLanguage::Chinese);
        PromptInput(zh ? L"拆分文件" : L"Split file", zh ? L"请输入分卷大小（例如 10m、700m、1g）:" : L"Enter the volume size (e.g. 10m, 700m, 1g):", L"10m",
            [this, source](bool ok, std::wstring text)
        {
            if (!ok)
            {
                return;
            }
            std::uint64_t volumeSize = 0;
            if (!UI::ParseSizeText(TrimText(text), volumeSize) || volumeSize == 0)
            {
                ShowInfo(L"Split file", L"Invalid volume size: " + text);
                return;
            }
            HANDLE input = ::CreateFileW(source.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (input == INVALID_HANDLE_VALUE)
            {
                ShowInfo(L"Split file", L"Cannot open the file. Windows error: " + std::to_wstring(::GetLastError()));
                return;
            }
            LARGE_INTEGER fileSize{};
            if (!::GetFileSizeEx(input, &fileSize))
            {
                ::CloseHandle(input);
                ShowInfo(L"Split file", L"Cannot read the file size.");
                return;
            }
            std::uint64_t remaining = static_cast<std::uint64_t>(fileSize.QuadPart);
            if (remaining == 0)
            {
                ::CloseHandle(input);
                ShowInfo(L"Split file", L"The file is empty.");
                return;
            }
            std::vector<char> buffer(1u << 20);
            int part = 1;
            bool failed = false;
            while (remaining > 0 && !failed)
            {
                wchar_t suffix[16]{};
                std::swprintf(suffix, 16, L".%03d", part++);
                const std::wstring partPath = source + suffix;
                HANDLE output = ::CreateFileW(partPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (output == INVALID_HANDLE_VALUE)
                {
                    failed = true;
                    break;
                }
                std::uint64_t partRemaining = (std::min)(volumeSize, remaining);
                while (partRemaining > 0 && !failed)
                {
                    const DWORD toRead = static_cast<DWORD>((std::min)(partRemaining, static_cast<std::uint64_t>(buffer.size())));
                    DWORD read = 0;
                    if (!::ReadFile(input, buffer.data(), toRead, &read, nullptr) || read == 0)
                    {
                        failed = true;
                        break;
                    }
                    DWORD written = 0;
                    if (!::WriteFile(output, buffer.data(), read, &written, nullptr) || written != read)
                    {
                        failed = true;
                        break;
                    }
                    partRemaining -= read;
                    remaining -= read;
                }
                ::CloseHandle(output);
            }
            ::CloseHandle(input);
            if (failed)
            {
                ShowInfo(L"Split file", L"Splitting the file failed.");
                return;
            }
            NavigateLocal(m_location.path, false);
            StatusText().Text(H(L"Split into " + std::to_wstring(part - 1) + L" volume(s)"));
        });
    }

    void MainWindow::CombineSelectedFiles()
    {
        if (m_inArchive || m_extractActive || m_updateActive)
        {
            return;
        }
        std::vector<std::wstring> files;
        for (const auto& item : SelectedItems())
        {
            if (!item.IsDirectory())
            {
                files.push_back(ToStd(item.FullPath()));
            }
        }
        if (files.size() < 2)
        {
            StatusText().Text(L"Select two or more files to combine");
            return;
        }
        std::sort(files.begin(), files.end(), [](const std::wstring& a, const std::wstring& b)
        {
            return CompareNoCase(UI::GetLeafName(a), UI::GetLeafName(b)) < 0;
        });
        const std::wstring firstLeaf = UI::GetLeafName(files[0]);
        const size_t dot = firstLeaf.find_last_of(L'.');
        std::wstring baseLeaf = L"combined";
        if (dot != std::wstring::npos && dot > 0 && IsAllDigitsName(firstLeaf.substr(dot + 1)))
        {
            baseLeaf = firstLeaf.substr(0, dot);
        }
        const std::wstring targetDir = UI::GetParentPath(files[0]);
        const std::wstring outputPath = UI::JoinPath(targetDir, baseLeaf);
        if (Core::PathExists(outputPath))
        {
            ShowInfo(L"Combine files", L"The target file already exists:\n" + outputPath);
            return;
        }
        HANDLE output = ::CreateFileW(outputPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (output == INVALID_HANDLE_VALUE)
        {
            ShowInfo(L"Combine files", L"Cannot create the output file. Windows error: " + std::to_wstring(::GetLastError()));
            return;
        }
        std::vector<char> buffer(1u << 20);
        bool failed = false;
        for (const auto& filePath : files)
        {
            if (EqualsNoCase(MakeFullPath(filePath), MakeFullPath(outputPath)))
            {
                continue;
            }
            HANDLE input = ::CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (input == INVALID_HANDLE_VALUE)
            {
                failed = true;
                break;
            }
            for (;;)
            {
                DWORD read = 0;
                if (!::ReadFile(input, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr))
                {
                    failed = true;
                    break;
                }
                if (read == 0)
                {
                    break;
                }
                DWORD written = 0;
                if (!::WriteFile(output, buffer.data(), read, &written, nullptr) || written != read)
                {
                    failed = true;
                    break;
                }
            }
            ::CloseHandle(input);
            if (failed)
            {
                break;
            }
        }
        ::CloseHandle(output);
        if (failed)
        {
            ::DeleteFileW(outputPath.c_str());
            ShowInfo(L"Combine files", L"Combining the files failed.");
            return;
        }
        NavigateLocal(m_location.path, false);
        StatusText().Text(H(L"Combined into " + baseLeaf));
    }
}

// Placeholder helper used by MainWindow (kept in this translation unit).
namespace
{
    // (intentionally empty)
}