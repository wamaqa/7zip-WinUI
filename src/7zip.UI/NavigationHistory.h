#pragma once

#include <vector>

namespace SevenZip::UI
{
    // Simple back/forward navigation history (current location is tracked by the caller).
    template <typename T>
    class NavigationHistory
    {
    public:
        void Reset(const T& current)
        {
            m_back.clear();
            m_forward.clear();
        }

        // Records that navigation moved away from `from`.
        void PushBack(const T& from)
        {
            m_back.push_back(from);
            m_forward.clear();
        }

        bool CanGoBack() const { return !m_back.empty(); }
        bool CanGoForward() const { return !m_forward.empty(); }

        // Returns false when there is nothing to navigate to.
        bool GoBack(T& current, T& target)
        {
            if (m_back.empty())
            {
                return false;
            }
            m_forward.push_back(current);
            target = m_back.back();
            m_back.pop_back();
            return true;
        }

        bool GoForward(T& current, T& target)
        {
            if (m_forward.empty())
            {
                return false;
            }
            m_back.push_back(current);
            target = m_forward.back();
            m_forward.pop_back();
            return true;
        }

    private:
        std::vector<T> m_back;
        std::vector<T> m_forward;
    };
}
