#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace SevenZip::UI
{
    enum class ThemeMode
    {
        System = 0,
        Light = 1,
        Dark = 2,
    };

    enum class LanguageMode
    {
        System = 0,
        English = 1,
        Chinese = 2,
    };

    // Persistent application settings (stored in the package LocalState folder as settings.json).
    struct AppSettings
    {
        int windowWidth = 1100;
        int windowHeight = 720;
        int sortColumn = 0;
        bool sortAscending = true;
        ThemeMode theme = ThemeMode::System;
        LanguageMode language = LanguageMode::System;
        bool showHiddenFiles = true;

        // Defaults for the Compress dialog.
        std::wstring compressFormat = L"7z";
        int compressLevel = 5;
        bool compressEncryptHeaders = false;
        bool compressZipAes = true;
        int compressThreads = -1;
        bool compressSolid = true;

        // Default hash methods for the hash UI (comma separated, e.g. "SHA256,CRC32").
        std::wstring hashMethods = L"SHA256";

        // Recent archives/files (most recent first).
        std::vector<std::wstring> recentFiles;

        // Recently used archive names in the Add to archive dialog (ADD-01, most recent first).
        std::vector<std::wstring> archiveHistory;
    };

    // Flat JSON serialization (UTF-16 std::wstring).
    std::wstring SerializeSettings(const AppSettings& settings);
    bool DeserializeSettings(const std::wstring& json, AppSettings& settings);

    bool LoadSettingsFile(const std::wstring& path, AppSettings& settings);
    bool SaveSettingsFile(const std::wstring& path, const AppSettings& settings);

    // %LOCALAPPDATA%\SevenZipWinUI (used when ApplicationData is unavailable, e.g. unpackaged dev runs).
    std::wstring GetFallbackSettingsDirectory();

    // Inserts a path at the front of recentFiles (de-duplicated, maxEntries limit).
    void AddRecentFile(AppSettings& settings, const std::wstring& path, std::size_t maxEntries = 15);

    // Inserts an archive name at the front of archiveHistory (de-duplicated, maxEntries limit).
    void AddArchiveHistory(AppSettings& settings, const std::wstring& path, std::size_t maxEntries = 20);

    // Clamps/normalizes loaded values into valid ranges.
    void NormalizeSettings(AppSettings& settings);
}
