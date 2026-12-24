#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "CoreApi.h"

namespace SevenZip::UI
{
    // UI-level compression settings shared by 7zFM's CompressDialog and other hosts.
    struct CompressSettings
    {
        std::wstring format = L"7z";      // "7z", "zip", "tar", "gzip", "bzip2", "xz"
        int level = 5;                    // 0 (Store), 1, 3, 5, 7, 9 (Ultra)
        std::wstring method;              // empty = format default; "LZMA2", "Deflate", "Copy", ...
        std::wstring dictionarySize;      // e.g. "16m"; empty = auto
        std::wstring wordSize;            // e.g. "64"; empty = auto
        bool solid = true;                // 7z only
        int threads = -1;                 // -1 auto, 0 off (single thread), > 0 count
        bool encrypt = false;             // password defined -> encrypt data
        bool encryptHeaders = false;      // 7z: encrypt file names/headers
        bool zipAes = true;               // zip: use AES-256 when encrypting (otherwise ZipCrypto)
        bool passwordDefined = false;
        std::wstring password;
        std::uint64_t volumeSize = 0;     // bytes; 0 = single file
        // Raw advanced parameters entered by the user, e.g. "fb=64" or "mc=24".
        std::vector<Core::CompressProperty> advancedProperties;
    };

    struct CompressFormatInfo
    {
        std::wstring id;             // format name passed to Core
        std::wstring displayName;
        std::wstring extension;      // e.g. ".7z"
        bool supportsSolid = false;
        bool supportsMethods = true;
        bool supportsEncryption = false;
        bool supportsHeaderEncryption = false;
        bool supportsZipAes = false;
        std::vector<std::wstring> methods; // suggested method names (empty = format default)
    };

    const std::vector<CompressFormatInfo>& GetCompressFormats();
    const CompressFormatInfo* FindCompressFormat(const std::wstring& id);

    // Normalized configuration -> Core request options.
    Core::CompressOptions BuildCompressOptions(const CompressSettings& settings);

    // Parses sizes like "10m", "700M", "5g", "1024k", "2048" (bytes).
    bool ParseSizeText(const std::wstring& text, std::uint64_t& bytes);

    // Formats a byte count compactly for the dialog, e.g. "10m", "700m", "" for 0.
    std::wstring FormatSizeText(std::uint64_t bytes);

    // Parses advanced parameters such as "fb=64 mc=24" or "d=32m; fb=64".
    std::vector<Core::CompressProperty> ParseAdvancedProperties(const std::wstring& text);

    // Returns the archive file extension (with leading dot) for a format id.
    std::wstring GetFormatExtension(const std::wstring& format);
}
