#pragma once

#include <atomic>
#include <functional>
#include <thread>

#include "CoreApi.h"

namespace SevenZip::UI
{
    // Runs Core::ExtractArchive on a dedicated background thread.
    // All callbacks (including completion) are invoked on that worker thread.
    class ExtractService
    {
    public:
        using ProgressCallback = std::function<void(const Core::ExtractProgress&)>;
        using DoneCallback = std::function<void(const Core::ExtractResult&)>;

        ExtractService() = default;
        ~ExtractService();

        ExtractService(const ExtractService&) = delete;
        ExtractService& operator=(const ExtractService&) = delete;

        // Starts a new extraction; joins any previous worker first.
        void Start(Core::ExtractRequest request,
                   Core::ExtractCallbacks callbacks,
                   DoneCallback done);

        // Requests cancellation; the worker stops at the next callback boundary.
        void Cancel();

        bool IsRunning() const { return m_running.load(); }

        // Waits for the worker thread to finish.
        void Wait();

    private:
        std::atomic<bool> m_canceled{ false };
        std::atomic<bool> m_running{ false };
        std::thread m_thread;
    };
}
