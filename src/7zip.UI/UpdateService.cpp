#include "UpdateService.h"

#include <utility>

namespace SevenZip::UI
{
    UpdateService::~UpdateService()
    {
        Cancel();
        Wait();
    }

    void UpdateService::Start(Core::UpdateRequest request,
                              Core::UpdateCallbacks callbacks,
                              DoneCallback done)
    {
        Wait();
        m_canceled.store(false);
        m_running.store(true);

        m_thread = std::thread([this, request = std::move(request), callbacks = std::move(callbacks), done = std::move(done)]() mutable
        {
            auto userIsCanceled = callbacks.isCanceled;
            callbacks.isCanceled = [this, userIsCanceled]() -> bool
            {
                if (m_canceled.load())
                {
                    return true;
                }
                return userIsCanceled ? userIsCanceled() : false;
            };

            Core::UpdateResult result;
            try
            {
                result = Core::UpdateArchive(request, callbacks);
            }
            catch (...)
            {
                result.ok = false;
                result.exitCode = 2;
                result.errorMessage = L"Unexpected error";
            }

            m_running.store(false);
            if (done)
            {
                try
                {
                    done(result);
                }
                catch (...)
                {
                }
            }
        });
    }

    void UpdateService::Cancel()
    {
        m_canceled.store(true);
    }

    void UpdateService::Wait()
    {
        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }
}
