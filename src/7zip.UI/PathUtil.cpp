#include "PathUtil.h"

#include <algorithm>
#include <cwctype>

namespace SevenZip::UI
{
    std::wstring TrimTrailingSeparators(const std::wstring& path)
    {
        std::wstring result = path;
        while (result.size() > 1 && (result.back() == L'\\' || result.back() == L'/'))
        {
            if (result.size() == 3 && result[1] == L':')
            {
                break;
            }
            result.pop_back();
        }
        return result;
    }

    std::wstring NormalizeSeparators(const std::wstring& path)
    {
        std::wstring result = path;
        std::replace(result.begin(), result.end(), L'/', L'\\');
        return result;
    }

    std::wstring JoinPath(const std::wstring& directory, const std::wstring& name)
    {
        if (directory.empty())
        {
            return name;
        }
        std::wstring result = directory;
        if (result.back() != L'\\' && result.back() != L'/')
        {
            result.push_back(L'\\');
        }
        result += name;
        return result;
    }

    std::wstring GetLeafName(const std::wstring& path)
    {
        const std::wstring trimmed = TrimTrailingSeparators(path);
        const size_t slash = trimmed.find_last_of(L"\\/");
        if (slash == std::wstring::npos)
        {
            return trimmed;
        }
        return trimmed.substr(slash + 1);
    }

    bool IsRootPath(const std::wstring& path)
    {
        if (path.empty())
        {
            return true;
        }
        if (path.size() == 3 && path[1] == L':' && (path[2] == L'\\' || path[2] == L'/'))
        {
            return true;
        }
        // UNC root: double backslash, server, share
        if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\')
        {
            const size_t firstSlash = path.find(L'\\', 2);
            if (firstSlash == std::wstring::npos)
            {
                return true;
            }
            const size_t secondSlash = path.find(L'\\', firstSlash + 1);
            return secondSlash != std::wstring::npos && secondSlash + 1 >= TrimTrailingSeparators(path).size();
        }
        return false;
    }

    std::wstring GetParentPath(const std::wstring& path)
    {
        std::wstring trimmed = TrimTrailingSeparators(path);
        if (trimmed.empty() || IsRootPath(trimmed))
        {
            return trimmed;
        }
        const size_t slash = trimmed.find_last_of(L"\\/");
        if (slash == std::wstring::npos)
        {
            return {};
        }
        if (slash == 2 && trimmed[1] == L':')
        {
            return trimmed.substr(0, 3); // drive root
        }
        return trimmed.substr(0, slash);
    }

    std::wstring GetExtensionLower(const std::wstring& path)
    {
        const std::wstring leaf = GetLeafName(path);
        const size_t dot = leaf.find_last_of(L'.');
        if (dot == std::wstring::npos || dot == 0)
        {
            return {};
        }
        std::wstring ext = leaf.substr(dot);
        std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c)
        {
            return static_cast<wchar_t>(std::towlower(c));
        });
        return ext;
    }

    std::wstring StripExtension(const std::wstring& name)
    {
        const size_t dot = name.find_last_of(L'.');
        if (dot == std::wstring::npos || dot == 0)
        {
            return name;
        }
        return name.substr(0, dot);
    }

    bool MatchesFilter(const std::wstring& name, const std::wstring& filter)
    {
        if (filter.empty())
        {
            return true;
        }
        auto lower = [](std::wstring s)
        {
            std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c)
            {
                return static_cast<wchar_t>(std::towlower(c));
            });
            return s;
        };
        return lower(name).find(lower(filter)) != std::wstring::npos;
    }

    std::vector<std::wstring> SplitArchivePath(const std::wstring& path)
    {
        std::vector<std::wstring> parts;
        std::wstring current;
        for (wchar_t c : path)
        {
            if (c == L'\\' || c == L'/')
            {
                if (!current.empty())
                {
                    parts.push_back(current);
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
            parts.push_back(current);
        }
        return parts;
    }
}
