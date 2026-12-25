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

        bool StartsWithNoCase(const std::wstring& text, const std::wstring& prefix)
        {
            if (text.size() < prefix.size())
            {
                return false;
            }
            for (size_t i = 0; i < prefix.size(); ++i)
            {
                if (std::towlower(text[i]) != std::towlower(prefix[i]))
                {
                    return false;
                }
            }
            return true;
        }

        bool EndsWithNoCase(const std::wstring& text, const std::wstring& suffix)
        {
            if (text.size() < suffix.size())
            {
                return false;
            }
            return EqualsNoCase(text.substr(text.size() - suffix.size()), suffix);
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

        std::wstring GetExtensionNoDotLower(const std::wstring& name)
        {
            const size_t dot = name.find_last_of(L'.');
            if (dot == std::wstring::npos || dot == 0)
            {
                return {};
            }
            return ToLower(name.substr(dot + 1));
        }

        // 7-Zip's kExtractExcludeExtensions (UI/Explorer/ContextMenu.cpp): files with these
        // extensions are not offered archive-only commands (Open archive / Extract / Test).
        const wchar_t* const kExtractExcludeExtensions[] = {
            L"3gp", L"aac", L"ans", L"ape", L"asc", L"asm", L"asp", L"aspx", L"avi", L"awk",
            L"bas", L"bat", L"bmp",
            L"c", L"cs", L"cls", L"clw", L"cmd", L"cpp", L"csproj", L"css", L"ctl", L"cxx",
            L"def", L"dep", L"dlg", L"dsp", L"dsw",
            L"eps",
            L"f", L"f77", L"f90", L"f95", L"fla", L"flac", L"frm",
            L"gif",
            L"h", L"hpp", L"hta", L"htm", L"html", L"hxx",
            L"ico", L"idl", L"inc", L"ini", L"inl",
            L"java", L"jpeg", L"jpg", L"js",
            L"la", L"lnk", L"log",
            L"mak", L"manifest", L"wmv", L"mov", L"mp3", L"mp4", L"mpe", L"mpeg", L"mpg", L"m4a",
            L"ofr", L"ogg",
            L"pac", L"pas", L"pdf", L"php", L"php3", L"php4", L"php5", L"phptml", L"pl", L"pm", L"png", L"ps", L"py", L"pyo",
            L"ra", L"rb", L"rc", L"reg", L"rka", L"rm", L"rtf",
            L"sed", L"sh", L"shn", L"shtml", L"sln", L"sql", L"srt", L"swa",
            L"tcl", L"tex", L"tiff", L"tta", L"txt",
            L"vb", L"vcproj", L"vbs",
            L"mkv", L"wav", L"webm", L"wma", L"wv",
            L"xml", L"xsd", L"xsl", L"xslt",
        };

        bool IsExcludedArchiveName(const std::wstring& path)
        {
            // 7-Zip: extension must be 1..32 chars and match the exclude list.
            const std::wstring leaf = GetLeafName(path);
            const size_t dot = leaf.find_last_of(L'.');
            if (dot == std::wstring::npos || dot == 0)
            {
                return false; // no extension: treated like an archive candidate
            }
            const std::wstring ext = ToLower(leaf.substr(dot + 1));
            if (ext.empty() || ext.size() > 32)
            {
                return false;
            }
            for (const wchar_t* excluded : kExtractExcludeExtensions)
            {
                if (ext == excluded)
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

        bool IsReservedDosName(const std::wstring& name)
        {
            std::wstring base = name;
            const size_t dot = base.find(L'.');
            if (dot != std::wstring::npos)
            {
                base = base.substr(0, dot);
            }
            while (!base.empty() && base.back() == L' ')
            {
                base.pop_back();
            }
            const std::wstring upper = [&]()
            {
                std::wstring s = base;
                std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towupper(c)); });
                return s;
            }();
            if (upper == L"CON" || upper == L"PRN" || upper == L"AUX" || upper == L"NUL")
            {
                return true;
            }
            if (upper.size() == 4 && (upper.rfind(L"COM", 0) == 0 || upper.rfind(L"LPT", 0) == 0) && upper[3] >= L'1' && upper[3] <= L'9')
            {
                return true;
            }
            return false;
        }

        // Approximation of 7-Zip's Get_Correct_FsFile_Name for a single path component.
        std::wstring SanitizeFileName(std::wstring name)
        {
            for (wchar_t& c : name)
            {
                if (c < 0x20 || c == L'<' || c == L'>' || c == L':' || c == L'"' || c == L'/' || c == L'\\' || c == L'|' || c == L'?' || c == L'*')
                {
                    c = L'_';
                }
            }
            while (!name.empty() && (name.back() == L' ' || name.back() == L'.'))
            {
                name.pop_back();
            }
            while (!name.empty() && name.front() == L' ')
            {
                name.erase(name.begin());
            }
            if (name.empty())
            {
                name = L"_";
            }
            if (IsReservedDosName(name))
            {
                name.insert(name.begin(), L'_');
            }
            return name;
        }

        bool AllDigits(const std::wstring& text)
        {
            if (text.empty())
            {
                return false;
            }
            for (wchar_t c : text)
            {
                if (c < L'0' || c > L'9')
                {
                    return false;
                }
            }
            return true;
        }

        unsigned ParseUnsigned(const std::wstring& text)
        {
            unsigned long long value = 0;
            for (wchar_t c : text)
            {
                value = value * 10 + static_cast<unsigned>(c - L'0');
                if (value > 0xFFFFFFFFull)
                {
                    return 0xFFFFFFFFu;
                }
            }
            return static_cast<unsigned>(value);
        }

        bool IsArchiveExtForExtract(const std::wstring& ext)
        {
            // 7-Zip's kArcExts in GetSubFolderNameForExtract (7z/bz2/gz/rar/zip).
            static const wchar_t* const kArcExts[] = { L"7z", L"bz2", L"gz", L"rar", L"zip" };
            for (const wchar_t* candidate : kArcExts)
            {
                if (EqualsNoCase(ext, candidate))
                {
                    return true;
                }
            }
            return false;
        }

        bool CanExtractSelection(const SelectionInfo& selection)
        {
            if (!selection.AllFiles())
            {
                return false;
            }
            for (const auto& item : selection.items)
            {
                if (IsExcludedArchiveName(item.path))
                {
                    return false;
                }
            }
            return true;
        }

        bool IsHashCommand(CommandId id, std::wstring& method)
        {
            switch (id)
            {
            case CommandId::HashCRC32: method = L"CRC32"; return true;
            case CommandId::HashCRC64: method = L"CRC64"; return true;
            case CommandId::HashXXH64: method = L"XXH64"; return true;
            case CommandId::HashMD5: method = L"MD5"; return true;
            case CommandId::HashSHA1: method = L"SHA1"; return true;
            case CommandId::HashSHA256: method = L"SHA256"; return true;
            case CommandId::HashSHA384: method = L"SHA384"; return true;
            case CommandId::HashSHA512: method = L"SHA512"; return true;
            case CommandId::HashSHA3_256: method = L"SHA3-256"; return true;
            case CommandId::HashBLAKE2sp: method = L"BLAKE2sp"; return true;
            case CommandId::HashAll: method = L"*"; return true;
            default: method.clear(); return false;
            }
        }

        // 7-Zip's CreateArchiveName: single file -> name without a single extension,
        // single folder -> folder name, multiple items -> parent folder name; then
        // "name_2", "name_3", ... when a selected item already uses "name.<ext>".
        std::wstring BuildArchiveBaseName(const SelectionInfo& selection, bool isHash)
        {
            if (selection.items.empty())
            {
                return L"Archive";
            }
            std::wstring name;
            if (selection.items.size() == 1)
            {
                const MenuItemInfo& item = selection.items[0];
                name = GetLeafName(item.path);
                if (!item.isDirectory && !isHash)
                {
                    const size_t firstDot = name.find(L'.');
                    if (firstDot != std::wstring::npos && firstDot > 0 && name.find(L'.', firstDot + 1) == std::wstring::npos)
                    {
                        name.erase(firstDot);
                    }
                }
            }
            else
            {
                const std::wstring dir = TrimTrailingSeparators(selection.ParentDirectory());
                if (IsRootPath(dir))
                {
                    if (dir.size() >= 2 && dir[1] == L':')
                    {
                        name.assign(1, dir[0]);
                    }
                }
                else
                {
                    const std::wstring leaf = GetLeafName(dir);
                    if (!leaf.empty())
                    {
                        name = leaf;
                    }
                }
            }
            if (name.empty())
            {
                name = L"Archive";
            }
            name = SanitizeFileName(name);

            static const wchar_t* const kArcExts[] = { L"7z", L"zip", L"tar", L"wim" };
            static const wchar_t* const kHashExts[] = { L"sha256" };
            const wchar_t* const* exts = isHash ? kHashExts : kArcExts;
            const size_t extCount = isHash ? (sizeof(kHashExts) / sizeof(kHashExts[0])) : (sizeof(kArcExts) / sizeof(kArcExts[0]));

            bool simpleAllowed = true;
            std::vector<unsigned> ids;
            for (const auto& item : selection.items)
            {
                const std::wstring leaf = GetLeafName(item.path);
                if (leaf.size() <= name.size() || !StartsWithNoCase(leaf, name))
                {
                    continue;
                }
                const std::wstring remainder = leaf.substr(name.size());
                for (size_t e = 0; e < extCount; ++e)
                {
                    const std::wstring ext = exts[e];
                    if (remainder.size() <= ext.size() || !EndsWithNoCase(remainder, ext))
                    {
                        continue;
                    }
                    std::wstring stem = remainder.substr(0, remainder.size() - ext.size());
                    if (stem.empty() || stem.back() != L'.')
                    {
                        continue;
                    }
                    stem.pop_back();
                    if (stem.empty())
                    {
                        simpleAllowed = false;
                        break;
                    }
                    if (stem.size() < 2 || stem[0] != L'_')
                    {
                        continue;
                    }
                    const std::wstring digits = stem.substr(1);
                    if (!AllDigits(digits))
                    {
                        continue;
                    }
                    ids.push_back(ParseUnsigned(digits));
                    break;
                }
            }

            if (!simpleAllowed)
            {
                std::sort(ids.begin(), ids.end());
                unsigned value = 2;
                for (unsigned id : ids)
                {
                    if (id > value)
                    {
                        break;
                    }
                    if (id == value)
                    {
                        ++value;
                    }
                }
                name += L"_" + std::to_wstring(value);
            }
            return name;
        }

        bool IsOpenAsCommand(CommandId id, std::wstring& type)
        {
            switch (id)
            {
            case CommandId::OpenAsAll: type = L"*"; return true;
            case CommandId::OpenAsHash: type = L"#"; return true;
            case CommandId::OpenAsHashExtract: type = L"#:e"; return true;
            case CommandId::OpenAs7z: type = L"7z"; return true;
            case CommandId::OpenAsZip: type = L"zip"; return true;
            case CommandId::OpenAsCab: type = L"cab"; return true;
            case CommandId::OpenAsRar: type = L"rar"; return true;
            default: type.clear(); return false;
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

    bool SelectionInfo::AllFiles() const
    {
        if (!AllEligible())
        {
            return false;
        }
        for (const auto& item : items)
        {
            if (item.isDirectory)
            {
                return false;
            }
        }
        return true;
    }

    bool SelectionInfo::AllArchives() const
    {
        if (!AllFiles())
        {
            return false;
        }
        for (const auto& item : items)
        {
            if (!IsArchivePath(item.path))
            {
                return false;
            }
        }
        return true;
    }

    bool SelectionInfo::SingleOpenable() const
    {
        return items.size() == 1 && AllEligible() && !items[0].isDirectory && IsArchivePath(items[0].path);
    }

    std::wstring SelectionInfo::ParentDirectory() const
    {
        if (items.empty())
        {
            return {};
        }
        return GetParentDirectory(items[0].path);
    }

    std::wstring SelectionInfo::BaseName() const
    {
        return BuildArchiveBaseName(*this, false);
    }

    std::wstring SelectionInfo::HashBaseName() const
    {
        return BuildArchiveBaseName(*this, true);
    }

    bool IsArchivePath(const std::wstring& path)
    {
        return !IsExcludedArchiveName(path);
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
        // Port of 7-Zip's GetSubFolderNameForExtract (UI/Explorer/ContextMenu.cpp).
        const std::wstring leaf = GetLeafName(archivePath);
        const size_t dotPos = leaf.find_last_of(L'.');
        if (dotPos == std::wstring::npos || dotPos == 0)
        {
            return SanitizeFileName(leaf) + L"~";
        }
        const std::wstring ext = ToLower(leaf.substr(dotPos + 1));
        std::wstring res = leaf.substr(0, dotPos);
        while (!res.empty() && res.back() == L' ')
        {
            res.pop_back();
        }
        const size_t dotPos2 = res.find_last_of(L'.');
        if (dotPos2 != std::wstring::npos && dotPos2 > 0)
        {
            const std::wstring ext2 = ToLower(res.substr(dotPos2 + 1));
            if ((ext == L"001" && IsArchiveExtForExtract(ext2))
                || (ext == L"rar" && (ext2 == L"part001" || ext2 == L"part01" || ext2 == L"part1")))
            {
                res.erase(dotPos2);
            }
            while (!res.empty() && res.back() == L' ')
            {
                res.pop_back();
            }
        }
        if (res.empty())
        {
            res = leaf;
        }
        return SanitizeFileName(res);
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

    std::wstring GetHashTargetPath(const SelectionInfo& selection)
    {
        const std::wstring parent = selection.ParentDirectory();
        const std::wstring name = selection.HashBaseName() + L".sha256";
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
        case CommandId::Root: return L"7zip-WinUI";
        case CommandId::OpenArchive:
        case CommandId::OpenAsGroup: return zh ? L"打开压缩包" : L"Open archive";
        case CommandId::OpenAsAll: return L"*";
        case CommandId::OpenAsHash: return L"#";
        case CommandId::OpenAsHashExtract: return L"#:e";
        case CommandId::OpenAs7z: return L"7z";
        case CommandId::OpenAsZip: return L"zip";
        case CommandId::OpenAsCab: return L"cab";
        case CommandId::OpenAsRar: return L"rar";
        case CommandId::ExtractFiles: return zh ? L"解压文件..." : L"Extract files...";
        case CommandId::ExtractHere: return zh ? L"解压到当前文件夹" : L"Extract Here";
        case CommandId::ExtractToFolder:
        {
            std::wstring spec = L"*";
            if (selection.SingleArchive())
            {
                spec = GetExtractFolderName(selection.items[0].path);
            }
            return (zh ? L"解压到 \"" : L"Extract to \"") + spec + L"\\\"";
        }
        case CommandId::TestArchive: return zh ? L"测试压缩包" : L"Test archive";
        case CommandId::AddToArchive: return zh ? L"添加到压缩包..." : L"Add to archive...";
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
        case CommandId::HashXXH64: return L"XXH64";
        case CommandId::HashMD5: return L"MD5";
        case CommandId::HashSHA1: return L"SHA-1";
        case CommandId::HashSHA256: return L"SHA-256";
        case CommandId::HashSHA384: return L"SHA-384";
        case CommandId::HashSHA512: return L"SHA-512";
        case CommandId::HashSHA3_256: return L"SHA3-256";
        case CommandId::HashBLAKE2sp: return L"BLAKE2sp";
        case CommandId::HashAll: return L"*";
        case CommandId::HashGenerateSHA256: return L"SHA-256 -> " + selection.HashBaseName() + L".sha256";
        case CommandId::HashTestArchive: return zh ? L"测试压缩包 : 校验和" : L"Test archive : Checksum";
        case CommandId::Separator1:
        case CommandId::Separator2:
        case CommandId::Separator3:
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
        case CommandId::Root: return zh ? L"7zip-WinUI 文件管理与压缩工具" : L"7zip-WinUI file manager and archive tools";
        case CommandId::OpenArchive: return zh ? L"在 7zip-WinUI 中打开压缩包" : L"Open the archive in 7zip-WinUI";
        case CommandId::OpenAsGroup: return zh ? L"以指定类型打开压缩包" : L"Open the archive as a specific type";
        case CommandId::ExtractFiles: return zh ? L"显示解压对话框" : L"Show the extract dialog";
        case CommandId::ExtractHere: return zh ? L"将压缩包解压到其所在文件夹" : L"Extract the archive to its folder";
        case CommandId::ExtractToFolder: return zh ? L"将压缩包解压到新建的子文件夹" : L"Extract the archive to a new subfolder";
        case CommandId::TestArchive: return zh ? L"测试压缩包完整性" : L"Test the archive for errors";
        case CommandId::AddToArchive: return zh ? L"显示添加到压缩包对话框" : L"Show the add to archive dialog";
        case CommandId::Compress7z: return zh ? L"将所选项目添加到 7z 压缩包" : L"Add the selected items to a 7z archive";
        case CommandId::CompressZip: return zh ? L"将所选项目添加到 zip 压缩包" : L"Add the selected items to a zip archive";
        case CommandId::HashGroup: return zh ? L"计算校验和" : L"Calculate checksums";
        case CommandId::HashCRC32:
        case CommandId::HashCRC64:
        case CommandId::HashXXH64:
        case CommandId::HashMD5:
        case CommandId::HashSHA1:
        case CommandId::HashSHA256:
        case CommandId::HashSHA384:
        case CommandId::HashSHA512:
        case CommandId::HashSHA3_256:
        case CommandId::HashBLAKE2sp:
            return zh ? L"计算所选项目的校验和" : L"Calculate the checksum of the selected items";
        case CommandId::HashAll:
            return zh ? L"计算所有支持的校验和" : L"Calculate all supported checksums";
        case CommandId::HashGenerateSHA256:
            return zh ? L"创建 SHA-256 校验和文件" : L"Create a SHA-256 checksum file";
        case CommandId::HashTestArchive:
            return zh ? L"测试压缩包并校验其中保存的哈希" : L"Test the archive and verify its stored checksums";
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
        case CommandId::Separator3:
            return CommandState::Enabled;
        case CommandId::OpenArchive:
        case CommandId::OpenAsGroup:
        case CommandId::OpenAsAll:
        case CommandId::OpenAsHash:
        case CommandId::OpenAsHashExtract:
        case CommandId::OpenAs7z:
        case CommandId::OpenAsZip:
        case CommandId::OpenAsCab:
        case CommandId::OpenAsRar:
            return selection.SingleOpenable() ? CommandState::Enabled : CommandState::Hidden;
        case CommandId::ExtractFiles:
        case CommandId::ExtractHere:
        case CommandId::ExtractToFolder:
        case CommandId::TestArchive:
            return CanExtractSelection(selection) ? CommandState::Enabled : CommandState::Hidden;
        case CommandId::AddToArchive:
        case CommandId::CompressZip:
        case CommandId::HashGroup:
        case CommandId::HashCRC32:
        case CommandId::HashCRC64:
        case CommandId::HashXXH64:
        case CommandId::HashMD5:
        case CommandId::HashSHA1:
        case CommandId::HashSHA256:
        case CommandId::HashSHA384:
        case CommandId::HashSHA512:
        case CommandId::HashSHA3_256:
        case CommandId::HashBLAKE2sp:
        case CommandId::HashAll:
            return eligible ? CommandState::Enabled : CommandState::Hidden;
        case CommandId::Compress7z:
        {
            if (!eligible)
            {
                return CommandState::Hidden;
            }
            // Original 7-Zip hides "Add to <name>.7z" when the target would be the
            // first selected file itself.
            const std::wstring target = selection.BaseName() + L".7z";
            if (EqualsNoCase(target, GetLeafName(selection.items[0].path)))
            {
                return CommandState::Hidden;
            }
            return CommandState::Enabled;
        }
        case CommandId::HashGenerateSHA256:
        case CommandId::HashTestArchive:
            return eligible ? CommandState::Enabled : CommandState::Hidden;
        default:
            return CommandState::Hidden;
        }
    }

    bool HasSubCommands(CommandId id)
    {
        return id == CommandId::Root || id == CommandId::HashGroup || id == CommandId::OpenAsGroup;
    }

    bool IsSeparator(CommandId id)
    {
        return id == CommandId::Separator1 || id == CommandId::Separator2 || id == CommandId::Separator3;
    }

    std::vector<CommandId> GetSubCommands(CommandId id)
    {
        if (id == CommandId::Root)
        {
            return {
                CommandId::OpenArchive,
                CommandId::OpenAsGroup,
                CommandId::ExtractFiles,
                CommandId::ExtractHere,
                CommandId::ExtractToFolder,
                CommandId::TestArchive,
                CommandId::Separator1,
                CommandId::AddToArchive,
                CommandId::Compress7z,
                CommandId::CompressZip,
                CommandId::Separator2,
                CommandId::HashGroup,
            };
        }
        if (id == CommandId::OpenAsGroup)
        {
            return {
                CommandId::OpenAsAll,
                CommandId::OpenAsHash,
                CommandId::OpenAsHashExtract,
                CommandId::OpenAs7z,
                CommandId::OpenAsZip,
                CommandId::OpenAsCab,
                CommandId::OpenAsRar,
            };
        }
        if (id == CommandId::HashGroup)
        {
            return {
                CommandId::HashCRC32,
                CommandId::HashCRC64,
                CommandId::HashXXH64,
                CommandId::HashMD5,
                CommandId::HashSHA1,
                CommandId::HashSHA256,
                CommandId::HashSHA384,
                CommandId::HashSHA512,
                CommandId::HashSHA3_256,
                CommandId::HashBLAKE2sp,
                CommandId::HashAll,
                CommandId::Separator3,
                CommandId::HashGenerateSHA256,
                CommandId::HashTestArchive,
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

    std::vector<Invocation> BuildInvocations(CommandId id, const SelectionInfo& selection, const std::wstring& itemListFile)
    {
        std::vector<Invocation> result;
        if (GetState(id, selection) != CommandState::Enabled)
        {
            return result;
        }

        auto appendItems = [&](std::wstring& arguments)
        {
            if (!itemListFile.empty())
            {
                arguments += L" -i@" + QuoteArgument(itemListFile);
                return;
            }
            for (const auto& item : selection.items)
            {
                arguments += L" ";
                arguments += QuoteArgument(item.path);
            }
        };

        std::wstring openAsType;
        if (id == CommandId::OpenAsGroup)
        {
            return result;
        }
        if (IsOpenAsCommand(id, openAsType))
        {
            Invocation invocation;
            invocation.executable = L"7zFM.exe";
            invocation.arguments = L"--open " + QuoteArgument(selection.items[0].path) + L" -t" + openAsType;
            result.push_back(std::move(invocation));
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
        case CommandId::ExtractFiles:
        case CommandId::ExtractHere:
        case CommandId::ExtractToFolder:
        case CommandId::TestArchive:
        {
            const std::wstring baseFolder = selection.ParentDirectory().empty() ? L"." : selection.ParentDirectory();
            for (const auto& item : selection.items)
            {
                std::wstring arguments;
                if (id == CommandId::TestArchive)
                {
                    arguments = L"t " + QuoteArgument(item.path);
                }
                else
                {
                    std::wstring outDir = baseFolder;
                    bool showDialog = false;
                    bool elimDup = false;
                    if (id == CommandId::ExtractToFolder)
                    {
                        const std::wstring spec = selection.items.size() == 1
                            ? GetExtractFolderName(item.path)
                            : L"*";
                        outDir = TrimTrailingSeparators(JoinPath(baseFolder, spec));
                        elimDup = true;
                    }
                    else if (id == CommandId::ExtractFiles)
                    {
                        if (selection.items.size() == 1)
                        {
                            outDir = TrimTrailingSeparators(JoinPath(baseFolder, GetExtractFolderName(item.path)));
                        }
                        else
                        {
                            outDir = TrimTrailingSeparators(JoinPath(baseFolder, L"*"));
                        }
                        showDialog = true;
                    }
                    arguments = L"x " + QuoteArgument(item.path) + L" -o" + QuoteArgument(outDir);
                    if (showDialog)
                    {
                        arguments += L" -ad";
                    }
                    if (elimDup)
                    {
                        arguments += L" -spe";
                    }
                }
                Invocation invocation;
                invocation.executable = L"7zG.exe";
                invocation.arguments = std::move(arguments);
                result.push_back(std::move(invocation));
            }
            break;
        }
        case CommandId::AddToArchive:
        {
            const std::wstring target = JoinPath(selection.ParentDirectory(), selection.BaseName());
            std::wstring arguments = L"a -ad -saa";
            if (!itemListFile.empty())
            {
                arguments += L" -i@" + QuoteArgument(itemListFile) + L" -- " + QuoteArgument(target);
            }
            else
            {
                arguments += L" -- " + QuoteArgument(target);
                appendItems(arguments);
            }
            Invocation invocation;
            invocation.executable = L"7zG.exe";
            invocation.arguments = std::move(arguments);
            result.push_back(std::move(invocation));
            break;
        }
        case CommandId::Compress7z:
        case CommandId::CompressZip:
        {
            const bool is7z = (id == CommandId::Compress7z);
            const wchar_t* type = is7z ? L"7z" : L"zip";
            const wchar_t* extension = is7z ? L".7z" : L".zip";
            const std::wstring target = GetArchiveTargetPath(selection, extension);
            std::wstring arguments = std::wstring(L"a -t") + type + L" -sae";
            if (!itemListFile.empty())
            {
                arguments += L" -i@" + QuoteArgument(itemListFile) + L" -- " + QuoteArgument(target);
            }
            else
            {
                arguments += L" -- " + QuoteArgument(target);
                appendItems(arguments);
            }
            Invocation invocation;
            invocation.executable = L"7zG.exe";
            invocation.arguments = std::move(arguments);
            result.push_back(std::move(invocation));
            break;
        }
        case CommandId::HashGenerateSHA256:
        {
            const std::wstring target = GetHashTargetPath(selection);
            std::wstring arguments = L"a -thash -sae";
            if (!itemListFile.empty())
            {
                arguments += L" -i@" + QuoteArgument(itemListFile) + L" -- " + QuoteArgument(target);
            }
            else
            {
                arguments += L" -- " + QuoteArgument(target);
                appendItems(arguments);
            }
            Invocation invocation;
            invocation.executable = L"7zG.exe";
            invocation.arguments = std::move(arguments);
            result.push_back(std::move(invocation));
            break;
        }
        case CommandId::HashTestArchive:
        {
            // One 7zG per selected hash file (7zG tests one -thash archive per invocation).
            for (const auto& item : selection.items)
            {
                Invocation invocation;
                invocation.executable = L"7zG.exe";
                invocation.arguments = L"t -thash " + QuoteArgument(item.path);
                result.push_back(std::move(invocation));
            }
            break;
        }
        default:
        {
            std::wstring method;
            if (IsHashCommand(id, method))
            {
                std::wstring arguments = L"h -scrc" + method;
                appendItems(arguments);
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
