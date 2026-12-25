#include "pch.h"
#include "MainWindow.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

#include <algorithm>
#include <appmodel.h>
#include <cwchar>

#include "Formatting.h"
#include "PathUtil.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Input;
using namespace winrt::Windows::Foundation;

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

    std::wstring CurrentDirectory()
    {
        wchar_t buffer[32768]{};
        const DWORD length = ::GetCurrentDirectoryW(static_cast<DWORD>(std::size(buffer)), buffer);
        if (length > 0 && length < std::size(buffer))
        {
            return std::wstring(buffer, length);
        }
        return L".";
    }

    std::wstring BuildHashEntryLine(const Core::HashEntry& entry)
    {
        std::wstring line;
        for (const auto& value : entry.hashes)
        {
            if (!line.empty())
            {
                line += L"  ";
            }
            line += value.name + L": " + value.hex;
        }
        if (!entry.path.empty())
        {
            if (!line.empty())
            {
                line += L"  ";
            }
            line += entry.path;
            line += L" (" + UI::FormatCount(entry.size) + L" bytes)";
        }
        return line;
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
        // unpackaged (e.g. launched directly from the Gui project in Visual Studio).
        // Check package identity first so startup does not raise a first-chance exception.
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

    std::vector<std::wstring> ParseMethodList(const std::wstring& text)
    {
        std::vector<std::wstring> result;
        std::wstring current;
        for (wchar_t c : text)
        {
            if (c == L',' || c == L';' || std::iswspace(c))
            {
                if (!current.empty())
                {
                    result.push_back(current);
                    current.clear();
                }
            }
            else
            {
                current.push_back(c);
            }
        }
        if (!current.empty())
        {
            result.push_back(current);
        }
        return result;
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

    std::wstring DefaultExtensionForFormat(const std::wstring& format)
    {
        if (format == L"hash")
        {
            return L".sha256";
        }
        if (const UI::CompressFormatInfo* info = UI::FindCompressFormat(format))
        {
            return info->extension;
        }
        return L".7z";
    }

    bool HasFileExtension(const std::wstring& path)
    {
        const std::wstring leaf = UI::GetLeafName(path);
        const size_t dot = leaf.find_last_of(L'.');
        return dot != std::wstring::npos && dot > 0;
    }

    bool EqualsNoCase(const std::wstring& a, const std::wstring& b)
    {
        return ::CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
    }
}

namespace winrt::SevenZip::Gui::implementation
{
    MainWindow::MainWindow()
    {
        InitializeComponent();
        m_dispatcher = this->DispatcherQueue();
        Closed({ this, &MainWindow::OnClosed });

        m_settingsPath = ResolveSettingsFilePath();
        LoadSettings();
        m_uiLanguage = UI::ResolveUiLanguage(m_settings.language);
        InitializeTaskbar();
        ApplyBackdrop();
        ApplyTheme();
        ApplyLanguage();
        SetupKeyboardAccelerators();

        RootGrid().Loaded([this, alive = m_alive](IInspectable const&, RoutedEventArgs const&)
        {
            if (alive->load())
            {
                ResizeProgressWindow();
            }
        });

        TitleText().Text(L"7-Zip");
        RunFromCommandLine();
    }

    void MainWindow::OnClosed(IInspectable const&, WindowEventArgs const&)
    {
        m_alive->store(false);
        StopProgressClock();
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
        m_extract.Cancel();
        m_extract.Wait();
        m_update.Cancel();
        m_update.Wait();
        StopAux();
    }

    void MainWindow::RunFromCommandLine()
    {
        const auto all = Core::SplitCommandLine(::GetCommandLineW());
        std::vector<std::wstring> args;
        if (all.size() > 1)
        {
            args.assign(all.begin() + 1, all.end());
        }

        const Core::ParsedCommandLine parsed = Core::ParseCommandLine(args);
        if (!parsed.ok)
        {
            ShowCommandError(L"Command line error: " + parsed.error, 7);
            return;
        }

        const bool isUpdateCommand =
            parsed.command == Core::CommandType::Add ||
            parsed.command == Core::CommandType::Update ||
            parsed.command == Core::CommandType::Delete ||
            parsed.command == Core::CommandType::Rename;

        if (isUpdateCommand)
        {
            Core::UpdateRequest request;
            request.archivePath = MakeFullPath(parsed.archivePath);
            request.items = parsed.items;
            request.wildcardItems = true;
            request.deleteAfterCompressing = parsed.deleteAfterCompressing;
            request.compress.format = parsed.archiveType;
            request.compress.properties = parsed.methodProperties;
            request.compress.volumeSizes = parsed.volumeSizes;
            if (parsed.passwordSpecified)
            {
                request.compress.passwordDefined = true;
                request.compress.password = parsed.password;
            }
            else if (parsed.askPassword)
            {
                request.compress.askPassword = true;
            }

            switch (parsed.command)
            {
            case Core::CommandType::Add: request.action = Core::UpdateAction::Add; break;
            case Core::CommandType::Update: request.action = Core::UpdateAction::Update; break;
            case Core::CommandType::Delete: request.action = Core::UpdateAction::Delete; break;
            case Core::CommandType::Rename:
                request.action = Core::UpdateAction::Rename;
                request.renames = parsed.renames;
                break;
            default: break;
            }

            if (Core::PathExists(request.archivePath))
            {
                UI::AddRecentFile(m_settings, request.archivePath);
                SaveSettings();
            }
            if ((request.action == Core::UpdateAction::Add || request.action == Core::UpdateAction::Update) && request.items.empty())
            {
                ShowCommandError(L"No files to add", 7);
                return;
            }
            if (request.action == Core::UpdateAction::Delete && request.items.empty())
            {
                ShowCommandError(L"No items to delete", 7);
                return;
            }
            if (request.action == Core::UpdateAction::Rename && request.renames.empty())
            {
                ShowCommandError(L"No rename pairs specified", 7);
                return;
            }
            if (parsed.addExtension && !parsed.noExtension && !HasFileExtension(request.archivePath))
            {
                request.archivePath += DefaultExtensionForFormat(request.compress.format);
            }
            if (parsed.showDialog && request.action == Core::UpdateAction::Add)
            {
                const std::wstring initialFormat = parsed.archiveType.empty() ? L"7z" : parsed.archiveType;
                ShowAddDialog(std::move(request), initialFormat, parsed.addExtension && !parsed.noExtension);
                return;
            }
            StartUpdateOperation(std::move(request));
            return;
        }

        if (parsed.command == Core::CommandType::Benchmark)
        {
            Core::BenchmarkRequest request;
            request.properties = parsed.methodProperties;
            request.iterations = 1;
            if (!parsed.items.empty())
            {
                const std::wstring& token = parsed.items[0];
                wchar_t* end = nullptr;
                const unsigned long value = std::wcstoul(token.c_str(), &end, 10);
                if (end == token.c_str() || *end != 0 || value == 0 || value > 100000)
                {
                    ShowCommandError(L"Invalid number of benchmark iterations: " + token, 7);
                    return;
                }
                request.iterations = static_cast<std::uint32_t>(value);
            }
            StartBenchmark(std::move(request));
            return;
        }

        if (parsed.command == Core::CommandType::Hash)
        {
            if (parsed.items.empty())
            {
                ShowCommandError(L"No files to hash", 7);
                return;
            }
            Core::HashRequest request;
            request.methods = parsed.hashMethods;
            if (request.methods.empty())
            {
                request.methods = ParseMethodList(m_settings.hashMethods);
            }
            request.items = parsed.items;
            StartHash(std::move(request));
            return;
        }

        switch (parsed.command)
        {
        case Core::CommandType::Extract:
        case Core::CommandType::ExtractFlat:
        case Core::CommandType::Test:
            break;
        default:
            ShowCommandError(L"This 7zG command is not supported yet. Supported commands: x, e, t, a, u, d, rn, h, b.", 7);
            return;
        }

        const std::wstring archivePath = MakeFullPath(parsed.archivePath);
        if (!Core::PathExists(archivePath))
        {
            ShowCommandError(L"Cannot find archive:\n" + archivePath, 2);
            return;
        }
        UI::AddRecentFile(m_settings, archivePath);
        SaveSettings();

        Core::ExtractRequest request;
        request.archivePath = archivePath;
        request.testMode = parsed.command == Core::CommandType::Test;
        request.extractFlat = parsed.command == Core::CommandType::ExtractFlat;
        request.items = parsed.items;

        if (!request.testMode)
        {
            const std::wstring output = parsed.outputDirSpecified ? parsed.outputDir : CurrentDirectory();
            request.outputDir = MakeFullPath(output);
        }

        if (parsed.overwriteModeForced)
        {
            request.overwriteMode = parsed.overwriteMode;
        }
        else if (parsed.yesToAll)
        {
            request.overwriteMode = Core::OverwriteMode::Overwrite;
        }
        else
        {
            request.overwriteMode = Core::OverwriteMode::Ask;
        }

        if (parsed.passwordSpecified)
        {
            request.passwordDefined = true;
            request.password = parsed.password;
        }
        request.eliminateDuplicateFolder = parsed.eliminateDuplicateFolder;
        if (!parsed.archiveType.empty())
        {
            request.archiveType = parsed.archiveType;
        }

        if (parsed.showDialog && !request.testMode)
        {
            ShowExtractDialog(request);
            return;
        }

        StartOperation(request, request.testMode);
    }

    void MainWindow::ShowCommandError(std::wstring message, int exitCode)
    {
        m_active = false;
        StopProgressClock();
        m_taskbar.Clear();
        if (ToStd(Title()) != L"7-Zip")
        {
            Title(H(L"7-Zip"));
        }
        SubtitleText().Text(H(L"Exit code " + std::to_wstring(exitCode)));
        ArchiveText().Text(L"");
        CurrentItemText().Text(L"");
        ProgressBar().Visibility(Visibility::Collapsed);
        StatusText().Text(H(message));
        MessageText().Visibility(Visibility::Collapsed);
        CancelButton().Visibility(Visibility::Collapsed);
        OpenFolderButton().Visibility(Visibility::Collapsed);
        CloseButton().Visibility(Visibility::Visible);
    }

    void MainWindow::StartOperation(const Core::ExtractRequest& request, bool testMode)
    {
        m_active = true;
        m_testMode = testMode;
        m_outputDir = request.outputDir;
        m_messages.clear();
        ShowProgressUi(UI::GetUiString(testMode ? UI::UiString::SubtitleTestingArchive : UI::UiString::SubtitleExtractingArchive, m_uiLanguage), MakeFullPath(request.archivePath), false);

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
                UpdateProgress(progress);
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
                AppendMessage(message);
            });
        };

        m_extract.Start(request, std::move(callbacks),
            [this, alive, dispatcher](const Core::ExtractResult& result)
            {
                dispatcher.TryEnqueue([this, alive, result]()
                {
                    if (!alive->load())
                    {
                        return;
                    }
                    OnDone(result);
                });
            });
    }

    void MainWindow::ShowProgressUi(std::wstring subtitle, const std::wstring& archivePath, bool isUpdateOperation)
    {
        m_archivePath = archivePath;
        m_isUpdate = isUpdateOperation;
        m_auxMode = AuxMode::None;
        OutputScroll().Visibility(Visibility::Collapsed);
        OutputText().Text(L"");
        MessageText().Text(L"");
        MessageText().Visibility(Visibility::Collapsed);
        m_messages.clear();

        TitleText().Text(L"7-Zip");
        SubtitleText().Text(H(subtitle));
        ArchiveText().Text(H(archivePath));
        ProgressBar().Visibility(Visibility::Visible);
        ProgressBar().Value(0);
        CurrentItemText().Text(L"");
        OpenFolderButton().Visibility(Visibility::Collapsed);
        CancelButton().IsEnabled(true);
        CancelButton().Visibility(Visibility::Visible);
        CloseButton().Visibility(Visibility::Collapsed);

        ResetProgressStats();
        m_operationTitle = subtitle;
        m_statusPhase = isUpdateOperation
            ? LocalizePhase(L"Preparing")
            : UI::GetUiString(m_testMode ? UI::UiString::StatusTesting : UI::UiString::StatusExtracting, m_uiLanguage);
        StatusText().Text(H(m_statusPhase));
        ConfigureStatRows();
        StartProgressClock();
        RefreshProgressView();

        if (!m_taskbarHwndReady)
        {
            InitializeTaskbar();
        }
        m_taskbar.SetIndeterminate();
    }

    void MainWindow::ResetProgressStats()
    {
        m_statTotalBytes = 0;
        m_statCompletedBytes = 0;
        m_statTotalItems = 0;
        m_statCompletedItems = 0;
        m_statProcessedBytes = 0;
        m_statPackedBytes = 0;
        m_statIndeterminate = (m_auxMode == AuxMode::Benchmark);
        m_operationTitle.clear();
        m_statusPhase.clear();
        m_canceling = false;
    }

    void MainWindow::ConfigureStatRows()
    {
        const bool isBenchmark = (m_auxMode == AuxMode::Benchmark);
        const bool isCompression = m_isUpdate && (m_updateAction == Core::UpdateAction::Add || m_updateAction == Core::UpdateAction::Update);
        const Visibility detailVisibility = isBenchmark ? Visibility::Collapsed : Visibility::Visible;
        RemainingRow().Visibility(detailVisibility);
        FilesRow().Visibility(detailVisibility);
        TotalSizeRow().Visibility(detailVisibility);
        SpeedRow().Visibility(Visibility::Visible);
        ProcessedRow().Visibility(Visibility::Visible);
        PackedRow().Visibility(isCompression ? Visibility::Visible : Visibility::Collapsed);
        RatioRow().Visibility(isCompression ? Visibility::Visible : Visibility::Collapsed);
    }

    void MainWindow::StartProgressClock()
    {
        m_progressStart = std::chrono::steady_clock::now();
        if (!m_refreshTimer)
        {
            m_refreshTimer = m_dispatcher.CreateTimer();
            m_refreshTimer.Interval(std::chrono::milliseconds(500));
            auto alive = m_alive;
            m_refreshTimer.Tick([this, alive](winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer const&, IInspectable const&)
            {
                if (!alive->load())
                {
                    return;
                }
                if (m_active || m_auxActive)
                {
                    RefreshProgressView();
                }
                else
                {
                    StopProgressClock();
                }
            });
        }
        if (!m_refreshTimer.IsRunning())
        {
            m_refreshTimer.Start();
        }
    }

    void MainWindow::StopProgressClock()
    {
        if (m_refreshTimer && m_refreshTimer.IsRunning())
        {
            m_refreshTimer.Stop();
        }
    }

    std::wstring MainWindow::LocalizePhase(const std::wstring& phase) const
    {
        UI::UiString id = UI::UiString::StatusPreparing;
        if (phase == L"Scanning files") id = UI::UiString::StatusScanningFiles;
        else if (phase == L"Opening archive") id = UI::UiString::StatusOpeningArchive;
        else if (phase == L"Creating archive") id = UI::UiString::StatusCreatingArchive;
        else if (phase == L"Updating archive") id = UI::UiString::StatusUpdatingArchive;
        else if (phase == L"Adding files") id = UI::UiString::StatusAddingFiles;
        else if (phase == L"Deleting items") id = UI::UiString::StatusDeletingItems;
        else if (phase == L"Deleting source files") id = UI::UiString::StatusDeletingSourceFiles;
        else if (phase == L"Hashing files") id = UI::UiString::StatusHashingFiles;
        else if (phase == L"Compressing") id = UI::UiString::StatusCompressing;
        else if (phase == L"Decompressing") id = UI::UiString::StatusDecompressing;
        else return phase;
        return UI::GetUiString(id, m_uiLanguage);
    }

    void MainWindow::UpdateWindowTitle(int percent)
    {
        std::wstring title;
        if (percent >= 0)
        {
            title = std::to_wstring(percent) + L"% ";
        }
        if (!m_operationTitle.empty())
        {
            title += m_operationTitle + L" - ";
        }
        title += L"7-Zip";
        if (ToStd(Title()) != title)
        {
            Title(H(title));
        }
    }

    void MainWindow::RefreshProgressView()
    {
        if (!m_active && !m_auxActive)
        {
            return;
        }
        const auto elapsedTicks = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - m_progressStart).count();
        const std::uint64_t elapsedMs = elapsedTicks > 0 ? static_cast<std::uint64_t>(elapsedTicks) : 0;
        ElapsedValue().Text(H(UI::FormatDuration(elapsedMs / 1000)));

        const std::uint64_t activityBytes = m_statCompletedBytes > 0 ? m_statCompletedBytes : m_statProcessedBytes;
        std::uint64_t bytesPerSec = 0;
        if (activityBytes > 0 && elapsedMs > 0)
        {
            bytesPerSec = activityBytes * 1000 / elapsedMs;
        }
        SpeedValue().Text(H(bytesPerSec > 0 ? UI::FormatByteSize(bytesPerSec) + L"/s" : L"\u2014"));

        std::wstring remainingText = L"\u2014";
        if (m_statTotalBytes > 0)
        {
            if (m_statCompletedBytes >= m_statTotalBytes)
            {
                remainingText = UI::FormatDuration(0);
            }
            else if (m_statCompletedBytes > 0 && elapsedMs > 0)
            {
                const double remainingMs = static_cast<double>(elapsedMs) * static_cast<double>(m_statTotalBytes - m_statCompletedBytes) / static_cast<double>(m_statCompletedBytes);
                remainingText = UI::FormatDuration(static_cast<std::uint64_t>(remainingMs / 1000.0));
            }
        }
        RemainingValue().Text(H(remainingText));

        if (m_statTotalItems > 0)
        {
            FilesValue().Text(H(UI::FormatCount(m_statCompletedItems) + L" / " + UI::FormatCount(m_statTotalItems)));
        }
        else if (m_statCompletedItems > 0)
        {
            FilesValue().Text(H(UI::FormatCount(m_statCompletedItems)));
        }
        else
        {
            FilesValue().Text(L"\u2014");
        }

        TotalSizeValue().Text(H(m_statTotalBytes > 0 ? UI::FormatByteSize(m_statTotalBytes) : L"\u2014"));
        ProcessedValue().Text(H(UI::FormatByteSize(m_statProcessedBytes)));
        PackedValue().Text(H(m_statPackedBytes > 0 ? UI::FormatByteSize(m_statPackedBytes) : L"\u2014"));
        if (m_statProcessedBytes > 0 && m_statPackedBytes > 0)
        {
            const std::uint64_t ratio = m_statPackedBytes * 100 / m_statProcessedBytes;
            RatioValue().Text(H(std::to_wstring(ratio) + L"%"));
        }
        else
        {
            RatioValue().Text(L"\u2014");
        }

        double percent = 0.0;
        bool determined = false;
        if (!m_statIndeterminate)
        {
            if (m_statTotalBytes > 0)
            {
                determined = true;
                const std::uint64_t clamped = (std::min)(m_statCompletedBytes, m_statTotalBytes);
                percent = 100.0 * static_cast<double>(clamped) / static_cast<double>(m_statTotalBytes);
            }
            else if (m_statTotalItems > 0)
            {
                determined = true;
                const std::uint64_t clamped = (std::min)(m_statCompletedItems, m_statTotalItems);
                percent = 100.0 * static_cast<double>(clamped) / static_cast<double>(m_statTotalItems);
            }
        }
        if (determined)
        {
            percent = (std::min)(100.0, (std::max)(0.0, percent));
            ProgressBar().IsIndeterminate(false);
            ProgressBar().Value(percent);
            if (m_statTotalBytes > 0)
            {
                m_taskbar.SetProgress(m_statCompletedBytes, m_statTotalBytes);
            }
            else
            {
                m_taskbar.SetProgress(m_statCompletedItems, m_statTotalItems);
            }
            UpdateWindowTitle(static_cast<int>(percent));
        }
        else
        {
            ProgressBar().IsIndeterminate(true);
            m_taskbar.SetIndeterminate();
            UpdateWindowTitle(-1);
        }
    }

    void MainWindow::ResizeProgressWindow()
    {
        try
        {
            double scale = 1.0;
            if (auto const root = RootGrid().XamlRoot())
            {
                scale = root.RasterizationScale();
            }
            if (scale <= 0.0)
            {
                scale = 1.0;
            }
            winrt::Windows::Graphics::SizeInt32 size{};
            size.Width = static_cast<std::int32_t>(620.0 * scale + 0.5);
            size.Height = static_cast<std::int32_t>(480.0 * scale + 0.5);
            this->AppWindow().Resize(size);
        }
        catch (...)
        {
        }
    }

    void MainWindow::StartUpdateOperation(Core::UpdateRequest request)
    {
        m_active = true;
        m_isUpdate = true;
        m_updateAction = request.action;
        m_testMode = false;
        m_archivePath = request.archivePath;
        m_outputDir = UI::GetParentPath(request.archivePath);
        m_messages.clear();

        std::wstring subtitle = UI::GetUiString(UI::UiString::SubtitleUpdatingArchive, m_uiLanguage);
        switch (request.action)
        {
        case Core::UpdateAction::Add: subtitle = UI::GetUiString(UI::UiString::SubtitleCompressing, m_uiLanguage); break;
        case Core::UpdateAction::Update: subtitle = UI::GetUiString(UI::UiString::SubtitleUpdatingArchive, m_uiLanguage); break;
        case Core::UpdateAction::Delete: subtitle = UI::GetUiString(UI::UiString::SubtitleDeletingItems, m_uiLanguage); break;
        case Core::UpdateAction::Rename: subtitle = UI::GetUiString(UI::UiString::SubtitleRenamingItems, m_uiLanguage); break;
        }
        ShowProgressUi(subtitle, request.archivePath, true);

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
                UpdateProgressUi(progress);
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
                AppendMessage(message);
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

    void MainWindow::UpdateProgressUi(const Core::UpdateProgress& progress)
    {
        if (!m_active || !m_isUpdate)
        {
            return;
        }
        if (!progress.phase.empty() && !m_canceling)
        {
            const std::wstring phase = LocalizePhase(progress.phase);
            if (phase != m_statusPhase)
            {
                m_statusPhase = phase;
                StatusText().Text(H(phase));
            }
        }
        if (!progress.currentItem.empty())
        {
            CurrentItemText().Text(H(progress.currentItem));
        }
        m_statTotalBytes = progress.totalBytes;
        m_statCompletedBytes = progress.completedBytes;
        m_statTotalItems = progress.totalItems;
        m_statCompletedItems = progress.completedItems;
        m_statProcessedBytes = progress.processedBytes > 0 ? progress.processedBytes : progress.completedBytes;
        m_statPackedBytes = progress.packedBytes;
        RefreshProgressView();
    }

    void MainWindow::OnUpdateDone(const Core::UpdateResult& result)
    {
        RefreshProgressView();
        m_active = false;
        StopProgressClock();
        m_taskbar.Clear();
        CancelButton().Visibility(Visibility::Collapsed);
        CloseButton().Visibility(Visibility::Visible);
        ProgressBar().IsIndeterminate(false);
        Title(H(L"7-Zip"));

        if (result.ok)
        {
            ProgressBar().Value(100);
            CurrentItemText().Text(L"");
            std::wstring status = L"Operation completed successfully.";
            if (m_updateAction == Core::UpdateAction::Add || m_updateAction == Core::UpdateAction::Update)
            {
                status += L"  Added: " + std::to_wstring(result.added) + L", updated: " + std::to_wstring(result.updated);
                if (result.archiveSize > 0)
                {
                    status += L", archive size: " + UI::FormatByteSize(result.archiveSize);
                }
                if (result.numVolumes > 1)
                {
                    status += L", volumes: " + std::to_wstring(result.numVolumes);
                }
                status += L".";
            }
            else if (m_updateAction == Core::UpdateAction::Delete)
            {
                status += L"  Deleted: " + std::to_wstring(result.deleted) + L".";
            }
            else
            {
                status = L"Renamed successfully.";
            }
            if (result.errors > 0)
            {
                status += L"  Warnings: " + std::to_wstring(result.errors) + L".";
            }
            StatusText().Text(H(status));
            SubtitleText().Text(H(UI::GetUiString(UI::UiString::StatusCompleted, m_uiLanguage)));
            OpenFolderButton().Visibility((!m_outputDir.empty() && Core::IsDirectory(m_outputDir)) ? Visibility::Visible : Visibility::Collapsed);
            ShowToastNotification(UI::GetUiString(UI::UiString::StatusCompleted, m_uiLanguage), status);
        }
        else if (result.canceled)
        {
            StatusText().Text(L"Operation canceled by user.");
            SubtitleText().Text(H(UI::GetUiString(UI::UiString::StatusCanceled, m_uiLanguage)));
        }
        else
        {
            StatusText().Text(H(L"Operation failed (" + UI::FormatExitCode(result.exitCode) + L"): " + result.errorMessage));
            SubtitleText().Text(H(UI::GetUiString(UI::UiString::StatusFailed, m_uiLanguage)));
            if (m_messages.empty() && !result.errorMessage.empty())
            {
                AppendMessage(result.errorMessage);
            }
        }
    }

    void MainWindow::UpdateProgress(const Core::ExtractProgress& progress)
    {
        if (!m_active)
        {
            return;
        }
        if (!progress.currentItem.empty())
        {
            CurrentItemText().Text(H(progress.currentItem));
        }
        m_statTotalBytes = progress.totalBytes;
        m_statCompletedBytes = progress.completedBytes;
        m_statTotalItems = progress.totalFiles;
        m_statCompletedItems = progress.completedFiles;
        m_statProcessedBytes = progress.completedBytes;
        m_statPackedBytes = 0;
        RefreshProgressView();
    }

    void MainWindow::AppendMessage(const std::wstring& message)
    {
        m_messages.push_back(message);
        std::wstring text;
        for (const auto& item : m_messages)
        {
            if (!text.empty())
            {
                text += L"\n";
            }
            text += item;
        }
        MessageText().Text(H(text));
        MessageText().Visibility(Visibility::Visible);
    }

    void MainWindow::OnDone(const Core::ExtractResult& result)
    {
        RefreshProgressView();
        m_active = false;
        StopProgressClock();
        m_taskbar.Clear();
        CancelButton().Visibility(Visibility::Collapsed);
        CloseButton().Visibility(Visibility::Visible);
        ProgressBar().IsIndeterminate(false);
        Title(H(L"7-Zip"));

        if (result.ok)
        {
            ProgressBar().Value(100);
            CurrentItemText().Text(L"");
            std::wstring status = result.testMode ? L"Archive test completed successfully." : L"Extraction completed successfully.";
            status += L"  " + UI::FormatCount(result.files) + L" files, "
                + UI::FormatCount(result.folders) + L" folders, "
                + UI::FormatByteSize(result.unpackSize) + L".";
            StatusText().Text(H(status));
            SubtitleText().Text(H(UI::GetUiString(UI::UiString::StatusCompleted, m_uiLanguage)));
            OpenFolderButton().Visibility((!result.testMode && !m_outputDir.empty() && Core::IsDirectory(m_outputDir)) ? Visibility::Visible : Visibility::Collapsed);
            ShowToastNotification(UI::GetUiString(result.testMode ? UI::UiString::TitleTesting : UI::UiString::TitleExtracting, m_uiLanguage), status);
        }
        else if (result.canceled)
        {
            StatusText().Text(L"Operation canceled by user.");
            SubtitleText().Text(H(UI::GetUiString(UI::UiString::StatusCanceled, m_uiLanguage)));
        }
        else
        {
            StatusText().Text(H(L"Operation failed (" + UI::FormatExitCode(result.exitCode) + L"): " + result.errorMessage));
            SubtitleText().Text(H(UI::GetUiString(UI::UiString::StatusFailed, m_uiLanguage)));
            if (m_messages.empty() && !result.errorMessage.empty())
            {
                AppendMessage(result.errorMessage);
            }
        }
    }

    void MainWindow::OnCancelClick(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_active)
        {
            return;
        }
        CancelButton().IsEnabled(false);
        m_canceling = true;
        m_statusPhase = UI::GetUiString(UI::UiString::StatusCanceling, m_uiLanguage);
        StatusText().Text(H(m_statusPhase));
        if (m_auxMode != AuxMode::None)
        {
            m_auxCancel.store(true);
        }
        else if (m_isUpdate)
        {
            m_update.Cancel();
        }
        else
        {
            m_extract.Cancel();
        }
    }

    void MainWindow::OnCloseClick(IInspectable const&, RoutedEventArgs const&)
    {
        Close();
    }

    void MainWindow::OnOpenFolderClick(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_outputDir.empty() && Core::IsDirectory(m_outputDir))
        {
            const HINSTANCE res = ::ShellExecuteW(nullptr, L"open", m_outputDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            (void)res;
        }
    }

    // ---- Phase 3: hashing / benchmark ----

    void MainWindow::StopAux()
    {
        m_auxCancel.store(true);
        if (m_auxThread.joinable())
        {
            m_auxThread.join();
        }
        m_auxMode = AuxMode::None;
        m_auxActive = false;
        m_auxCancel.store(false);
    }

    void MainWindow::ShowAuxUi(const std::wstring& subtitle, const std::wstring& summary)
    {
        m_isUpdate = false;
        MessageText().Text(L"");
        MessageText().Visibility(Visibility::Collapsed);
        OutputText().Text(L"");
        OutputScroll().Visibility(Visibility::Collapsed);
        m_messages.clear();

        TitleText().Text(L"7-Zip");
        SubtitleText().Text(H(subtitle));
        ArchiveText().Text(H(summary));
        ProgressBar().Visibility(Visibility::Visible);
        ProgressBar().Value(0);
        CurrentItemText().Text(L"");
        OpenFolderButton().Visibility(Visibility::Collapsed);
        CancelButton().IsEnabled(true);
        CancelButton().Visibility(Visibility::Visible);
        CloseButton().Visibility(Visibility::Collapsed);

        ResetProgressStats();
        m_operationTitle = subtitle;
        m_statusPhase = LocalizePhase(L"Preparing");
        StatusText().Text(H(m_statusPhase));
        ConfigureStatRows();
        StartProgressClock();
        RefreshProgressView();

        if (!m_taskbarHwndReady)
        {
            InitializeTaskbar();
        }
        m_taskbar.SetIndeterminate();
    }

    void MainWindow::RefreshOutputText()
    {
        std::wstring text;
        for (size_t i = 0; i < m_outputLines.size(); ++i)
        {
            if (i != 0)
            {
                text += L"\r\n";
            }
            text += m_outputLines[i];
        }
        OutputText().Text(H(text));
        OutputScroll().Visibility(Visibility::Visible);
    }

    void MainWindow::AppendOutputLine(const std::wstring& line)
    {
        if (m_outputLines.size() >= 600)
        {
            m_outputLines.erase(m_outputLines.begin(), m_outputLines.begin() + 100);
        }
        m_outputLines.push_back(line);
        RefreshOutputText();
    }

    void MainWindow::StartHash(Core::HashRequest request)
    {
        StopAux();
        m_auxMode = AuxMode::Hash;
        m_auxActive = true;
        m_auxCancel.store(false);
        m_outputLines.clear();

        std::wstring methodsText;
        for (const auto& method : request.methods)
        {
            if (!methodsText.empty())
            {
                methodsText += L", ";
            }
            methodsText += method;
        }
        if (methodsText.empty())
        {
            methodsText = L"CRC32";
        }
        const std::wstring summary = L"Files: " + UI::FormatCount(request.items.size()) + L"   Methods: " + methodsText;
        ShowAuxUi(UI::GetUiString(UI::UiString::TitleHashing, m_uiLanguage), summary);

        auto alive = m_alive;
        auto dispatcher = m_dispatcher;

        Core::HashCallbacks callbacks;
        callbacks.isCanceled = [this]() -> bool { return m_auxCancel.load(); };
        callbacks.onProgress = [this, alive, dispatcher](const Core::HashProgress& progress)
        {
            dispatcher.TryEnqueue([this, alive, progress]()
            {
                if (alive->load())
                {
                    OnHashProgress(progress);
                }
            });
        };
        callbacks.onMessage = [this, alive, dispatcher](const std::wstring& message)
        {
            dispatcher.TryEnqueue([this, alive, message]()
            {
                if (alive->load())
                {
                    AppendMessage(message);
                }
            });
        };
        callbacks.onEntry = [this, alive, dispatcher](const Core::HashEntry& entry)
        {
            const std::wstring line = BuildHashEntryLine(entry);
            dispatcher.TryEnqueue([this, alive, line]()
            {
                if (alive->load())
                {
                    AppendOutputLine(line);
                }
            });
        };

        m_auxThread = std::thread([this, alive, dispatcher, request = std::move(request), callbacks = std::move(callbacks)]() mutable
        {
            Core::HashResult result;
            try
            {
                result = Core::ComputeHashes(request, callbacks);
            }
            catch (...)
            {
                result.ok = false;
                result.exitCode = 2;
                result.errorMessage = L"Unexpected error";
            }
            dispatcher.TryEnqueue([this, alive, result = std::move(result)]() mutable
            {
                if (alive->load())
                {
                    OnHashDone(result);
                }
            });
        });
    }

    void MainWindow::OnHashProgress(const Core::HashProgress& progress)
    {
        if (!m_auxActive || m_auxMode != AuxMode::Hash)
        {
            return;
        }
        if (!progress.phase.empty() && !m_canceling)
        {
            const std::wstring phase = LocalizePhase(progress.phase);
            if (phase != m_statusPhase)
            {
                m_statusPhase = phase;
                StatusText().Text(H(phase));
            }
        }
        if (!progress.currentItem.empty())
        {
            CurrentItemText().Text(H(progress.currentItem));
        }
        m_statTotalBytes = progress.totalBytes;
        m_statCompletedBytes = progress.completedBytes;
        m_statTotalItems = progress.totalFiles;
        m_statCompletedItems = progress.completedFiles;
        m_statProcessedBytes = progress.completedBytes;
        m_statPackedBytes = 0;
        RefreshProgressView();
    }

    void MainWindow::OnHashDone(const Core::HashResult& result)
    {
        RefreshProgressView();
        m_auxActive = false;
        StopProgressClock();
        m_taskbar.Clear();
        m_auxMode = AuxMode::None;
        CancelButton().Visibility(Visibility::Collapsed);
        CloseButton().Visibility(Visibility::Visible);
        ProgressBar().IsIndeterminate(false);
        Title(H(L"7-Zip"));

        if (result.ok)
        {
            ProgressBar().Value(100);
            CurrentItemText().Text(L"");
            if (!result.totalHashes.empty())
            {
                std::wstring totalLine = L"Total: ";
                for (const auto& value : result.totalHashes)
                {
                    if (totalLine.size() > 7)
                    {
                        totalLine += L"  ";
                    }
                    totalLine += value.name + L": " + value.hex;
                }
                AppendOutputLine(totalLine);
            }
            std::wstring status = L"Hashed " + UI::FormatCount(result.files) + L" files ("
                + UI::FormatCount(result.dirs) + L" folders), " + UI::FormatByteSize(result.totalBytes) + L".";
            if (result.errors > 0)
            {
                status += L"  Errors: " + std::to_wstring(result.errors) + L".";
            }
            StatusText().Text(H(status));
            SubtitleText().Text(H(UI::GetUiString(UI::UiString::StatusCompleted, m_uiLanguage)));
            ShowToastNotification(UI::GetUiString(UI::UiString::TitleHashing, m_uiLanguage), status);
        }
        else if (result.canceled)
        {
            StatusText().Text(L"Operation canceled by user.");
            SubtitleText().Text(H(UI::GetUiString(UI::UiString::StatusCanceled, m_uiLanguage)));
        }
        else
        {
            StatusText().Text(H(L"Hashing failed (" + UI::FormatExitCode(result.exitCode) + L"): " + result.errorMessage));
            SubtitleText().Text(H(UI::GetUiString(UI::UiString::StatusFailed, m_uiLanguage)));
            if (m_messages.empty() && !result.errorMessage.empty())
            {
                AppendMessage(result.errorMessage);
            }
            if (!result.errorMessage.empty())
            {
                AppendOutputLine(L"Error: " + result.errorMessage);
            }
        }
    }

    void MainWindow::StartBenchmark(Core::BenchmarkRequest request)
    {
        StopAux();
        m_auxMode = AuxMode::Benchmark;
        m_auxActive = true;
        m_auxCancel.store(false);
        m_outputLines.clear();

        ShowAuxUi(UI::GetUiString(UI::UiString::TitleBenchmark, m_uiLanguage), UI::GetUiString(UI::UiString::SubtitleBenchmark, m_uiLanguage));

        auto alive = m_alive;
        auto dispatcher = m_dispatcher;

        Core::BenchmarkCallbacks callbacks;
        callbacks.isCanceled = [this]() -> bool { return m_auxCancel.load(); };
        callbacks.onProgress = [this, alive, dispatcher](const Core::BenchmarkProgress& progress)
        {
            dispatcher.TryEnqueue([this, alive, progress]()
            {
                if (alive->load())
                {
                    OnBenchProgress(progress);
                }
            });
        };
        callbacks.onLogLine = [this, alive, dispatcher](const std::wstring& line)
        {
            dispatcher.TryEnqueue([this, alive, line]()
            {
                if (alive->load())
                {
                    AppendOutputLine(line);
                }
            });
        };

        m_auxThread = std::thread([this, alive, dispatcher, request = std::move(request), callbacks = std::move(callbacks)]() mutable
        {
            Core::BenchmarkResult result;
            try
            {
                result = Core::RunBenchmark(request, callbacks);
            }
            catch (...)
            {
                result.ok = false;
                result.exitCode = 2;
                result.errorMessage = L"Unexpected error";
            }
            dispatcher.TryEnqueue([this, alive, result = std::move(result)]() mutable
            {
                if (alive->load())
                {
                    OnBenchDone(result);
                }
            });
        });
    }

    void MainWindow::OnBenchProgress(const Core::BenchmarkProgress& progress)
    {
        if (!m_auxActive || m_auxMode != AuxMode::Benchmark)
        {
            return;
        }
        if (!progress.phase.empty() && !m_canceling)
        {
            const std::wstring phase = LocalizePhase(progress.phase);
            if (phase != m_statusPhase)
            {
                m_statusPhase = phase;
                StatusText().Text(H(phase));
            }
        }
        if (!progress.currentLine.empty())
        {
            CurrentItemText().Text(H(progress.currentLine));
        }
        m_statProcessedBytes = progress.processedBytes;
        m_statCompletedBytes = progress.processedBytes;
        RefreshProgressView();
    }

    void MainWindow::OnBenchDone(const Core::BenchmarkResult& result)
    {
        RefreshProgressView();
        m_auxActive = false;
        StopProgressClock();
        m_taskbar.Clear();
        m_auxMode = AuxMode::None;
        CancelButton().Visibility(Visibility::Collapsed);
        CloseButton().Visibility(Visibility::Visible);
        ProgressBar().IsIndeterminate(false);
        Title(H(L"7-Zip"));

        if (result.ok)
        {
            ProgressBar().Value(100);
            CurrentItemText().Text(L"");
            if (!result.entries.empty())
            {
                AppendOutputLine(L"");
                AppendOutputLine(L"Results:");
                for (const auto& entry : result.entries)
                {
                    std::wstring line = entry.decode ? L"Decompress:  " : L"Compress:    ";
                    line += L"Speed " + UI::FormatByteSize(entry.speedBytesPerSec) + L"/s";
                    line += L"   CPU " + std::to_wstring(entry.cpuUsagePercent) + L"%";
                    line += L"   Iterations: " + std::to_wstring(entry.iterations);
                    if (entry.unpackSize > 0)
                    {
                        line += L"   Processed: " + UI::FormatByteSize(entry.unpackSize);
                    }
                    AppendOutputLine(line);
                }
            }
            StatusText().Text(L"Benchmark completed.");
            SubtitleText().Text(H(UI::GetUiString(UI::UiString::StatusCompleted, m_uiLanguage)));
            ShowToastNotification(UI::GetUiString(UI::UiString::TitleBenchmark, m_uiLanguage), UI::GetUiString(UI::UiString::StatusCompleted, m_uiLanguage));
        }
        else if (result.canceled)
        {
            StatusText().Text(L"Operation canceled by user.");
            SubtitleText().Text(H(UI::GetUiString(UI::UiString::StatusCanceled, m_uiLanguage)));
        }
        else
        {
            StatusText().Text(H(L"Benchmark failed (" + UI::FormatExitCode(result.exitCode) + L"): " + result.errorMessage));
            SubtitleText().Text(H(UI::GetUiString(UI::UiString::StatusFailed, m_uiLanguage)));
            if (m_messages.empty() && !result.errorMessage.empty())
            {
                AppendMessage(result.errorMessage);
            }
            if (!result.errorMessage.empty())
            {
                AppendOutputLine(L"Error: " + result.errorMessage);
            }
        }
    }

    // ---- Phase 5: settings, theme, localization, taskbar, shortcuts ----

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
        UI::SaveSettingsFile(m_settingsPath, m_settings);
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

    void MainWindow::ApplyLanguage()
    {
        m_uiLanguage = UI::ResolveUiLanguage(m_settings.language);
        auto T = [this](UI::UiString id) { return UI::GetUiString(id, m_uiLanguage); };
        auto setName = [](auto const& element, const std::wstring& text)
        {
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(element, H(text));
        };

        ElapsedLabel().Text(H(T(UI::UiString::LabelElapsed)));
        RemainingLabel().Text(H(T(UI::UiString::LabelRemaining)));
        FilesLabel().Text(H(T(UI::UiString::LabelFiles)));
        TotalSizeLabel().Text(H(T(UI::UiString::LabelTotalSize)));
        SpeedLabel().Text(H(T(UI::UiString::LabelSpeed)));
        ProcessedLabel().Text(H(T(UI::UiString::LabelProcessed)));
        PackedLabel().Text(H(T(UI::UiString::LabelPackedSize)));
        RatioLabel().Text(H(T(UI::UiString::LabelRatio)));

        OpenFolderButton().Content(winrt::box_value(H(T(UI::UiString::ButtonOpenFolder))));
        CancelButton().Content(winrt::box_value(H(T(UI::UiString::ButtonCancel))));
        CloseButton().Content(winrt::box_value(H(T(UI::UiString::ButtonClose))));
        setName(ProgressBar(), m_uiLanguage == UI::UiLanguage::Chinese ? L"进度" : L"Progress");
        setName(CurrentItemText(), m_uiLanguage == UI::UiLanguage::Chinese ? L"当前项目" : L"Current item");
        setName(StatusText(), m_uiLanguage == UI::UiLanguage::Chinese ? L"状态" : L"Status");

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
    }

    void MainWindow::SetupKeyboardAccelerators()
    {
        RootGrid().KeyDown({ this, &MainWindow::OnRootKeyDown });
    }

    void MainWindow::OnRootKeyDown(IInspectable const&, KeyRoutedEventArgs const& args)
    {
        if (args.Key() == winrt::Windows::System::VirtualKey::Escape)
        {
            if (m_active)
            {
                OnCancelClick(nullptr, nullptr);
                args.Handled(true);
            }
            else if (CloseButton().Visibility() == Visibility::Visible)
            {
                Close();
                args.Handled(true);
            }
        }
    }

    // ---- prompts ----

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

    // ---- -ad dialogs: Add to archive / Extract files... ----

    void MainWindow::ShowAddDialog(Core::UpdateRequest request, const std::wstring& initialFormat, bool appendExtension)
    {
        m_pendingAddRequest = std::move(request);
        m_pendingAddAppendExtension = appendExtension;

        const bool zh = (m_uiLanguage == UI::UiLanguage::Chinese);
        AddDialogTitle().Text(H(zh ? L"添加到压缩包" : L"Add to archive"));
        AddDialogArchiveLabel().Text(H(zh ? L"压缩包" : L"Archive"));
        AddDialogFormatLabel().Text(H(zh ? L"压缩包格式" : L"Archive format"));
        AddDialogLevelLabel().Text(H(zh ? L"压缩级别" : L"Compression level"));
        AddDialogPasswordLabel().Text(H(zh ? L"密码（可选）" : L"Password (optional)"));
        AddDialogInfo().Text(H(zh ? L"将所选项目添加到新压缩包或已有压缩包中。" : L"Adds the selected items to a new or existing archive."));
        AddDialogOkButton().Content(winrt::box_value(H(zh ? L"确定" : L"OK")));
        AddDialogCancelButton().Content(winrt::box_value(H(zh ? L"取消" : L"Cancel")));

        AddDialogArchiveBox().Text(H(m_pendingAddRequest.archivePath));
        AddDialogPasswordBox().Password(L"");

        AddDialogFormatCombo().Items().Clear();
        const auto& formats = UI::GetCompressFormats();
        int formatIndex = 0;
        for (size_t i = 0; i < formats.size(); ++i)
        {
            AddDialogFormatCombo().Items().Append(winrt::box_value(H(formats[i].displayName)));
            if (EqualsNoCase(formats[i].id, initialFormat))
            {
                formatIndex = static_cast<int>(i);
            }
        }
        AddDialogFormatCombo().SelectedIndex(formatIndex);

        static const int kLevels[] = { 0, 1, 3, 5, 7, 9 };
        (void)kLevels;
        AddDialogLevelCombo().Items().Clear();
        for (UI::UiString id : { UI::UiString::LevelStore, UI::UiString::LevelFastest, UI::UiString::LevelFast, UI::UiString::LevelNormal, UI::UiString::LevelMaximum, UI::UiString::LevelUltra })
        {
            AddDialogLevelCombo().Items().Append(winrt::box_value(H(UI::GetUiString(id, m_uiLanguage))));
        }
        AddDialogLevelCombo().SelectedIndex(3);

        AddDialogOverlay().Visibility(Visibility::Visible);
        AddDialogArchiveBox().Focus(FocusState::Programmatic);
    }

    void MainWindow::OnAddDialogOkClick(IInspectable const&, RoutedEventArgs const&)
    {
        Core::UpdateRequest request = std::move(m_pendingAddRequest);
        m_pendingAddRequest = {};

        std::wstring archivePath = TrimText(ToStd(AddDialogArchiveBox().Text()));
        if (archivePath.empty())
        {
            return;
        }
        archivePath = MakeFullPath(archivePath);

        const auto& formats = UI::GetCompressFormats();
        const int formatIndex = AddDialogFormatCombo().SelectedIndex();
        std::wstring format = (formatIndex >= 0 && static_cast<size_t>(formatIndex) < formats.size())
            ? formats[static_cast<size_t>(formatIndex)].id
            : std::wstring(L"7z");
        if (m_pendingAddAppendExtension)
        {
            const std::wstring newExt = DefaultExtensionForFormat(format);
            // The dialog is pre-filled with a ".7z" name; follow the selected format.
            if (!HasFileExtension(archivePath))
            {
                archivePath += newExt;
            }
            else if (archivePath.size() > 3 && ::CompareStringOrdinal(archivePath.c_str() + archivePath.size() - 3, 3, L".7z", 3, TRUE) == CSTR_EQUAL)
            {
                archivePath = archivePath.substr(0, archivePath.size() - 3) + newExt;
            }
        }

        static const int kLevels[] = { 0, 1, 3, 5, 7, 9 };
        const int levelIndex = AddDialogLevelCombo().SelectedIndex();
        const int level = (levelIndex >= 0 && levelIndex < static_cast<int>(std::size(kLevels))) ? kLevels[levelIndex] : 5;

        request.archivePath = archivePath;
        request.compress.format = format;
        request.compress.level = level;
        const std::wstring password = ToStd(AddDialogPasswordBox().Password());
        if (!password.empty())
        {
            request.compress.passwordDefined = true;
            request.compress.password = password;
        }

        AddDialogOverlay().Visibility(Visibility::Collapsed);
        AddDialogPasswordBox().Password(L"");
        m_pendingAddAppendExtension = false;
        StartUpdateOperation(std::move(request));
    }

    void MainWindow::OnAddDialogCancelClick(IInspectable const&, RoutedEventArgs const&)
    {
        AddDialogOverlay().Visibility(Visibility::Collapsed);
        m_pendingAddRequest = {};
        m_pendingAddAppendExtension = false;
        Close();
    }

    void MainWindow::ShowExtractDialog(Core::ExtractRequest request)
    {
        m_pendingExtractRequest = std::move(request);

        const bool zh = (m_uiLanguage == UI::UiLanguage::Chinese);
        ExtractDialogTitle().Text(H(zh ? L"解压" : L"Extract"));
        ExtractDialogArchiveText().Text(H(m_pendingExtractRequest.archivePath));
        ExtractDialogPathLabel().Text(H(zh ? L"目标文件夹" : L"Output folder"));
        ExtractDialogOverwriteLabel().Text(H(zh ? L"覆盖模式" : L"Overwrite mode"));
        ExtractDialogOkButton().Content(winrt::box_value(H(zh ? L"确定" : L"OK")));
        ExtractDialogCancelButton().Content(winrt::box_value(H(zh ? L"取消" : L"Cancel")));

        ExtractDialogPathBox().Text(H(m_pendingExtractRequest.outputDir));

        ExtractDialogOverwriteCombo().Items().Clear();
        ExtractDialogOverwriteCombo().Items().Append(winrt::box_value(H(zh ? L"询问" : L"Ask")));
        ExtractDialogOverwriteCombo().Items().Append(winrt::box_value(H(zh ? L"覆盖" : L"Overwrite")));
        ExtractDialogOverwriteCombo().Items().Append(winrt::box_value(H(zh ? L"跳过" : L"Skip")));
        ExtractDialogOverwriteCombo().Items().Append(winrt::box_value(H(zh ? L"自动重命名" : L"Auto rename")));
        int overwriteIndex = 0;
        switch (m_pendingExtractRequest.overwriteMode)
        {
        case Core::OverwriteMode::Overwrite: overwriteIndex = 1; break;
        case Core::OverwriteMode::Skip: overwriteIndex = 2; break;
        case Core::OverwriteMode::AutoRename: overwriteIndex = 3; break;
        case Core::OverwriteMode::Ask:
        default: overwriteIndex = 0; break;
        }
        ExtractDialogOverwriteCombo().SelectedIndex(overwriteIndex);

        ExtractDialogOverlay().Visibility(Visibility::Visible);
        ExtractDialogPathBox().Focus(FocusState::Programmatic);
    }

    void MainWindow::OnExtractDialogOkClick(IInspectable const&, RoutedEventArgs const&)
    {
        Core::ExtractRequest request = std::move(m_pendingExtractRequest);
        m_pendingExtractRequest = {};

        std::wstring output = TrimText(ToStd(ExtractDialogPathBox().Text()));
        if (output.size() >= 2 && output.front() == L'"' && output.back() == L'"')
        {
            output = output.substr(1, output.size() - 2);
        }
        if (output.empty())
        {
            return;
        }
        // Keep a "*" component intact: Core replaces it with the archive name.
        if (output.find(L'*') == std::wstring::npos)
        {
            output = MakeFullPath(output);
        }

        static const Core::OverwriteMode kModes[] = {
            Core::OverwriteMode::Ask, Core::OverwriteMode::Overwrite,
            Core::OverwriteMode::Skip, Core::OverwriteMode::AutoRename };
        const int modeIndex = ExtractDialogOverwriteCombo().SelectedIndex();
        request.outputDir = output;
        request.overwriteMode = (modeIndex >= 0 && modeIndex < 4) ? kModes[modeIndex] : Core::OverwriteMode::Ask;

        ExtractDialogOverlay().Visibility(Visibility::Collapsed);
        StartOperation(request, false);
    }

    void MainWindow::OnExtractDialogCancelClick(IInspectable const&, RoutedEventArgs const&)
    {
        ExtractDialogOverlay().Visibility(Visibility::Collapsed);
        m_pendingExtractRequest = {};
        Close();
    }
}
