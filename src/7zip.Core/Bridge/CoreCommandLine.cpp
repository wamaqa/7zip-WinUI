#include <algorithm>
#include <cwctype>
#include <string>
#include <vector>

#include <windows.h>
#pragma comment(lib, "shell32.lib")
#include <shellapi.h>

#include "CoreApi.h"

namespace SevenZip::Core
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

        bool ParseCommand(const std::wstring& token, CommandType& command)
        {
            if (token.size() == 2 && std::towlower(token[0]) == L'r' && std::towlower(token[1]) == L'n')
            {
                command = CommandType::Rename;
                return true;
            }
            if (token.size() != 1)
            {
                return false;
            }
            switch (std::towlower(token[0]))
            {
            case L'x': command = CommandType::Extract; return true;
            case L'e': command = CommandType::ExtractFlat; return true;
            case L't': command = CommandType::Test; return true;
            case L'a': command = CommandType::Add; return true;
            case L'd': command = CommandType::Delete; return true;
            case L'u': command = CommandType::Update; return true;
            case L'l': command = CommandType::List; return true;
            case L'b': command = CommandType::Benchmark; return true;
            case L'h': command = CommandType::Hash; return true;
            case L'i': command = CommandType::Info; return true;
            default: return false;
            }
        }

        bool ParseVolumeSize(const std::wstring& text, std::uint64_t& value)
        {
            if (text.empty())
            {
                return false;
            }
            std::uint64_t number = 0;
            size_t index = 0;
            while (index < text.size() && text[index] >= L'0' && text[index] <= L'9')
            {
                const std::uint64_t digit = static_cast<std::uint64_t>(text[index] - L'0');
                if (number > (UINT64_MAX - digit) / 10)
                {
                    return false;
                }
                number = number * 10 + digit;
                ++index;
            }
            if (index == 0)
            {
                return false;
            }
            std::uint64_t multiplier = 1;
            if (index < text.size())
            {
                if (index + 1 != text.size())
                {
                    return false;
                }
                switch (std::towlower(text[index]))
                {
                case L'b': multiplier = 1; break;
                case L'k': multiplier = 1ULL << 10; break;
                case L'm': multiplier = 1ULL << 20; break;
                case L'g': multiplier = 1ULL << 30; break;
                case L't': multiplier = 1ULL << 40; break;
                default: return false;
                }
            }
            if (multiplier != 1 && number > UINT64_MAX / multiplier)
            {
                return false;
            }
            value = number * multiplier;
            return true;
        }

        bool CommandNeedsArchive(CommandType command)
        {
            switch (command)
            {
            case CommandType::Extract:
            case CommandType::ExtractFlat:
            case CommandType::Test:
            case CommandType::Add:
            case CommandType::Delete:
            case CommandType::Update:
            case CommandType::Rename:
            case CommandType::List:
                return true;
            default:
                return false;
            }
        }

        // Reads a 7-Zip list file (-i@<file> / -i!<file>): UTF-16LE (with BOM) or UTF-8
        // text, one item per line. The ShellExt writes list files as UTF-16LE with BOM.
        bool ReadListFile(const std::wstring& path, std::vector<std::wstring>& out, std::wstring& error)
        {
            HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE)
            {
                error = L"Cannot open list file: " + path;
                return false;
            }

            std::string bytes;
            char buffer[16384];
            for (;;)
            {
                DWORD read = 0;
                if (!::ReadFile(file, buffer, sizeof(buffer), &read, nullptr))
                {
                    ::CloseHandle(file);
                    error = L"Cannot read list file: " + path;
                    return false;
                }
                if (read == 0)
                {
                    break;
                }
                bytes.append(buffer, read);
                if (bytes.size() > (64u << 20))
                {
                    ::CloseHandle(file);
                    error = L"List file is too large: " + path;
                    return false;
                }
            }
            ::CloseHandle(file);

            std::wstring text;
            const auto* raw = reinterpret_cast<const unsigned char*>(bytes.data());
            const size_t size = bytes.size();
            if (size >= 2 && raw[0] == 0xFF && raw[1] == 0xFE)
            {
                text.reserve((size - 2) / 2);
                for (size_t i = 2; i + 1 < size; i += 2)
                {
                    text.push_back(static_cast<wchar_t>(raw[i] | (raw[i + 1] << 8)));
                }
            }
            else
            {
                size_t offset = 0;
                if (size >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF)
                {
                    offset = 3;
                }
                const int length = static_cast<int>(size - offset);
                if (length > 0)
                {
                    int wideLength = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                        bytes.data() + offset, length, nullptr, 0);
                    UINT codePage = CP_UTF8;
                    if (wideLength <= 0)
                    {
                        codePage = CP_ACP;
                        wideLength = ::MultiByteToWideChar(CP_ACP, 0, bytes.data() + offset, length, nullptr, 0);
                    }
                    if (wideLength > 0)
                    {
                        text.resize(static_cast<size_t>(wideLength));
                        ::MultiByteToWideChar(codePage, 0, bytes.data() + offset, length, text.data(), wideLength);
                    }
                }
            }

            size_t start = 0;
            while (start <= text.size())
            {
                size_t end = text.find(L'\n', start);
                if (end == std::wstring::npos)
                {
                    end = text.size();
                }
                std::wstring line = text.substr(start, end - start);
                if (!line.empty() && line.back() == L'\r')
                {
                    line.pop_back();
                }
                if (!line.empty())
                {
                    out.push_back(std::move(line));
                }
                if (end == text.size())
                {
                    break;
                }
                start = end + 1;
            }
            return true;
        }
    }

    std::vector<std::wstring> SplitCommandLine(const std::wstring& commandLine)
    {
        std::vector<std::wstring> result;
        int argc = 0;
        LPWSTR* argv = ::CommandLineToArgvW(commandLine.c_str(), &argc);
        if (argv == nullptr)
        {
            return result;
        }
        result.reserve(static_cast<size_t>(argc));
        for (int i = 0; i < argc; ++i)
        {
            result.emplace_back(argv[i]);
        }
        ::LocalFree(argv);
        return result;
    }

    ParsedCommandLine ParseCommandLine(const std::vector<std::wstring>& args)
    {
        ParsedCommandLine parsed;
        bool endOfSwitches = false;
        std::vector<std::wstring> positional;
        std::vector<std::wstring> includeWildcards;
        std::vector<std::wstring> listFileItems;
        std::vector<std::wstring> listFilePaths;

        for (size_t i = 0; i < args.size(); ++i)
        {
            const std::wstring& arg = args[i];
            if (!endOfSwitches && arg == L"--")
            {
                endOfSwitches = true;
                continue;
            }

            if (!endOfSwitches && arg.size() >= 2 && arg[0] == L'-')
            {
                const std::wstring body = arg.substr(1);
                const wchar_t key = std::towlower(body[0]);
                const std::wstring rest = body.substr(1);

                switch (key)
                {
                case L'o':
                    if (rest.empty())
                    {
                        parsed.ok = false;
                        parsed.error = L"Missing output directory after -o";
                        return parsed;
                    }
                    parsed.outputDir = rest;
                    parsed.outputDirSpecified = true;
                    break;

                case L'p':
                    if (rest.empty())
                    {
                        parsed.askPassword = true;
                        parsed.passwordSpecified = false;
                    }
                    else
                    {
                        parsed.password = rest;
                        parsed.passwordSpecified = true;
                        parsed.askPassword = false;
                    }
                    break;

                case L'y':
                    if (!rest.empty())
                    {
                        parsed.ok = false;
                        parsed.error = L"Unknown switch: " + arg;
                        return parsed;
                    }
                    parsed.yesToAll = true;
                    break;

                case L'a':
                    if (rest.size() >= 2 && std::towlower(rest[0]) == L'o')
                    {
                        switch (std::towlower(rest[1]))
                        {
                        case L'a': parsed.overwriteMode = OverwriteMode::Overwrite; parsed.overwriteModeForced = true; break;
                        case L's': parsed.overwriteMode = OverwriteMode::Skip; parsed.overwriteModeForced = true; break;
                        case L'u': parsed.overwriteMode = OverwriteMode::AutoRename; parsed.overwriteModeForced = true; break;
                        case L't': parsed.overwriteMode = OverwriteMode::AutoRename; parsed.overwriteModeForced = true; break;
                        default:
                            parsed.ok = false;
                            parsed.error = L"Unknown overwrite mode: " + arg;
                            return parsed;
                        }
                    }
                    else if (ToLower(rest) == L"d")
                    {
                        // -ad: show the add/extract dialog before running.
                        parsed.showDialog = true;
                    }
                    else
                    {
                        // -ai / -an / -ax switches are accepted for 7zG compatibility and ignored.
                    }
                    break;

                case L't':
                    if (!rest.empty())
                    {
                        parsed.archiveType = rest;
                    }
                    else if (i + 1 < args.size())
                    {
                        parsed.archiveType = args[++i];
                    }
                    else
                    {
                        parsed.ok = false;
                        parsed.error = L"Missing archive type after -t";
                        return parsed;
                    }
                    break;

                case L'i':
                    if (!rest.empty())
                    {
                        if (rest[0] == L'@' || rest[0] == L'!')
                        {
                            // -i@<listfile> / -i!<listfile>: items are read from a list file.
                            const std::wstring listPath = rest.substr(1);
                            if (listPath.empty())
                            {
                                parsed.ok = false;
                                parsed.error = L"Missing list file name after -i@";
                                return parsed;
                            }
                            listFilePaths.push_back(listPath);
                        }
                        else
                        {
                            includeWildcards.push_back(rest);
                        }
                    }
                    break;
                case L'x':
                    // Exclude switches are not supported yet.
                    break;

                case L'b':
                    // -bso0 / -bsp0 / -bse0 output stream switches: ignored (GUI host).
                    break;

                case L's':
                {
                    const std::wstring lowerRest = ToLower(rest);
                    if (lowerRest == L"del")
                    {
                        parsed.deleteAfterCompressing = true;
                    }
                    else if (lowerRest == L"pe")
                    {
                        parsed.eliminateDuplicateFolder = true;
                    }
                    else if (lowerRest == L"aa")
                    {
                        parsed.addExtension = true;
                        parsed.noExtension = false;
                    }
                    else if (lowerRest == L"ae")
                    {
                        parsed.noExtension = true;
                        parsed.addExtension = false;
                    }
                    else if (lowerRest.rfind(L"crc", 0) == 0)
                    {
                        // -scrc[method[,method...]] / -scrc* (hash command)
                        const std::wstring spec = rest.substr(3);
                        if (spec.empty())
                        {
                            parsed.hashMethods.push_back(L"CRC32");
                        }
                        else
                        {
                            size_t start = 0;
                            while (start <= spec.size())
                            {
                                const size_t comma = spec.find(L',', start);
                                const std::wstring part = (comma == std::wstring::npos) ? spec.substr(start) : spec.substr(start, comma - start);
                                if (!part.empty())
                                {
                                    parsed.hashMethods.push_back(part);
                                }
                                if (comma == std::wstring::npos)
                                {
                                    break;
                                }
                                start = comma + 1;
                            }
                        }
                    }
                    // -sccUTF-8, -sni, -snl, ... : ignored.
                    break;
                }

                case L'm':
                {
                    if (rest.empty())
                    {
                        parsed.ok = false;
                        parsed.error = L"Missing method property after -m";
                        return parsed;
                    }
                    CompressProperty property;
                    const size_t eq = rest.find(L'=');
                    if (eq == std::wstring::npos)
                    {
                        property.name = rest;
                    }
                    else
                    {
                        property.name = rest.substr(0, eq);
                        property.value = rest.substr(eq + 1);
                    }
                    parsed.methodProperties.push_back(std::move(property));
                    break;
                }

                case L'v':
                {
                    std::uint64_t volumeSize = 0;
                    if (!ParseVolumeSize(rest, volumeSize) || volumeSize == 0)
                    {
                        parsed.ok = false;
                        parsed.error = L"Incorrect volume size: " + arg;
                        return parsed;
                    }
                    parsed.volumeSizes.push_back(volumeSize);
                    break;
                }

                default:
                    parsed.ok = false;
                    parsed.error = L"Unknown switch: " + arg;
                    return parsed;
                }
                continue;
            }

            positional.push_back(arg);
        }

        if (positional.empty())
        {
            parsed.ok = false;
            parsed.error = L"Command not specified";
            return parsed;
        }

        CommandType command = CommandType::None;
        if (!ParseCommand(positional[0], command))
        {
            parsed.ok = false;
            parsed.error = L"Invalid command: " + positional[0];
            return parsed;
        }
        parsed.command = command;

        size_t index = 1;
        if (CommandNeedsArchive(command))
        {
            if (positional.size() <= index)
            {
                parsed.ok = false;
                parsed.error = L"No archive name specified";
                return parsed;
            }
            parsed.archivePath = positional[index++];
        }

        if (command == CommandType::Rename)
        {
            while (index < positional.size())
            {
                if (index + 1 >= positional.size())
                {
                    parsed.ok = false;
                    parsed.error = L"There is no second file name for rename pair: " + positional[index];
                    return parsed;
                }
                RenamePair pair;
                pair.oldName = positional[index];
                pair.newName = positional[index + 1];
                parsed.renames.push_back(std::move(pair));
                index += 2;
            }
            if (parsed.renames.empty())
            {
                parsed.ok = false;
                parsed.error = L"No rename pairs specified";
                return parsed;
            }
        }
        else
        {
            for (; index < positional.size(); ++index)
            {
                parsed.items.push_back(positional[index]);
            }
            for (const std::wstring& wildcard : includeWildcards)
            {
                parsed.items.push_back(wildcard);
            }
            for (const std::wstring& listPath : listFilePaths)
            {
                std::wstring error;
                if (!ReadListFile(listPath, listFileItems, error))
                {
                    parsed.ok = false;
                    parsed.error = error;
                    return parsed;
                }
            }
            for (std::wstring& item : listFileItems)
            {
                parsed.items.push_back(std::move(item));
            }
        }

        parsed.ok = true;
        return parsed;
    }
}