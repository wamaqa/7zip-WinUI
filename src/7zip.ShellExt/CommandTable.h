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

    // Command ids. The value is stored in the last byte of the canonical GUID
    // (see ExplorerCommand.cpp), so keep every id below 256.
    enum class CommandId : int
    {
        Root = 0,
        OpenArchive,
        OpenAsGroup,
        OpenAsAll,          // "*"
        OpenAsHash,         // "#"
        OpenAsHashExtract,  // "#:e"
        OpenAs7z,
        OpenAsZip,
        OpenAsCab,
        OpenAsRar,
        ExtractFiles,       // "Extract files..." (extract dialog, -ad)
        ExtractHere,        // "Extract Here"
        ExtractToFolder,    // "Extract to \"<name>\\\"" / "Extract to \"*\\\""
        TestArchive,        // "Test archive"
        Separator1,
        AddToArchive,       // "Add to archive..." (add dialog, -ad)
        Compress7z,         // "Add to \"<name>.7z\""
        CompressZip,        // "Add to \"<name>.zip\""
        Separator2,
        HashGroup,          // "CRC SHA"
        HashCRC32,
        HashCRC64,
        HashXXH64,
        HashMD5,
        HashSHA1,
        HashSHA256,
        HashSHA384,
        HashSHA512,
        HashSHA3_256,
        HashBLAKE2sp,
        HashAll,            // "*"
        Separator3,
        HashGenerateSHA256, // "SHA-256 -> <name>.sha256"
        HashTestArchive,    // "Test archive : Checksum"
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
        // Non-empty selection where every item is a file (no folders).
        bool AllFiles() const;
        // Non-empty selection where every item is a file that 7-Zip treats as an archive candidate.
        bool AllArchives() const;
        bool SingleArchive() const { return items.size() == 1 && AllArchives(); }
        // Single file that 7-Zip would offer "Open archive" for.
        bool SingleOpenable() const;

        // Directory of the first selected item (where new archives are created and
        // multi-selection "Extract Here" extracts to), like 7-Zip's folderPrefix.
        std::wstring ParentDirectory() const;
        // Base name (without extension/suffix) for a new archive, including 7-Zip's
        // collision suffix ("foo_2" when "foo.7z" is part of the selection).
        std::wstring BaseName() const;
        // Base name for a hash file ("SHA-256 -> <name>.sha256").
        std::wstring HashBaseName() const;
    };

    // 7-Zip's heuristic: a filename "looks like an archive" unless its extension is
    // in the exclude list of document/media/source types (or longer than 32 chars).
    bool IsArchivePath(const std::wstring& path);
    std::wstring GetLeafName(const std::wstring& path);
    std::wstring GetParentDirectory(const std::wstring& path);
    std::wstring StripExtension(const std::wstring& name);
    std::wstring JoinPath(const std::wstring& directory, const std::wstring& name);
    // Sub-folder name for "Extract to \"<name>\\\"" (7-Zip's GetSubFolderNameForExtract).
    std::wstring GetExtractFolderName(const std::wstring& archivePath);
    std::wstring GetArchiveTargetPath(const SelectionInfo& selection, const std::wstring& extension);
    std::wstring GetHashTargetPath(const SelectionInfo& selection);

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

    // Builds one process launch per command (batch extract/test launch one 7zG per archive).
    // Returns an empty vector when the command is hidden/not applicable for the selection.
    // When itemListFile is not empty, commands that accept an item list (a, h, hash
    // generation) pass "-i@<itemListFile>" instead of appending every selected path to the
    // command line; the caller is responsible for writing the selected paths to that file.
    std::vector<Invocation> BuildInvocations(CommandId id, const SelectionInfo& selection, const std::wstring& itemListFile = {});
}
