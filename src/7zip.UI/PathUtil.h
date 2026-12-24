#pragma once

#include <string>
#include <vector>

namespace SevenZip::UI
{
    std::wstring TrimTrailingSeparators(const std::wstring& path);
    std::wstring NormalizeSeparators(const std::wstring& path);
    std::wstring JoinPath(const std::wstring& directory, const std::wstring& name);
    std::wstring GetLeafName(const std::wstring& path);
    std::wstring GetParentPath(const std::wstring& path);
    bool IsRootPath(const std::wstring& path);
    std::wstring GetExtensionLower(const std::wstring& path);
    std::wstring StripExtension(const std::wstring& name);

    bool MatchesFilter(const std::wstring& name, const std::wstring& filter);

    // Splits an archive-internal path ("a\b\c.txt") into components.
    std::vector<std::wstring> SplitArchivePath(const std::wstring& path);
}
