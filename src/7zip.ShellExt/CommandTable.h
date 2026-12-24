#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace SevenZip::ShellExt
{
    enum class Language
    {
        English = 0,
        Chinese,
    };

    // Picks the Shell UI language (Chinese for zh-* system UI languages, English otherwise).
    Language GetUserLanguage();

    enum class CommandId : int
    {
        Root = 0,
        OpenArchive,
        ExtractHere,
        ExtractToFolder,
        TestArchive,
        Separator1,
        Compress7z,
        CompressZip,
        Separator2,
        HashGroup,
        HashCRC32,
        HashCRC64,
        HashSHA1,
        HashSHA256,
        HashBLAKE2sp,
        HashAll,
    };

    enum class CommandState
    {
        Enabled = 0,
        Disabled,
        Hidden,
    };

    struct MenuItemInfo
    {
        std::wstring path;
        bool isDirectory = false;
        bool isFilesystem = true;
        bool isDrive = false;
    };

    struct SelectionInfo
    {
        std::vector<MenuItemInfo> items;

        bool Empty() const { return items.empty(); }
        // All selected items are file-system items and none is a drive root.
        bool AllEligible() const;
        // Non-empty selection where every item is an archive file.
        bool AllArchives() const;
        bool SingleArchive() const { return items.size() == 1 && AllArchives(); }

        // Directory where a new archive is created (parent of the selection).
        std::wstring ParentDirectory() const;
        // Base name (without extension) for a new archive.
        std::wstring BaseName() const;
    };

    bool IsArchivePath(const std::wstring& path);
    std::wstring GetLeafName(const std::wstring& path);
    std::wstring GetParentDirectory(const std::wstring& path);
    std::wstring StripExtension(const std::wstring& name);
    std::wstring JoinPath(const std::wstring& directory, const std::wstring& name);
    std::wstring GetExtractFolderName(const std::wstring& archivePath);
    std::wstring GetArchiveTargetPath(const SelectionInfo& selection, const std::wstring& extension);

    std::wstring GetTitle(CommandId id, const SelectionInfo& selection, Language language);
    std::wstring GetToolTip(CommandId id, const SelectionInfo& selection, Language language);
    CommandState GetState(CommandId id, const SelectionInfo& selection);
    bool HasSubCommands(CommandId id);
    bool IsSeparator(CommandId id);
    std::vector<CommandId> GetSubCommands(CommandId id);

    struct Invocation
    {
        std::wstring executable; // "7zG.exe" or "7zFM.exe"
        std::wstring arguments;  // properly quoted command line
    };

    // Quotes one argument according to the CommandLineToArgvW rules.
    std::wstring QuoteArgument(const std::wstring& argument);

    // Builds one process launch per command (multi-archive extract/test launch one 7zG per archive).
    // Returns an empty vector when the command is hidden/not applicable for the selection.
    std::vector<Invocation> BuildInvocations(CommandId id, const SelectionInfo& selection);
}