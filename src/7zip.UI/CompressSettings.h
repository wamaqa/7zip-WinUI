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
        std::wstring solidSize;           // e.g. "16m"/"off"; when non-empty overrides `solid`
        int threads = -1;                 // -1 auto, 0 off (single thread), > 0 count
        bool encrypt = false;             // password defined -> encrypt data
        bool encryptHeaders = false;      // 7z: encrypt file names/headers
        bool zipAes = true;               // zip: use AES-256 when encrypting (otherwise ZipCrypto)
        bool passwordDefined = false;
        std::wstring password;
        std::uint64_t volumeSize = 0;     // bytes; 0 = single file
        // Raw advanced parameters entered by the user, e.g. "fb=64" or "mc=24".
        std::vector<Core::CompressProperty> advancedProperties;

        // Add-dialog options (see docs/FEATURE_GAP_AND_UI_COMPARISON.md §2.9).
        Core::UpdateMode updateMode = Core::UpdateMode::AddAndReplace; // ADD-02
        Core::UpdatePathMode pathMode = Core::UpdatePathMode::Relative; // ADD-03
        int memUsePercent = 80;           // ADD-05: 0 = no limit, otherwise e.g. 80 -> "80%"
        bool compressSharedFiles = false; // ADD-07: -ssw
        bool deleteAfterCompressing = false; // ADD-08: -sdel
        bool sfx = false;                 // ADD-06: create SFX archive (requires 7z.sfx)
        // "Options" sub-dialog (ADD-11).
        bool storeSymLinks = false;
        bool storeHardLinks = false;
        bool storeAltStreams = false;
        bool storeSecurity = false;
        bool setArcMTime = false;
        bool preserveATime = false;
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

    // Applies all compression-related settings (options, update mode, path mode,
    // delete-after-compressing) to an update request.
    void ApplyCompressSettings(Core::UpdateRequest& request, const CompressSettings& settings);

    // Returns the path of the 7z.sfx module next to the executable (or in the
    // package Assets folder), or an empty string when it is not available.
    std::wstring FindSfxModulePath();

    // Estimated memory usage shown in the Add dialog (modelled on 7-Zip GUI).
    struct MemoryEstimate
    {
        std::uint64_t compressBytes = 0;
        std::uint64_t decompressBytes = 0;
        bool known = false; // false when the method/formula is unknown
    };
    std::uint64_t GetSystemRamBytes();
    MemoryEstimate EstimateCompressMemory(const CompressSettings& settings);
    // Formats a byte count like 7-Zip's Add dialog: "1632 MB", "26 GB", "1 TB".
    std::wstring FormatMemorySize(std::uint64_t bytes);

    // Parses sizes like "10m", "700M", "5g", "1024k", "2048" (bytes).
    bool ParseSizeText(const std::wstring& text, std::uint64_t& bytes);

    // Formats a byte count compactly for the dialog, e.g. "10m", "700m", "" for 0.
    std::wstring FormatSizeText(std::uint64_t bytes);

    // Parses advanced parameters such as "fb=64 mc=24" or "d=32m; fb=64".
    std::vector<Core::CompressProperty> ParseAdvancedProperties(const std::wstring& text);

    // Returns the archive file extension (with leading dot) for a format id.
    std::wstring GetFormatExtension(const std::wstring& format);
}
