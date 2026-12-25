#pragma once

#include "MainWindow.g.h"
#include "pch.h"

#include <atomic>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <vector>

#include <functional>

#include "CompressSettings.h"
#include "ExtractService.h"
#include "Localization.h"
#include "Settings.h"
#include "TaskbarProgress.h"
#include "NavigationHistory.h"
#include "PathUtil.h"
#include "UpdateService.h"
#include "CoreApi.h"

namespace Core = ::SevenZip::Core;
namespace UI = ::SevenZip::UI;

namespace winrt::SevenZip::Fm::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();

        // ---- Event handlers (wired from XAML) ----
        void OnBackClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnForwardClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnUpClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnRefreshClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddressQuerySubmitted(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const&, winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBoxQuerySubmittedEventArgs const&);
        void OnDriveChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnExtractClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnTestClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnFilterChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
        void OnSortHeaderClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnItemDoubleTapped(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Input::DoubleTappedRoutedEventArgs const&);
        void OnListKeyDown(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
        void OnSelectionChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnRootDragOver(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::DragEventArgs const&);
        void OnRootDrop(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::DragEventArgs const&);
        void OnDragItemsStarting(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Controls::DragItemsStartingEventArgs const&);
        void OnContextMenuOpening(winrt::Windows::Foundation::IInspectable const&, winrt::Windows::Foundation::IInspectable const&);
        void OnMenuOpenClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnExtractToFolderClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnExtractHereClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnExtractToNameClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnTestMenuClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCopyPathClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPropertiesClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCancelProgressClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCloseProgressClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnOpenFolderClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPasswordOkClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPasswordCancelClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPasswordKeyDown(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
        void OnOverwriteButtonClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnInfoCloseClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnClosed(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::WindowEventArgs const&);
        void OnAddClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCompressFormatChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnCompressOkClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCompressCancelClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnInputOkClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnInputCancelClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnInputKeyDown(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
        void OnMenuAddToArchiveClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnMenuRenameClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnMenuDeleteClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCopyClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCutClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPasteClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAboutClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSettingsClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSettingsOkClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSettingsCancelClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        // Add to archive dialog extras (ADD-01..ADD-11)
        void OnArchiveBrowseClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnArchiveHistoryChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnCompressOptionChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnCompressOptionTextChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
        void OnCompressCheckChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSfxCheckChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnShowPasswordChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCompressOptionsClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCompressOptionsOkClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCompressOptionsCancelClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCompressHelpClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCompressHelpCloseClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        struct Location
        {
            std::wstring path;       // local directory or archive file path
            bool isArchive = false;
            std::wstring innerPath;  // folder inside archive (no leading/trailing separators)
        };

        struct RawEntry
        {
            std::wstring name;
            std::wstring fullPath; // local full path, or archive-internal path
            bool isDir = false;
            bool isReparsePoint = false;
            bool hidden = false;
            bool fromArchive = false;
            bool encrypted = false;
            bool sizeDefined = false;
            std::uint64_t size = 0;
            bool modifiedDefined = false;
            std::uint64_t modified = 0;
            bool attributesDefined = false;
            std::uint32_t attributes = 0;
            bool crcDefined = false;
            std::uint32_t crc = 0;
            std::wstring method;
        };

        struct PasswordPromptRequest
        {
            std::promise<std::pair<bool, std::wstring>> promise;
            std::atomic<bool> answered{ false };

            void TryResolve(bool ok, std::wstring value)
            {
                bool expected = false;
                if (answered.compare_exchange_strong(expected, true))
                {
                    promise.set_value({ ok, std::move(value) });
                }
            }
        };

        struct OverwritePromptRequest
        {
            std::promise<Core::OverwriteAnswer> promise;
            std::atomic<bool> answered{ false };

            void TryResolve(Core::OverwriteAnswer answer)
            {
                bool expected = false;
                if (answered.compare_exchange_strong(expected, true))
                {
                    promise.set_value(answer);
                }
            }
        };

        // Navigation
        void NavigateLocal(std::wstring path, bool addHistory);
        winrt::fire_and_forget OpenArchiveAsync(std::wstring archivePath, std::wstring innerPath, bool addHistory, bool launchOnFailure, std::wstring archiveType = {});
        void LoadArchiveInner(std::wstring innerPath);
        void NavigateArchiveInner(std::wstring innerPath, bool addHistory);
        bool NavigateUp();
        void NavigateInitial();

        // View
        void SyncLocationUi();
        void UpdateAddress();
        void UpdateBreadcrumb();
        void UpdateNavigationButtons();
        void UpdateSortIndicators();
        void UpdateStatus();
        void RebuildView();
        void PopulateDrives();
        std::wstring CurrentDisplayPath() const;

        // Item actions
        winrt::SevenZip::Fm::FileItem SelectedItem();
        std::vector<winrt::SevenZip::Fm::FileItem> SelectedItems();
        void OpenItem(winrt::SevenZip::Fm::FileItem const& item);
        std::vector<std::wstring> SelectedArchivePaths();
        winrt::fire_and_forget PickFolderAndExtractAsync();
        void StartExtraction(std::vector<std::wstring> items, std::wstring outputDir, bool testMode);
        void StartExtractionFrom(std::wstring archivePath, std::vector<std::wstring> items, std::wstring outputDir, bool testMode, std::wstring password);

        // Extraction UI
        void ShowProgressOverlay(bool testMode);
        void OnProgressUpdate(const Core::ExtractProgress& progress);
        void AppendExtractMessage(const std::wstring& message);
        void OnExtractDone(const Core::ExtractResult& result);

        // Prompts (blocking helpers are called from worker threads)
        bool PromptPasswordBlocking(bool previousFailed, std::wstring& outPassword);
        Core::OverwriteAnswer PromptOverwriteBlocking(const Core::OverwriteQuery& query);
        void PresentPasswordPrompt(std::shared_ptr<PasswordPromptRequest> request, bool previousFailed);
        void PresentOverwritePrompt(std::shared_ptr<OverwritePromptRequest> request, const Core::OverwriteQuery& query);

        // In-app context menu (dynamic, modelled on original 7-Zip File Manager)
        void BuildContextMenu(winrt::Microsoft::UI::Xaml::Controls::MenuFlyout const& flyout);
        void PopulateSevenZipSubMenu(winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutSubItem const& menu, const std::vector<winrt::SevenZip::Fm::FileItem>& selected);
        winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutSubItem AppendHashSubMenu(winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutSubItem const& parent, const std::vector<std::wstring>& paths, bool localFiles);
        winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutSubItem BuildSystemSubMenu(const std::vector<std::wstring>& paths);
        void StartLocalHash(const std::vector<std::wstring>& paths, const std::vector<std::wstring>& methods, bool showTotalOnly);
        void QuickCompress(const std::vector<std::wstring>& paths, const std::wstring& format);
        void ExtractLocalArchive(std::wstring archivePath, int mode); // 0 = dialog, 1 = here, 2 = to subfolder, 3 = test
        winrt::fire_and_forget PickFolderAndExtractLocalAsync(std::wstring archivePath);
        winrt::fire_and_forget CopyMoveToFolderAsync(std::vector<std::wstring> paths, bool move);
        void OpenItemOutside(winrt::SevenZip::Fm::FileItem const& item, bool preferEditVerb);
        void CreateFolderOrFile(bool isFolder);
        void CreateLinkFromSelection();
        void SplitSelectedFile();
        void CombineSelectedFiles();
        void ShowHashResults(std::wstring title, std::wstring text);

        void ShowInfo(std::wstring title, std::wstring text);
        void LaunchShell(const std::wstring& path);
        winrt::fire_and_forget DragOutAsync(winrt::Windows::ApplicationModel::DataTransfer::DataPackage data, std::vector<std::wstring> paths);
        winrt::fire_and_forget DropAsync(winrt::Windows::ApplicationModel::DataTransfer::DataPackageView view, winrt::Microsoft::UI::Xaml::DragOperationDeferral deferral);

        // Phase 2: archive modification / clipboard / compress dialog
        struct ClipboardEntry
        {
            std::wstring archivePath; // empty for local disk items
            std::wstring innerPath;   // local full path or archive-internal path
        };

        struct ClipboardState
        {
            std::vector<ClipboardEntry> entries;
            bool cut = false;
        };

        // Phase 5: settings, theme, localization, taskbar, jump list
        void LoadSettings();
        void SaveSettings();
        void ApplySettingsToUi();
        void ApplyTheme();
        void ApplyBackdrop();
        void ApplyLanguage();
        void ApplyLanguageToCompressDialog();
        void ApplyWindowSizeFromSettings();
        void CenterWindowOnScreen();
        void InitializeTaskbar();
        void SetupKeyboardAccelerators();
        void AddRecentFileAndSave(const std::wstring& path);
        winrt::fire_and_forget UpdateJumpListAsync();
        std::wstring LocalizedExtractToTitle(const std::wstring& name) const;
        std::wstring LocalizedItemCount(size_t count) const;
        void RefreshCompressLevelAndThreadItems();

        void StartUpdate(Core::UpdateRequest request, bool reloadArchiveAfter);
        void ShowUpdateOverlay(const std::wstring& title, const std::wstring& subtitle, const std::wstring& archivePath);
        void OnUpdateProgress(const Core::UpdateProgress& progress);
        void OnUpdateDone(const Core::UpdateResult& result);

        void StartCompressDialog(std::vector<std::wstring> sources);
        void RefreshCompressFormatUi(bool updateExtension);
        void ShowCompressError(const std::wstring& message);
        std::vector<std::wstring> CurrentSelectionLocalPaths();

        bool ReadCompressSettingsFromUi(UI::CompressSettings& settings, std::wstring& error);
        void UpdateCompressMemoryEstimate();
        void RefreshCompressHistoryUi();
        void RefreshCompressLocalizedLists();
        void RefreshCompressEncryptionUi(const UI::CompressFormatInfo& format, bool resetSelection);

        void PromptInput(std::wstring title, std::wstring hint, std::wstring initial, std::function<void(bool, std::wstring)> callback);
        void FinishInput(bool ok, const std::wstring& text);
        void BeginRename();
        void DeleteSelected();
        void CopySelected(bool cut);
        void PasteIntoCurrent();
        bool PasteLocalItem(const std::wstring& sourcePath, const std::wstring& targetDir, bool move, std::wstring& resultPath);

        // State
        winrt::Microsoft::UI::Dispatching::DispatcherQueue m_dispatcher{ nullptr };
        std::shared_ptr<std::atomic<bool>> m_alive{ std::make_shared<std::atomic<bool>>(true) };
        bool m_closed = false;
        bool m_navStarted = false;

        Location m_location;
        UI::NavigationHistory<Location> m_history;
        std::vector<RawEntry> m_entries;
        int m_sortColumn = 0;
        bool m_sortAscending = true;
        std::wstring m_filter;
        size_t m_visibleCount = 0;
        bool m_suppressDriveEvent = false;
        std::vector<std::wstring> m_driveRoots;

        bool m_inArchive = false;
        std::wstring m_archivePath;
        std::wstring m_archiveType; // forced -t type for the opened archive (empty = auto)
        Core::ArchiveListing m_archiveListing;
        std::wstring m_archivePassword;
        bool m_openingArchive = false;

        UI::ExtractService m_extract;
        bool m_extractActive = false;
        bool m_extractTestMode = false;
        std::wstring m_extractArchivePath;
        std::wstring m_extractOutputDir;
        std::vector<std::wstring> m_extractMessages;

        UI::UpdateService m_update;

        UI::AppSettings m_settings;
        std::wstring m_settingsPath;
        UI::UiLanguage m_uiLanguage = UI::UiLanguage::English;
        UI::TaskbarProgress m_taskbar;
        bool m_taskbarHwndReady = false;
        bool m_applyingSettings = false;
        bool m_updateActive = false;
        Core::UpdateAction m_updateAction = Core::UpdateAction::Add;
        std::wstring m_updateArchivePath;
        std::wstring m_updateOutputDir;
        bool m_updateReloadArchive = false;
        std::vector<std::wstring> m_updateMessages;

        ClipboardState m_clipboard;
        std::vector<std::wstring> m_compressSources;
        std::wstring m_compressCurrentExt;
        bool m_compressFormatInitializing = false;
        bool m_compressUpdating = false;
        bool m_compressSfxAvailable = false;
        std::function<void(bool, std::wstring)> m_inputCallback;

        std::shared_ptr<PasswordPromptRequest> m_pendingPassword;
        std::shared_ptr<OverwritePromptRequest> m_pendingOverwrite;
    };
}

namespace winrt::SevenZip::Fm::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
