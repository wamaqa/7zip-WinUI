#include "Formatting.h"

#include <cstdio>
#include <cwchar>
#include <vector>

#include <windows.h>

namespace SevenZip::UI
{
    std::wstring FormatByteSize(std::uint64_t bytes)
    {
        if (bytes < 1024)
        {
            return std::to_wstring(bytes) + L" B";
        }
        static const wchar_t* const kUnits[] = { L"B", L"KB", L"MB", L"GB", L"TB", L"PB" };
        double value = static_cast<double>(bytes);
        size_t unit = 0;
        while (value >= 1024.0 && unit + 1 < (sizeof(kUnits) / sizeof(kUnits[0])))
        {
            value /= 1024.0;
            ++unit;
        }

        wchar_t buffer[64]{};
        std::swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%.2f", value);
        std::wstring text(buffer);
        if (text.find(L'.') != std::wstring::npos)
        {
            while (!text.empty() && text.back() == L'0')
            {
                text.pop_back();
            }
            if (!text.empty() && text.back() == L'.')
            {
                text.pop_back();
            }
        }
        text += L' ';
        text += kUnits[unit];
        return text;
    }

    std::wstring FormatCount(std::uint64_t value)
    {
        std::wstring digits = std::to_wstring(value);
        std::wstring result;
        result.reserve(digits.size() + digits.size() / 3);
        const size_t first = digits.size() % 3;
        for (size_t i = 0; i < digits.size(); ++i)
        {
            if (i != 0 && (i - first) % 3 == 0)
            {
                result.push_back(L',');
            }
            result.push_back(digits[i]);
        }
        return result;
    }

    namespace
    {
        std::wstring FormatFileTimeInternal(std::uint64_t filetime, bool withSeconds)
        {
            if (filetime == 0)
            {
                return {};
            }
            FILETIME ft{};
            ft.dwLowDateTime = static_cast<DWORD>(filetime & 0xFFFFFFFFu);
            ft.dwHighDateTime = static_cast<DWORD>(filetime >> 32);

            SYSTEMTIME utc{};
            if (!::FileTimeToSystemTime(&ft, &utc))
            {
                return {};
            }
            SYSTEMTIME local{};
            if (!::SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local))
            {
                local = utc;
            }
            wchar_t buffer[64]{};
            if (withSeconds)
            {
                std::swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%04u-%02u-%02u %02u:%02u:%02u",
                    local.wYear, local.wMonth, local.wDay, local.wHour, local.wMinute, local.wSecond);
            }
            else
            {
                std::swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%04u-%02u-%02u %02u:%02u",
                    local.wYear, local.wMonth, local.wDay, local.wHour, local.wMinute);
            }
            return buffer;
        }
    }

    std::wstring FormatFileTime(std::uint64_t filetime)
    {
        return FormatFileTimeInternal(filetime, true);
    }

    std::wstring FormatFileTimeShort(std::uint64_t filetime)
    {
        return FormatFileTimeInternal(filetime, false);
    }

    std::wstring FormatAttributes(std::uint32_t attributes, bool isDir)
    {
        std::wstring text;
        if (isDir || (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        {
            text += L'D';
        }
        if ((attributes & FILE_ATTRIBUTE_READONLY) != 0)
        {
            text += L'R';
        }
        if ((attributes & FILE_ATTRIBUTE_HIDDEN) != 0)
        {
            text += L'H';
        }
        if ((attributes & FILE_ATTRIBUTE_SYSTEM) != 0)
        {
            text += L'S';
        }
        if ((attributes & FILE_ATTRIBUTE_ARCHIVE) != 0)
        {
            text += L'A';
        }
        if ((attributes & FILE_ATTRIBUTE_COMPRESSED) != 0)
        {
            text += L'C';
        }
        if ((attributes & FILE_ATTRIBUTE_ENCRYPTED) != 0)
        {
            text += L'E';
        }
        if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
        {
            text += L'L';
        }
        return text;
    }

    std::wstring FormatCrc32(bool defined, std::uint32_t crc)
    {
        if (!defined)
        {
            return {};
        }
        wchar_t buffer[16]{};
        std::swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%08X", crc);
        return buffer;
    }

    std::wstring FormatPercent(std::uint64_t completed, std::uint64_t total)
    {
        if (total == 0)
        {
            return {};
        }
        if (completed >= total)
        {
            return L"100%";
        }
        const std::uint64_t percent = (completed * 100) / total;
        return std::to_wstring(percent) + L"%";
    }

    std::wstring FormatDuration(std::uint64_t totalSeconds)
    {
        const std::uint64_t hours = totalSeconds / 3600;
        const std::uint64_t minutes = (totalSeconds % 3600) / 60;
        const std::uint64_t seconds = totalSeconds % 60;
        wchar_t buffer[64]{};
        std::swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%02llu:%02llu:%02llu",
            static_cast<unsigned long long>(hours),
            static_cast<unsigned long long>(minutes),
            static_cast<unsigned long long>(seconds));
        return buffer;
    }

    std::wstring FormatExitCode(int exitCode)
    {
        switch (exitCode)
        {
        case 0: return L"Success";
        case 1: return L"Warning";
        case 2: return L"Fatal error";
        case 7: return L"Command line error";
        case 8: return L"Not enough memory";
        case 255: return L"Canceled by user";
        default: return L"Exit code " + std::to_wstring(exitCode);
        }
    }
}
