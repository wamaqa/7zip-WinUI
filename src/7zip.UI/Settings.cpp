#include "Settings.h"

#include <algorithm>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <objbase.h>

#include <windows.h>
#include <shlobj.h>
#pragma comment(lib, "shell32.lib")

namespace SevenZip::UI
{
    namespace
    {
        bool EqualsNoCase(const std::wstring& a, const std::wstring& b)
        {
            return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
        }

        std::wstring EscapeJson(const std::wstring& value)
        {
            std::wstring out;
            out.reserve(value.size() + 8);
            for (wchar_t c : value)
            {
                switch (c)
                {
                case L'\\': out += L"\\\\"; break;
                case L'"': out += L"\\\""; break;
                case L'\n': out += L"\\n"; break;
                case L'\r': out += L"\\r"; break;
                case L'\t': out += L"\\t"; break;
                case L'\b': out += L"\\b"; break;
                case L'\f': out += L"\\f"; break;
                default:
                    if (c < 0x20)
                    {
                        wchar_t buffer[8]{};
                        std::swprintf(buffer, 8, L"\\u%04X", static_cast<unsigned>(c));
                        out += buffer;
                    }
                    else
                    {
                        out.push_back(c);
                    }
                    break;
                }
            }
            return out;
        }

        std::wstring ThemeToString(ThemeMode mode)
        {
            switch (mode)
            {
            case ThemeMode::Light: return L"light";
            case ThemeMode::Dark: return L"dark";
            default: return L"system";
            }
        }

        ThemeMode ThemeFromString(const std::wstring& value)
        {
            if (EqualsNoCase(value, L"light")) return ThemeMode::Light;
            if (EqualsNoCase(value, L"dark")) return ThemeMode::Dark;
            return ThemeMode::System;
        }

        std::wstring LanguageToString(LanguageMode mode)
        {
            switch (mode)
            {
            case LanguageMode::English: return L"en-US";
            case LanguageMode::Chinese: return L"zh-CN";
            default: return L"system";
            }
        }

        LanguageMode LanguageFromString(const std::wstring& value)
        {
            if (EqualsNoCase(value, L"en-US") || EqualsNoCase(value, L"en")) return LanguageMode::English;
            if (EqualsNoCase(value, L"zh-CN") || EqualsNoCase(value, L"zh")) return LanguageMode::Chinese;
            return LanguageMode::System;
        }

        class JsonParser
        {
        public:
            explicit JsonParser(const std::wstring& text) : m_text(text) {}

            bool ParseRoot(AppSettings& settings)
            {
                SkipWhitespace();
                if (!Consume(L'{')) return false;
                SkipWhitespace();
                if (Peek() == L'}')
                {
                    ++m_pos;
                    return true;
                }
                for (;;)
                {
                    SkipWhitespace();
                    std::wstring key;
                    if (!ParseString(key)) return false;
                    SkipWhitespace();
                    if (!Consume(L':')) return false;
                    SkipWhitespace();
                    if (!ParseValue(key, settings)) return false;
                    SkipWhitespace();
                    if (Consume(L',')) continue;
                    if (Consume(L'}')) break;
                    return false;
                }
                SkipWhitespace();
                return m_pos == m_text.size();
            }

        private:
            wchar_t Peek() const { return m_pos < m_text.size() ? m_text[m_pos] : L'\0'; }

            bool Consume(wchar_t expected)
            {
                if (Peek() != expected) return false;
                ++m_pos;
                return true;
            }

            void SkipWhitespace()
            {
                while (m_pos < m_text.size())
                {
                    const wchar_t c = m_text[m_pos];
                    if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n') ++m_pos;
                    else break;
                }
            }

            bool ParseString(std::wstring& out)
            {
                out.clear();
                if (!Consume(L'"')) return false;
                while (m_pos < m_text.size())
                {
                    const wchar_t c = m_text[m_pos++];
                    if (c == L'"') return true;
                    if (c != L'\\')
                    {
                        out.push_back(c);
                        continue;
                    }
                    if (m_pos >= m_text.size()) return false;
                    const wchar_t esc = m_text[m_pos++];
                    switch (esc)
                    {
                    case L'"': out.push_back(L'"'); break;
                    case L'\\': out.push_back(L'\\'); break;
                    case L'/': out.push_back(L'/'); break;
                    case L'b': out.push_back(L'\b'); break;
                    case L'f': out.push_back(L'\f'); break;
                    case L'n': out.push_back(L'\n'); break;
                    case L'r': out.push_back(L'\r'); break;
                    case L't': out.push_back(L'\t'); break;
                    case L'u':
                    {
                        if (m_pos + 4 > m_text.size()) return false;
                        unsigned value = 0;
                        for (int i = 0; i < 4; ++i)
                        {
                            const wchar_t h = m_text[m_pos++];
                            unsigned digit = 0;
                            if (h >= L'0' && h <= L'9') digit = static_cast<unsigned>(h - L'0');
                            else if (h >= L'a' && h <= L'f') digit = static_cast<unsigned>(h - L'a' + 10);
                            else if (h >= L'A' && h <= L'F') digit = static_cast<unsigned>(h - L'A' + 10);
                            else return false;
                            value = (value << 4) | digit;
                        }
                        out.push_back(static_cast<wchar_t>(value));
                        break;
                    }
                    default:
                        return false;
                    }
                }
                return false;
            }

            bool ParseInt(int& out)
            {
                SkipWhitespace();
                size_t start = m_pos;
                if (Peek() == L'-') ++m_pos;
                size_t digitsStart = m_pos;
                while (m_pos < m_text.size() && m_text[m_pos] >= L'0' && m_text[m_pos] <= L'9') ++m_pos;
                if (m_pos == digitsStart) return false;
                out = std::wcstol(m_text.substr(start, m_pos - start).c_str(), nullptr, 10);
                return true;
            }

            bool ParseBool(bool& out)
            {
                if (m_text.compare(m_pos, 4, L"true") == 0)
                {
                    m_pos += 4;
                    out = true;
                    return true;
                }
                if (m_text.compare(m_pos, 5, L"false") == 0)
                {
                    m_pos += 5;
                    out = false;
                    return true;
                }
                return false;
            }

            bool SkipValue()
            {
                SkipWhitespace();
                const wchar_t c = Peek();
                if (c == L'"')
                {
                    std::wstring ignored;
                    return ParseString(ignored);
                }
                if (c == L'[')
                {
                    ++m_pos;
                    SkipWhitespace();
                    if (Consume(L']')) return true;
                    for (;;)
                    {
                        if (!SkipValue()) return false;
                        SkipWhitespace();
                        if (Consume(L',')) continue;
                        return Consume(L']');
                    }
                }
                if (c == L'{')
                {
                    ++m_pos;
                    SkipWhitespace();
                    if (Consume(L'}')) return true;
                    for (;;)
                    {
                        SkipWhitespace();
                        std::wstring ignoredKey;
                        if (!ParseString(ignoredKey)) return false;
                        SkipWhitespace();
                        if (!Consume(L':')) return false;
                        if (!SkipValue()) return false;
                        SkipWhitespace();
                        if (Consume(L',')) continue;
                        return Consume(L'}');
                    }
                }
                // number / bool / null
                while (m_pos < m_text.size())
                {
                    const wchar_t ch = m_text[m_pos];
                    if (ch == L',' || ch == L'}' || ch == L']' || ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n') break;
                    ++m_pos;
                }
                return true;
            }

            bool ParseValue(const std::wstring& key, AppSettings& settings)
            {
                const wchar_t c = Peek();
                if (c == L'"')
                {
                    std::wstring value;
                    if (!ParseString(value)) return false;
                    if (key == L"theme") settings.theme = ThemeFromString(value);
                    else if (key == L"language") settings.language = LanguageFromString(value);
                    else if (key == L"compressFormat") settings.compressFormat = value;
                    else if (key == L"hashMethods") settings.hashMethods = value;
                    else if (key == L"recentFiles")
                    {
                        // handled below (array)
                    }
                    return true;
                }
                if (c == L'[')
                {
                    ++m_pos;
                    SkipWhitespace();
                    if (Consume(L']')) return true;
                    for (;;)
                    {
                        SkipWhitespace();
                        if (Peek() == L'"')
                        {
                            std::wstring item;
                            if (!ParseString(item)) return false;
                            if (key == L"recentFiles") settings.recentFiles.push_back(std::move(item));
                            else if (key == L"archiveHistory") settings.archiveHistory.push_back(std::move(item));
                        }
                        else
                        {
                            if (!SkipValue()) return false;
                        }
                        SkipWhitespace();
                        if (Consume(L',')) continue;
                        return Consume(L']');
                    }
                }
                if (c == L't' || c == L'f')
                {
                    bool value = false;
                    if (!ParseBool(value)) return false;
                    if (key == L"sortAscending") settings.sortAscending = value;
                    else if (key == L"showHiddenFiles") settings.showHiddenFiles = value;
                    else if (key == L"compressEncryptHeaders") settings.compressEncryptHeaders = value;
                    else if (key == L"compressZipAes") settings.compressZipAes = value;
                    else if (key == L"compressSolid") settings.compressSolid = value;
                    return true;
                }
                int intValue = 0;
                if (!ParseInt(intValue)) return SkipValue();
                if (key == L"windowWidth") settings.windowWidth = intValue;
                else if (key == L"windowHeight") settings.windowHeight = intValue;
                else if (key == L"sortColumn") settings.sortColumn = intValue;
                else if (key == L"compressLevel") settings.compressLevel = intValue;
                else if (key == L"compressThreads") settings.compressThreads = intValue;
                return true;
            }

            const std::wstring& m_text;
            size_t m_pos = 0;
        };
    }

    void NormalizeSettings(AppSettings& settings)
    {
        if (settings.windowWidth < 640) settings.windowWidth = 640;
        if (settings.windowWidth > 6000) settings.windowWidth = 6000;
        if (settings.windowHeight < 420) settings.windowHeight = 420;
        if (settings.windowHeight > 4000) settings.windowHeight = 4000;
        if (settings.sortColumn < 0 || settings.sortColumn > 4) settings.sortColumn = 0;
        if (static_cast<int>(settings.theme) < 0 || static_cast<int>(settings.theme) > 2) settings.theme = ThemeMode::System;
        if (static_cast<int>(settings.language) < 0 || static_cast<int>(settings.language) > 2) settings.language = LanguageMode::System;
        if (settings.compressFormat.empty()) settings.compressFormat = L"7z";
        if (settings.compressLevel < 0 || settings.compressLevel > 9) settings.compressLevel = 5;
        if (settings.compressThreads < -1 || settings.compressThreads > 128) settings.compressThreads = -1;
        if (settings.hashMethods.empty()) settings.hashMethods = L"SHA256";
        if (settings.recentFiles.size() > 15)
        {
            settings.recentFiles.resize(15);
        }
        if (settings.archiveHistory.size() > 20)
        {
            settings.archiveHistory.resize(20);
        }
    }

    std::wstring SerializeSettings(const AppSettings& settings)
    {
        std::wstring json;
        json += L"{\r\n";
        auto addInt = [&json](const wchar_t* key, long long value)
        {
            json += L"  \"";
            json += key;
            json += L"\": ";
            json += std::to_wstring(value);
            json += L",\r\n";
        };
        auto addBool = [&json](const wchar_t* key, bool value)
        {
            json += L"  \"";
            json += key;
            json += L"\": ";
            json += value ? L"true" : L"false";
            json += L",\r\n";
        };
        auto addString = [&json](const wchar_t* key, const std::wstring& value)
        {
            json += L"  \"";
            json += key;
            json += L"\": \"";
            json += EscapeJson(value);
            json += L"\",\r\n";
        };

        addInt(L"windowWidth", settings.windowWidth);
        addInt(L"windowHeight", settings.windowHeight);
        addInt(L"sortColumn", settings.sortColumn);
        addBool(L"sortAscending", settings.sortAscending);
        addString(L"theme", ThemeToString(settings.theme));
        addString(L"language", LanguageToString(settings.language));
        addBool(L"showHiddenFiles", settings.showHiddenFiles);
        addString(L"compressFormat", settings.compressFormat);
        addInt(L"compressLevel", settings.compressLevel);
        addBool(L"compressEncryptHeaders", settings.compressEncryptHeaders);
        addBool(L"compressZipAes", settings.compressZipAes);
        addInt(L"compressThreads", settings.compressThreads);
        addBool(L"compressSolid", settings.compressSolid);
        addString(L"hashMethods", settings.hashMethods);

        json += L"  \"recentFiles\": [";
        for (size_t i = 0; i < settings.recentFiles.size(); ++i)
        {
            if (i != 0) json += L", ";
            json += L"\"";
            json += EscapeJson(settings.recentFiles[i]);
            json += L"\"";
        }
        json += L"],\r\n";
        json += L"  \"archiveHistory\": [";
        for (size_t i = 0; i < settings.archiveHistory.size(); ++i)
        {
            if (i != 0) json += L", ";
            json += L"\"";
            json += EscapeJson(settings.archiveHistory[i]);
            json += L"\"";
        }
        json += L"]\r\n}\r\n";
        return json;
    }

    bool DeserializeSettings(const std::wstring& json, AppSettings& settings)
    {
        AppSettings parsed;
        JsonParser parser(json);
        if (!parser.ParseRoot(parsed))
        {
            return false;
        }
        NormalizeSettings(parsed);
        settings = std::move(parsed);
        return true;
    }

    std::wstring GetFallbackSettingsDirectory()
    {
        PWSTR localAppData = nullptr;
        std::wstring result;
        if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData != nullptr)
        {
            result = localAppData;
            result += L"\\SevenZipWinUI";
        }
        if (localAppData != nullptr)
        {
            ::CoTaskMemFree(localAppData);
        }
        if (!result.empty())
        {
            ::CreateDirectoryW(result.c_str(), nullptr);
        }
        return result;
    }

    bool LoadSettingsFile(const std::wstring& path, AppSettings& settings)
    {
        std::ifstream stream(std::filesystem::path(path), std::ios::binary);
        if (!stream)
        {
            return false;
        }
        std::string bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        // Strip UTF-8 BOM if present.
        if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF && static_cast<unsigned char>(bytes[1]) == 0xBB && static_cast<unsigned char>(bytes[2]) == 0xBF)
        {
            bytes.erase(0, 3);
        }
        if (bytes.empty())
        {
            return false;
        }
        const int length = ::MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
        std::wstring text(static_cast<size_t>(length), L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), text.data(), length);
        return DeserializeSettings(text, settings);
    }

    bool SaveSettingsFile(const std::wstring& path, const AppSettings& settings)
    {
        const std::wstring json = SerializeSettings(settings);
        const int length = ::WideCharToMultiByte(CP_UTF8, 0, json.data(), static_cast<int>(json.size()), nullptr, 0, nullptr, nullptr);
        std::string bytes(static_cast<size_t>(length), '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, json.data(), static_cast<int>(json.size()), bytes.data(), length, nullptr, nullptr);

        const std::filesystem::path filePath(path);
        std::error_code ec;
        if (filePath.has_parent_path())
        {
            std::filesystem::create_directories(filePath.parent_path(), ec);
        }
        // Write to a temporary file first and replace atomically to avoid partial writes.
        const std::wstring tempPath = path + L".tmp";
        {
            std::ofstream stream(std::filesystem::path(tempPath), std::ios::binary | std::ios::trunc);
            if (!stream)
            {
                return false;
            }
            stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            if (!stream.good())
            {
                return false;
            }
        }
        if (::MoveFileExW(tempPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0)
        {
            ::DeleteFileW(tempPath.c_str());
            return false;
        }
        return true;
    }

    void AddRecentFile(AppSettings& settings, const std::wstring& path, std::size_t maxEntries)
    {
        if (path.empty())
        {
            return;
        }
        auto& files = settings.recentFiles;
        files.erase(std::remove_if(files.begin(), files.end(), [&path](const std::wstring& item)
        {
            return EqualsNoCase(item, path);
        }), files.end());
        files.insert(files.begin(), path);
        if (files.size() > maxEntries)
        {
            files.resize(maxEntries);
        }
    }

    void AddArchiveHistory(AppSettings& settings, const std::wstring& path, std::size_t maxEntries)
    {
        if (path.empty())
        {
            return;
        }
        auto& history = settings.archiveHistory;
        history.erase(std::remove_if(history.begin(), history.end(), [&path](const std::wstring& item)
        {
            return EqualsNoCase(item, path);
        }), history.end());
        history.insert(history.begin(), path);
        if (history.size() > maxEntries)
        {
            history.resize(maxEntries);
        }
    }
}
