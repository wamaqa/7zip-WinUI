#pragma once

#include <cstdint>
#include <string>

namespace SevenZip::UI
{
    // Human readable size using binary units (e.g. "0 B", "1.5 KB", "12.34 MB").
    std::wstring FormatByteSize(std::uint64_t bytes);

    // Grouped decimal integer, e.g. "1,234,567".
    std::wstring FormatCount(std::uint64_t value);

    // Formats a FILETIME value as local time "yyyy-MM-dd HH:mm:ss".
    std::wstring FormatFileTime(std::uint64_t filetime);

    // Formats a FILETIME value as local date+time "yyyy-MM-dd HH:mm".
    std::wstring FormatFileTimeShort(std::uint64_t filetime);

    // Formats Win32 file attributes as flag letters (D/R/H/S/A/C/E/L).
    std::wstring FormatAttributes(std::uint32_t attributes, bool isDir);

    // Formats an optional CRC-32 as 8 uppercase hex digits (empty when undefined).
    std::wstring FormatCrc32(bool defined, std::uint32_t crc);

    // "45%" / empty when total is 0.
    std::wstring FormatPercent(std::uint64_t completed, std::uint64_t total);

    // Formats a duration in seconds as "HH:MM:SS" (hours are not clamped, e.g. "100:00:00").
    std::wstring FormatDuration(std::uint64_t totalSeconds);

    // Formats a DOS/Windows exit code for display.
    std::wstring FormatExitCode(int exitCode);
}
