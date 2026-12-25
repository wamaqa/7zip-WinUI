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

    // Native "Save As" dialog (GetSaveFileNameW). Returns the chosen path or an
    // empty string when the user cancels. Used by the Add to archive dialog's
    // browse button. filterPattern examples: "*.7z", "*.*".
    std::wstring ShowSaveFileDialog(const std::wstring& initialPath, const std::wstring& filterLabel, const std::wstring& filterPattern);
}
