#pragma once

#include <cstdint>
#include <windows.h>

namespace SevenZip::UI
{
    // Thin wrapper around ITaskbarList3 for progress display on the taskbar button.
    // All methods must be called from the UI thread.
    class TaskbarProgress
    {
    public:
        TaskbarProgress() = default;
        ~TaskbarProgress();

        TaskbarProgress(const TaskbarProgress&) = delete;
        TaskbarProgress& operator=(const TaskbarProgress&) = delete;

        void SetWindow(HWND hwnd);
        void SetIndeterminate();
        void SetProgress(std::uint64_t completed, std::uint64_t total);
        void Clear();

    private:
        bool EnsureTaskbar();

        HWND m_hwnd = nullptr;
        void* m_taskbar = nullptr; // ITaskbarList3*
    };
}
