#pragma once

#include <atomic>
#include <functional>
#include <thread>

#include "CoreApi.h"

namespace SevenZip::UI
{
    // Runs Core::UpdateArchive on a dedicated background thread.
    // All callbacks (including completion) are invoked on that worker thread.
    class UpdateService
    {
    public:
        using ProgressCallback = std::function<void(const Core::UpdateProgress&)>;
        using DoneCallback = std::function<void(const Core::UpdateResult&)>;

        UpdateService() = default;
        ~UpdateService();

        UpdateService(const UpdateService&) = delete;
        UpdateService& operator=(const UpdateService&) = delete;

        void Start(Core::UpdateRequest request,
                   Core::UpdateCallbacks callbacks,
                   DoneCallback done);

        void Cancel();

        bool IsRunning() const { return m_running.load(); }

        void Wait();

    private:
        std::atomic<bool> m_canceled{ false };
        std::atomic<bool> m_running{ false };
        std::thread m_thread;
    };
}
