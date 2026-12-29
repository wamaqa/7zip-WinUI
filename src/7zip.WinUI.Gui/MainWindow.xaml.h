#pragma once

#include "MainWindow.g.h"
#include "pch.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "CoreApi.h"
#include "CompressSettings.h"
#include "ExtractService.h"
#include "Localization.h"
#include "Settings.h"
#include "TaskbarProgress.h"
#include "UpdateService.h"

namespace Core = ::SevenZip::Core;
namespace UI = ::SevenZip::UI;

namespace winrt::SevenZip::Gui::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();

        // Event handlers
        void OnCancelClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCloseClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnOpenFolderClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPasswordOkClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPasswordCancelClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPasswordKeyDown(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
        void OnOverwriteButtonClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnClosed(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::WindowEventArgs const&);
        void OnRootKeyDown(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
        void OnAddDialogOkClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddDialogCancelClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddDialogBrowseClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddDialogHistoryChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnAddDialogFormatChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnAddDialogOptionChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnAddDialogOptionTextChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
        void OnAddDialogCheckChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddDialogSfxCheckChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddDialogShowPasswordChanged(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddDialogOptionsClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddDialogOptionsOkClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddDialogOptionsCancelClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddDialogHelpClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAddDialogHelpCloseClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnExtractDialogOkClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnExtractDialogCancelClick(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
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

        void RunFromCommandLine();
        void LoadSettings();
        void SaveSettings();
        void ApplyTheme();
        void ApplyBackdrop();
        void ApplyLanguage();
        void InitializeTaskbar();
        void SetupKeyboardAccelerators();
        void ShowCommandError(std::wstring message, int exitCode);
        void StartOperation(const Core::ExtractRequest& request, bool testMode);
        void StartUpdateOperation(Core::UpdateRequest request);
        // -ad dialogs (Add to archive / Extract files...).
        void ShowAddDialog(Core::UpdateRequest request, const std::wstring& initialFormat, bool appendExtension);
        void ShowExtractDialog(Core::ExtractRequest request);
        // Add to archive dialog helpers.
        void RefreshAddDialogFormatUi(bool updateExtension);
        void RefreshAddDialogEncryptionUi(const UI::CompressFormatInfo& format, bool resetSelection);
        void RefreshAddDialogHistoryUi();
        void UpdateAddDialogMemoryEstimate();
        bool ReadAddDialogSettings(UI::CompressSettings& settings, std::wstring& error);
        void ShowProgressUi(std::wstring subtitle, const std::wstring& archivePath, bool isUpdateOperation);
        void UpdateProgressUi(const Core::UpdateProgress& progress);
        void OnUpdateDone(const Core::UpdateResult& result);

        // Progress view helpers (shared by extract/update/hash/benchmark).
        void ResetProgressStats();
        void ConfigureStatRows();
        void StartProgressClock();
        void StopProgressClock();
        void RefreshProgressView();
        void UpdateWindowTitle(int percent);
        void ResizeWindowForContent(double widthDip, double heightDip);
        void ResizeProgressWindow();
        void ResizeAddDialogWindow();
        void CenterWindowOnScreen();
        std::wstring LocalizePhase(const std::wstring& phase) const;

        // Phase 3: hashing and benchmark
        enum class AuxMode { None, Hash, Benchmark };
        void StartHash(Core::HashRequest request);
        void StartBenchmark(Core::BenchmarkRequest request);
        void StopAux();
        void ShowAuxUi(const std::wstring& subtitle, const std::wstring& summary);
        void AppendOutputLine(const std::wstring& line);
        void RefreshOutputText();
        void OnHashProgress(const Core::HashProgress& progress);
        void OnHashDone(const Core::HashResult& result);
        void OnBenchProgress(const Core::BenchmarkProgress& progress);
        void OnBenchDone(const Core::BenchmarkResult& result);
        void UpdateProgress(const Core::ExtractProgress& progress);
        void AppendMessage(const std::wstring& message);
        void OnDone(const Core::ExtractResult& result);

        bool PromptPasswordBlocking(bool previousFailed, std::wstring& outPassword);
        Core::OverwriteAnswer PromptOverwriteBlocking(const Core::OverwriteQuery& query);
        void PresentPasswordPrompt(std::shared_ptr<PasswordPromptRequest> request, bool previousFailed);
        void PresentOverwritePrompt(std::shared_ptr<OverwritePromptRequest> request, const Core::OverwriteQuery& query);

        winrt::Microsoft::UI::Dispatching::DispatcherQueue m_dispatcher{ nullptr };
        UI::AppSettings m_settings;
        std::wstring m_settingsPath;
        UI::UiLanguage m_uiLanguage = UI::UiLanguage::English;
        UI::TaskbarProgress m_taskbar;
        bool m_taskbarHwndReady = false;
        std::shared_ptr<std::atomic<bool>> m_alive{ std::make_shared<std::atomic<bool>>(true) };
        bool m_active = false;
        bool m_isUpdate = false;
        Core::UpdateAction m_updateAction = Core::UpdateAction::Add;
        bool m_testMode = false;
        std::wstring m_outputDir;
        std::wstring m_archivePath;
        std::vector<std::wstring> m_messages;
        UI::ExtractService m_extract;
        UI::UpdateService m_update;

        // Progress view state.
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_refreshTimer{ nullptr };
        std::chrono::steady_clock::time_point m_progressStart{};
        std::wstring m_operationTitle;
        std::wstring m_statusPhase;
        std::uint64_t m_statTotalBytes = 0;
        std::uint64_t m_statCompletedBytes = 0;
        std::uint64_t m_statTotalItems = 0;
        std::uint64_t m_statCompletedItems = 0;
        std::uint64_t m_statProcessedBytes = 0;
        std::uint64_t m_statPackedBytes = 0;
        bool m_statIndeterminate = false;
        bool m_canceling = false;

        AuxMode m_auxMode = AuxMode::None;
        std::thread m_auxThread;
        std::atomic<bool> m_auxCancel{ false };
        bool m_auxActive = false;
        std::vector<std::wstring> m_outputLines;

        std::shared_ptr<PasswordPromptRequest> m_pendingPassword;
        std::shared_ptr<OverwritePromptRequest> m_pendingOverwrite;
        Core::UpdateRequest m_pendingAddRequest;
        Core::ExtractRequest m_pendingExtractRequest;
        bool m_pendingAddAppendExtension = false;
        bool m_addDialogOpen = false;
        bool m_addDialogUpdating = false;
        bool m_addSfxAvailable = false;
        std::wstring m_addCurrentExt;
    };
}

namespace winrt::SevenZip::Gui::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}