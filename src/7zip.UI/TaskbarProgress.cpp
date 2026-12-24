#include "TaskbarProgress.h"

#include <algorithm>
#include <cstdint>
#include <objbase.h>
#include <shobjidl_core.h>

namespace SevenZip::UI
{
    TaskbarProgress::~TaskbarProgress()
    {
        Clear();
        if (m_taskbar != nullptr)
        {
            static_cast<ITaskbarList3*>(m_taskbar)->Release();
            m_taskbar = nullptr;
        }
    }

    bool TaskbarProgress::EnsureTaskbar()
    {
        if (m_taskbar != nullptr)
        {
            return true;
        }
        ITaskbarList3* taskbar = nullptr;
        if (FAILED(::CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&taskbar))) || taskbar == nullptr)
        {
            return false;
        }
        if (FAILED(taskbar->HrInit()))
        {
            taskbar->Release();
            return false;
        }
        m_taskbar = taskbar;
        return true;
    }

    void TaskbarProgress::SetWindow(HWND hwnd)
    {
        m_hwnd = hwnd;
    }

    void TaskbarProgress::SetIndeterminate()
    {
        if (m_hwnd == nullptr || !EnsureTaskbar())
        {
            return;
        }
        auto* taskbar = static_cast<ITaskbarList3*>(m_taskbar);
        taskbar->SetProgressState(m_hwnd, TBPF_INDETERMINATE);
    }

    void TaskbarProgress::SetProgress(std::uint64_t completed, std::uint64_t total)
    {
        if (m_hwnd == nullptr || !EnsureTaskbar())
        {
            return;
        }
        auto* taskbar = static_cast<ITaskbarList3*>(m_taskbar);
        if (total == 0)
        {
            taskbar->SetProgressState(m_hwnd, TBPF_INDETERMINATE);
            return;
        }
        const std::uint64_t clamped = (std::min)(completed, total);
        taskbar->SetProgressState(m_hwnd, TBPF_NORMAL);
        taskbar->SetProgressValue(m_hwnd, static_cast<ULONGLONG>(clamped), static_cast<ULONGLONG>(total));
    }

    void TaskbarProgress::Clear()
    {
        if (m_hwnd == nullptr || m_taskbar == nullptr)
        {
            return;
        }
        static_cast<ITaskbarList3*>(m_taskbar)->SetProgressState(m_hwnd, TBPF_NOPROGRESS);
    }
}
