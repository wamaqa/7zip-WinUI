#include "CommandTable.h"

#include <algorithm>
#include <cwctype>
#include <windows.h>

namespace SevenZip::ShellExt
{
    namespace
    {
        std::wstring ToLower(std::wstring value)
        {
            std::transform(value.begin(), value.end(), value.begin(), [](wchar_t c)
            {
                return static_cast<wchar_t>(std::towlower(c));
            });
            return value;
        }

        bool EqualsNoCase(const std::wstring& a, const std::wstring& b)
        {
            if (a.size() != b.size())
            {
                return false;
            }
            for (size_t i = 0; i < a.size(); ++i)
            {
                if (std::towlower(a[i]) != std::towlower(b[i]))
                {
                    return false;
                }
            }
            return true;
        }

        std::wstring GetExtensionLower(const std::wstring& path)
        {
            const std::wstring leaf = GetLeafName(path);
            const size_t dot = leaf.find_last_of(L'.');
            if (dot == std::wstring::npos || dot == 0)
            {
                return {};
            }
            return ToLower(leaf.substr(dot));
        }

        bool IsArchiveExtension(const std::wstring& extWithDot)
        {
            static const wchar_t* const kExtensions[] = {
                L".7z", L".zip", L".rar", L".tar", L".gz", L".bz2", L".xz", L".zst",
                L".cab", L".iso", L".wim", L".arj", L".lzh", L".lha", L".tgz", L".tbz",
                L".tbz2", L".txz", L".jar", L".war", L".apk", L".xpi", L".epub",
                L".001", L".img", L".dmg", L".cpio", L".rpm", L".deb", L".lzma", L".z",
                L".lz4", L".br"
            };
            for (const wchar_t* ext : kExtensions)
            {
                if (extWithDot == ext)
                {
                    return true;
                }
            }
            return false;
        }

        std::wstring TrimTrailingSeparators(std::wstring path)
        {
            while (path.size() > 1 && (path.back() == L'\\' || path.back() == L'/'))
            {
                if (path.size() == 3 && path[1] == L':')
                {
                    break;
                }
                path.pop_back();
            }
            return path;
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
            if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\')
            {
                const size_t first = path.find(L'\\', 2);
                if (first == std::wstring::npos)
                {
                    return true;
                }
                const size_t second = path.find(L'\\', first + 1);
                return second != std::wstring::npos && second + 1 >= TrimTrailingSeparators(path).size();
            }
            return false;
        }

        // Longest common directory prefix (case-insensitive, on separator boundaries).
        std::wstring CommonDirectoryPrefix(const std::wstring& a, const std::wstring& b)
        {
            const std::wstring left = TrimTrailingSeparators(a);
            const std::wstring right = TrimTrailingSeparators(b);
            size_t index = 0;
            const size_t limit = (std::min)(left.size(), right.size());
            while (index < limit && std::towlower(left[index]) == std::towlower(right[index]))
            {
                ++index;
            }
            if (index == left.size() && index == right.size())
            {
                return left;
            }
            // Back up to the last separator boundary.
            size_t slash = left.find_last_of(L"\\/", index == 0 ? 0 : index - 1);
            while (slash != std::wstring::npos && slash >= index && index > 0)
            {
                slash = left.find_last_of(L"\\/", slash - 1);
            }
            if (slash == std::wstring::npos)
            {
                return {};
            }
            if (slash == 2 && left.size() >= 3 && left[1] == L':')
            {
                return left.substr(0, 3); // "C:\"
            }
            // If the match ends exactly at a separator (e.g. "C:\foo" and "C:\foo\bar"), keep it.
            if (index == left.size() && index < right.size() && (right[index] == L'\\' || right[index] == L'/'))
            {
                return left;
            }
            if (index == right.size() && index < left.size() && (left[index] == L'\\' || left[index] == L'/'))
            {
                return right;
            }
            return left.substr(0, slash);
        }

        std::wstring HashMethodForCommand(CommandId id, bool& found)
        {
            found = true;
            switch (id)
            {
            case CommandId::HashCRC32: return L"CRC32";
            case CommandId::HashCRC64: return L"CRC64";
            case CommandId::HashSHA1: return L"SHA1";
            case CommandId::HashSHA256: return L"SHA256";
            case CommandId::HashBLAKE2sp: return L"BLAKE2sp";
            case CommandId::HashAll: return L"*";
            default: found = false; return {};
            }
        }
    }

    Language GetUserLanguage()
    {
        const LANGID lang = ::GetUserDefaultUILanguage();
        if (PRIMARYLANGID(lang) == LANG_CHINESE)
        {
            return Language::Chinese;
        }
        return Language::English;
    }

    bool SelectionInfo::AllEligible() const
    {
        if (items.empty())
        {
            return false;
        }
        for (const auto& item : items)
        {
            if (!item.isFilesystem || item.isDrive || item.path.empty())
            {
                return false;
            }
        }
        return true;
    }

    bool SelectionInfo::AllArchives() const
    {
        if (items.empty())
        {
            return false;
        }
        for (const auto& item : items)
        {
            if (!item.isFilesystem || item.isDrive || item.isDirectory || !IsArchivePath(item.path))
            {
                return false;
            }
        }
        return true;
    }

    std::wstring SelectionInfo::ParentDirectory() const
    {
        if (items.empty())
        {
            return {};
        }
        std::wstring common = GetParentDirectory(items[0].path);
        for (size_t i = 1; i < items.size() && !common.empty(); ++i)
        {
            common = CommonDirectoryPrefix(common, GetParentDirectory(items[i].path));
        }
        if (common.empty())
        {
            common = GetParentDirectory(items[0].path);
        }
        return common;
    }

    std::wstring SelectionInfo::BaseName() const
    {
        if (items.empty())
        {
            return L"Archive";
        }
        if (items.size() == 1)
        {
            const std::wstring leaf = GetLeafName(items[0].path);
            std::wstring base = items[0].isDirectory ? leaf : StripExtension(leaf);
            if (base.empty())
            {
                base = leaf;
            }
            if (base.empty())
            {
                base = L"Archive";
            }
            return base;
        }
        std::wstring base = GetLeafName(ParentDirectory());
        if (base.empty())
        {
            base = L"Archive";
        }
        return base;
    }

    bool IsArchivePath(const std::wstring& path)
    {
        const std::wstring ext = GetExtensionLower(path);
        return !ext.empty() && IsArchiveExtension(ext);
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

    std::wstring GetParentDirectory(const std::wstring& path)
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
        if (slash == 2 && trimmed.size() >= 3 && trimmed[1] == L':')
        {
            return trimmed.substr(0, 3);
        }
        return trimmed.substr(0, slash);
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

    std::wstring GetExtractFolderName(const std::wstring& archivePath)
    {
        const std::wstring leaf = GetLeafName(archivePath);
        std::wstring base = StripExtension(leaf);
        if (base.empty())
        {
            base = leaf;
        }
        // "archive.tar.001" / "archive.zip.001" -> "archive"
        if (EqualsNoCase(GetExtensionLower(leaf), L".001"))
        {
            const std::wstring previous = StripExtension(base);
            const std::wstring previousExt = GetExtensionLower(base);
            if (!previous.empty() && !previousExt.empty() && IsArchiveExtension(previousExt))
            {
                base = previous;
            }
        }
        // "archive.tar.gz" / "archive.tar.bz2" / "archive.tar.xz" -> "archive"
        const std::wstring lowerExt = GetExtensionLower(leaf);
        if (lowerExt == L".gz" || lowerExt == L".bz2" || lowerExt == L".xz" || lowerExt == L".tgz")
        {
            const std::wstring previousExt = GetExtensionLower(base);
            if (previousExt == L".tar")
            {
                base = StripExtension(base);
            }
        }
        return base.empty() ? leaf : base;
    }

    std::wstring GetArchiveTargetPath(const SelectionInfo& selection, const std::wstring& extension)
    {
        const std::wstring parent = selection.ParentDirectory();
        const std::wstring name = selection.BaseName() + extension;
        if (parent.empty())
        {
            return name;
        }
        return JoinPath(parent, name);
    }

    std::wstring GetTitle(CommandId id, const SelectionInfo& selection, Language language)
    {
        const bool zh = (language == Language::Chinese);
        switch (id)
        {
        case CommandId::Root: return L"7-Zip";
        case CommandId::OpenArchive: return zh ? L"打开压缩包" : L"Open archive";
        case CommandId::ExtractHere: return zh ? L"解压到当前文件夹" : L"Extract here";
        case CommandId::ExtractToFolder:
        {
            const std::wstring name = selection.SingleArchive() ? GetExtractFolderName(selection.items[0].path) : L"<name>";
            return (zh ? L"解压到 \"" : L"Extract to \"") + name + L"\\\"";
        }
        case CommandId::TestArchive: return zh ? L"测试压缩包" : L"Test archive";
        case CommandId::Compress7z:
        {
            const std::wstring name = selection.BaseName();
            return (zh ? L"添加到 \"" : L"Add to \"") + name + L".7z\"";
        }
        case CommandId::CompressZip:
        {
            const std::wstring name = selection.BaseName();
            return (zh ? L"添加到 \"" : L"Add to \"") + name + L".zip\"";
        }
        case CommandId::HashGroup: return L"CRC SHA";
        case CommandId::HashCRC32: return L"CRC-32";
        case CommandId::HashCRC64: return L"CRC-64";
        case CommandId::HashSHA1: return L"SHA-1";
        case CommandId::HashSHA256: return L"SHA-256";
        case CommandId::HashBLAKE2sp: return L"BLAKE2sp";
        case CommandId::HashAll: return L"*";
        case CommandId::Separator1:
        case CommandId::Separator2:
        default:
            return {};
        }
    }

    std::wstring GetToolTip(CommandId id, const SelectionInfo& selection, Language language)
    {
        (void)selection;
        const bool zh = (language == Language::Chinese);
        switch (id)
        {
        case CommandId::Root: return zh ? L"7-Zip 文件管理与压缩工具" : L"7-Zip file manager and archive tools";
        case CommandId::OpenArchive: return zh ? L"在 7-Zip 文件管理器中打开压缩包" : L"Open the archive in 7-Zip File Manager";
        case CommandId::ExtractHere: return zh ? L"将压缩包解压到其所在文件夹" : L"Extract the archive to its folder";
        case CommandId::ExtractToFolder: return zh ? L"将压缩包解压到新建的子文件夹" : L"Extract the archive to a new subfolder";
        case CommandId::TestArchive: return zh ? L"测试压缩包完整性" : L"Test the archive for errors";
        case CommandId::Compress7z: return zh ? L"将所选项目添加到 7z 压缩包" : L"Add the selected items to a 7z archive";
        case CommandId::CompressZip: return zh ? L"将所选项目添加到 zip 压缩包" : L"Add the selected items to a zip archive";
        case CommandId::HashGroup: return zh ? L"计算校验和" : L"Calculate checksums";
        case CommandId::HashCRC32:
        case CommandId::HashCRC64:
        case CommandId::HashSHA1:
        case CommandId::HashSHA256:
        case CommandId::HashBLAKE2sp:
            return zh ? L"计算所选项目的校验和" : L"Calculate the checksum of the selected items";
        case CommandId::HashAll:
            return zh ? L"计算所有支持的校验和" : L"Calculate all supported checksums";
        default:
            return {};
        }
    }

    CommandState GetState(CommandId id, const SelectionInfo& selection)
    {
        const bool eligible = selection.AllEligible();
        switch (id)
        {
        case CommandId::Root:
            return eligible ? CommandState::Enabled : CommandState::Hidden;
        case CommandId::Separator1:
        case CommandId::Separator2:
            return CommandState::Enabled;
        case CommandId::OpenArchive:
            return selection.SingleArchive() ? CommandState::Enabled : CommandState::Hidden;
        case CommandId::ExtractHere:
            return selection.AllArchives() ? CommandState::Enabled : CommandState::Hidden;
        case CommandId::ExtractToFolder:
            return selection.SingleArchive() ? CommandState::Enabled : CommandState::Hidden;
        case CommandId::TestArchive:
            return selection.AllArchives() ? CommandState::Enabled : CommandState::Hidden;
        case CommandId::Compress7z:
        case CommandId::CompressZip:
        case CommandId::HashGroup:
        case CommandId::HashCRC32:
        case CommandId::HashCRC64:
        case CommandId::HashSHA1:
        case CommandId::HashSHA256:
        case CommandId::HashBLAKE2sp:
        case CommandId::HashAll:
            return eligible ? CommandState::Enabled : CommandState::Hidden;
        default:
            return CommandState::Hidden;
        }
    }

    bool HasSubCommands(CommandId id)
    {
        return id == CommandId::Root || id == CommandId::HashGroup;
    }

    bool IsSeparator(CommandId id)
    {
        return id == CommandId::Separator1 || id == CommandId::Separator2;
    }

    std::vector<CommandId> GetSubCommands(CommandId id)
    {
        if (id == CommandId::Root)
        {
            return {
                CommandId::OpenArchive,
                CommandId::ExtractHere,
                CommandId::ExtractToFolder,
                CommandId::TestArchive,
                CommandId::Separator1,
                CommandId::Compress7z,
                CommandId::CompressZip,
                CommandId::Separator2,
                CommandId::HashGroup,
            };
        }
        if (id == CommandId::HashGroup)
        {
            return {
                CommandId::HashCRC32,
                CommandId::HashCRC64,
                CommandId::HashSHA1,
                CommandId::HashSHA256,
                CommandId::HashBLAKE2sp,
                CommandId::HashAll,
            };
        }
        return {};
    }

    std::wstring QuoteArgument(const std::wstring& argument)
    {
        if (argument.empty())
        {
            return L"\"\"";
        }
        const bool needsQuotes = argument.find_first_of(L" \t\n\v\"") != std::wstring::npos;
        if (!needsQuotes)
        {
            return argument;
        }
        std::wstring result;
        result.push_back(L'"');
        size_t backslashes = 0;
        for (wchar_t c : argument)
        {
            if (c == L'\\')
            {
                ++backslashes;
                continue;
            }
            if (c == L'"')
            {
                result.append(backslashes * 2 + 1, L'\\');
                result.push_back(L'"');
                backslashes = 0;
                continue;
            }
            result.append(backslashes, L'\\');
            backslashes = 0;
            result.push_back(c);
        }
        // Escape trailing backslashes so the closing quote is not escaped.
        result.append(backslashes * 2, L'\\');
        result.push_back(L'"');
        return result;
    }

    std::vector<Invocation> BuildInvocations(CommandId id, const SelectionInfo& selection)
    {
        std::vector<Invocation> result;
        if (GetState(id, selection) != CommandState::Enabled)
        {
            return result;
        }

        switch (id)
        {
        case CommandId::OpenArchive:
        {
            Invocation invocation;
            invocation.executable = L"7zFM.exe";
            invocation.arguments = L"--open " + QuoteArgument(selection.items[0].path);
            result.push_back(std::move(invocation));
            break;
        }
        case CommandId::ExtractHere:
        {
            for (const auto& item : selection.items)
            {
                std::wstring parent = GetParentDirectory(item.path);
                if (parent.empty())
                {
                    parent = L".";
                }
                Invocation invocation;
                invocation.executable = L"7zG.exe";
                invocation.arguments = L"x " + QuoteArgument(item.path) + L" -o" + QuoteArgument(parent);
                result.push_back(std::move(invocation));
            }
            break;
        }
        case CommandId::ExtractToFolder:
        {
            const std::wstring archive = selection.items[0].path;
            std::wstring parent = GetParentDirectory(archive);
            if (parent.empty())
            {
                parent = L".";
            }
            const std::wstring outDir = TrimTrailingSeparators(JoinPath(parent, GetExtractFolderName(archive)));
            Invocation invocation;
            invocation.executable = L"7zG.exe";
            invocation.arguments = L"x " + QuoteArgument(archive) + L" -o" + QuoteArgument(outDir);
            result.push_back(std::move(invocation));
            break;
        }
        case CommandId::TestArchive:
        {
            for (const auto& item : selection.items)
            {
                Invocation invocation;
                invocation.executable = L"7zG.exe";
                invocation.arguments = L"t " + QuoteArgument(item.path);
                result.push_back(std::move(invocation));
            }
            break;
        }
        case CommandId::Compress7z:
        case CommandId::CompressZip:
        {
            const wchar_t* type = (id == CommandId::Compress7z) ? L"7z" : L"zip";
            const wchar_t* extension = (id == CommandId::Compress7z) ? L".7z" : L".zip";
            const std::wstring target = GetArchiveTargetPath(selection, extension);
            std::wstring arguments = std::wstring(L"a -t") + type + L" " + QuoteArgument(target);
            for (const auto& item : selection.items)
            {
                arguments += L" ";
                arguments += QuoteArgument(item.path);
            }
            Invocation invocation;
            invocation.executable = L"7zG.exe";
            invocation.arguments = std::move(arguments);
            result.push_back(std::move(invocation));
            break;
        }
        default:
        {
            bool isHash = false;
            const std::wstring method = HashMethodForCommand(id, isHash);
            if (isHash)
            {
                std::wstring arguments = L"h -scrc" + method;
                for (const auto& item : selection.items)
                {
                    arguments += L" ";
                    arguments += QuoteArgument(item.path);
                }
                Invocation invocation;
                invocation.executable = L"7zG.exe";
                invocation.arguments = std::move(arguments);
                result.push_back(std::move(invocation));
            }
            break;
        }
        }
        return result;
    }
}