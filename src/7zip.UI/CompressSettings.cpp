#include "CompressSettings.h"

#include <algorithm>
#include <cwctype>
#include <thread>

#include <windows.h>

namespace SevenZip::UI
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

        std::wstring Trim(const std::wstring& value)
        {
            size_t begin = 0;
            size_t end = value.size();
            while (begin < end && std::iswspace(value[begin]))
            {
                ++begin;
            }
            while (end > begin && std::iswspace(value[end - 1]))
            {
                --end;
            }
            return value.substr(begin, end - begin);
        }
    }

    const std::vector<CompressFormatInfo>& GetCompressFormats()
    {
        static const std::vector<CompressFormatInfo> formats = {
            { L"7z", L"7z", L".7z", true, true, true, true, false,
              { L"LZMA2", L"LZMA", L"PPMd", L"BZip2", L"Deflate", L"Copy" } },
            { L"zip", L"zip", L".zip", false, true, true, false, true,
              { L"Deflate", L"Deflate64", L"BZip2", L"LZMA", L"PPMd", L"Copy" } },
            { L"tar", L"tar", L".tar", false, false, false, false, false, {} },
            { L"gzip", L"gzip", L".gz", false, false, false, false, false, {} },
            { L"bzip2", L"bzip2", L".bz2", false, false, false, false, false, {} },
            { L"xz", L"xz", L".xz", false, true, false, false, false, { L"LZMA2" } },
        };
        return formats;
    }

    const CompressFormatInfo* FindCompressFormat(const std::wstring& id)
    {
        const std::wstring lower = ToLower(id);
        for (const auto& format : GetCompressFormats())
        {
            if (format.id == lower)
            {
                return &format;
            }
        }
        return nullptr;
    }

    Core::CompressOptions BuildCompressOptions(const CompressSettings& settings)
    {
        Core::CompressOptions options;
        options.format = settings.format.empty() ? L"7z" : settings.format;
        const std::wstring formatLower = ToLower(options.format);
        const CompressFormatInfo* info = FindCompressFormat(formatLower);

        options.level = settings.level;
        if (!settings.method.empty())
        {
            options.method = settings.method;
        }
        if (!settings.dictionarySize.empty())
        {
            options.dictionarySize = settings.dictionarySize;
        }
        if (!settings.wordSize.empty())
        {
            options.wordSize = settings.wordSize;
        }
        if (info != nullptr && info->supportsSolid)
        {
            if (!settings.solidSize.empty())
            {
                options.solidSize = settings.solidSize;
            }
            else
            {
                options.solid = settings.solid ? 1 : 0;
            }
        }
        options.threads = settings.threads;
        if (settings.memUsePercent > 0 && settings.memUsePercent <= 100)
        {
            options.memUse = std::to_wstring(settings.memUsePercent) + L"%";
        }
        options.compressSharedFiles = settings.compressSharedFiles;
        options.encryptHeaders = settings.encrypt && settings.encryptHeaders;
        options.zipAes = settings.encrypt && settings.zipAes;
        if (settings.encrypt && settings.passwordDefined)
        {
            options.passwordDefined = true;
            options.password = settings.password;
        }
        if (settings.volumeSize > 0)
        {
            options.volumeSizes.push_back(settings.volumeSize);
        }
        options.properties = settings.advancedProperties;
        options.storeSymLinks = settings.storeSymLinks;
        options.storeHardLinks = settings.storeHardLinks;
        options.storeAltStreams = settings.storeAltStreams;
        options.storeSecurity = settings.storeSecurity;
        options.setArcMTime = settings.setArcMTime;
        options.preserveATime = settings.preserveATime;
        if (settings.sfx)
        {
            options.sfxModule = FindSfxModulePath();
        }
        return options;
    }

    void ApplyCompressSettings(Core::UpdateRequest& request, const CompressSettings& settings)
    {
        request.compress = BuildCompressOptions(settings);
        request.updateMode = settings.updateMode;
        request.pathMode = settings.pathMode;
        request.deleteAfterCompressing = settings.deleteAfterCompressing;
    }

    std::wstring FindSfxModulePath()
    {
        wchar_t modulePath[MAX_PATH * 4]{};
        const DWORD length = ::GetModuleFileNameW(nullptr, modulePath, static_cast<DWORD>(std::size(modulePath)));
        if (length == 0 || length >= std::size(modulePath))
        {
            return {};
        }
        std::wstring dir(modulePath, length);
        const size_t slash = dir.find_last_of(L"\\/");
        if (slash == std::wstring::npos)
        {
            return {};
        }
        dir.resize(slash);
        const std::wstring candidates[] = {
            dir + L"\\7z.sfx",
            dir + L"\\..\\7z.sfx",
            dir + L"\\Assets\\7z.sfx",
            dir + L"\\..\\Assets\\7z.sfx",
        };
        for (const std::wstring& candidate : candidates)
        {
            const DWORD attributes = ::GetFileAttributesW(candidate.c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
            {
                wchar_t full[MAX_PATH * 4]{};
                const DWORD fullLength = ::GetFullPathNameW(candidate.c_str(), static_cast<DWORD>(std::size(full)), full, nullptr);
                if (fullLength > 0 && fullLength < std::size(full))
                {
                    return std::wstring(full, fullLength);
                }
                return candidate;
            }
        }
        return {};
    }

    std::uint64_t GetSystemRamBytes()
    {
        MEMORYSTATUSEX status{};
        status.dwLength = sizeof(status);
        if (::GlobalMemoryStatusEx(&status))
        {
            return static_cast<std::uint64_t>(status.ullTotalPhys);
        }
        return 0;
    }

    std::wstring FormatMemorySize(std::uint64_t bytes)
    {
        if (bytes == 0)
        {
            return L"0 MB";
        }
        const std::uint64_t mb = 1ULL << 20;
        const std::uint64_t gb = 1ULL << 30;
        const std::uint64_t tb = 1ULL << 40;
        if (bytes <= 16 * gb)
        {
            return std::to_wstring((bytes + mb - 1) / mb) + L" MB";
        }
        if (bytes <= 64 * tb)
        {
            return std::to_wstring((bytes + gb - 1) / gb) + L" GB";
        }
        return std::to_wstring((bytes + tb - 1) / tb) + L" TB";
    }

    MemoryEstimate EstimateCompressMemory(const CompressSettings& settings)
    {
        // Modelled after 7-Zip GUI's CCompressDialog::GetMemoryUsage_Threads_Dict_DecompMem.
        MemoryEstimate estimate;
        const std::wstring format = ToLower(settings.format.empty() ? L"7z" : settings.format);
        const int level = (settings.level >= 0 && settings.level <= 9) ? settings.level : 5;

        std::wstring method = ToLower(settings.method);
        if (method.empty())
        {
            if (format == L"zip" || format == L"gzip") method = L"deflate";
            else if (format == L"bzip2") method = L"bzip2";
            else if (format == L"tar") method = L"copy";
            else method = L"lzma2"; // 7z / xz
        }

        auto levelDict = [level]() -> std::uint64_t
        {
            if (level <= 1) return 1ULL << 20;
            if (level <= 3) return 4ULL << 20;
            if (level <= 5) return 16ULL << 20;
            if (level <= 7) return 32ULL << 20;
            return 64ULL << 20;
        };

        std::uint64_t dict = 0;
        if (!settings.dictionarySize.empty())
        {
            std::uint64_t parsed = 0;
            if (ParseSizeText(settings.dictionarySize, parsed) && parsed > 0)
            {
                dict = parsed;
            }
        }
        if (dict == 0)
        {
            if (method == L"deflate" || method == L"deflate64" || method == L"copy" || method == L"bzip2")
            {
                dict = 32ULL << 10; // not used for these codecs
            }
            else
            {
                dict = levelDict();
            }
        }

        std::uint64_t threads = 0;
        if (settings.threads < 0)
        {
            threads = static_cast<std::uint64_t>(std::thread::hardware_concurrency());
            if (threads == 0) threads = 1;
            if (threads > 64) threads = 64;
        }
        else if (settings.threads == 0)
        {
            threads = 1;
        }
        else
        {
            threads = static_cast<std::uint64_t>(settings.threads);
        }

        const std::uint64_t mb = 1ULL << 20;
        if (method == L"copy" || level == 0)
        {
            estimate.compressBytes = 1 * mb;
            estimate.decompressBytes = 1 * mb;
            estimate.known = true;
            return estimate;
        }

        std::uint64_t mainZipThreads = 1;
        if (format == L"zip")
        {
            if (method == L"lzma" && threads > 1 && level >= 5)
            {
                mainZipThreads = threads / 2;
                if (mainZipThreads < 1) mainZipThreads = 1;
                if (mainZipThreads > 1)
                {
                    estimate.compressBytes += mainZipThreads * ((sizeof(size_t)) << 23);
                }
            }
            else
            {
                mainZipThreads = threads > 0 ? threads : 1;
            }
        }

        if (method == L"lzma" || method == L"lzma2")
        {
            const std::uint64_t maxDict = 1ULL << 30; // 1 GB cap for the estimate
            const std::uint64_t d = (dict >= maxDict) ? maxDict : dict;
            std::uint32_t hs = static_cast<std::uint32_t>(d - 1);
            hs |= hs >> 1;
            hs |= hs >> 2;
            hs |= hs >> 4;
            hs |= hs >> 8;
            hs >>= 1;
            if (hs >= (1u << 24)) hs >>= 1;
            hs |= (1u << 16) - 1;
            if (level < 5) hs |= (256u << 10) - 1;
            hs++;
            std::uint64_t size1 = static_cast<std::uint64_t>(hs) * 4;
            size1 += d * 4;
            if (level >= 5) size1 += d * 4;
            size1 += 2 * mb;

            std::uint64_t numThreads1 = 1;
            if (threads > 1 && level >= 5)
            {
                size1 += 2 * mb + 4 * mb;
                numThreads1 = 2;
            }
            std::uint64_t numBlockThreads = threads / numThreads1;
            if (numBlockThreads == 0) numBlockThreads = 1;

            std::uint64_t chunkSize = 0;
            if (method != L"lzma" && numBlockThreads != 1)
            {
                chunkSize = d << 2;
                const std::uint64_t minSize = 1ULL << 20;
                const std::uint64_t maxSize = 1ULL << 28;
                if (chunkSize < minSize) chunkSize = minSize;
                if (chunkSize > maxSize) chunkSize = maxSize;
                if (chunkSize < d) chunkSize = d;
                chunkSize += minSize - 1;
                chunkSize &= ~(minSize - 1);
            }
            std::uint64_t size = 0;
            if (chunkSize == 0)
            {
                const std::uint64_t blockSizeMax = static_cast<std::uint64_t>(0xFFFFFFFFu) - (1u << 16);
                std::uint64_t blockSize = d + (1 << 16) + (numThreads1 > 1 ? (1 << 20) : 0);
                blockSize += (blockSize >> (blockSize < (1ULL << 30) ? 1 : 2));
                if (blockSize >= blockSizeMax) blockSize = blockSizeMax;
                size += numBlockThreads * (size1 + blockSize);
            }
            else
            {
                size += numBlockThreads * (size1 + chunkSize);
                const std::uint64_t numPackChunks = numBlockThreads + (numBlockThreads / 8) + 1;
                if (chunkSize < (1ULL << 26)) numBlockThreads++;
                if (chunkSize < (1ULL << 24)) numBlockThreads++;
                if (chunkSize < (1ULL << 22)) numBlockThreads++;
                size += numPackChunks * chunkSize;
            }
            estimate.compressBytes += size;
            estimate.decompressBytes = d + 2 * mb;
            estimate.known = true;
            return estimate;
        }

        if (method == L"ppmd")
        {
            estimate.decompressBytes = dict + 2 * mb;
            estimate.compressBytes += estimate.decompressBytes * (format == L"zip" ? threads : 1);
            estimate.known = true;
            return estimate;
        }

        if (method == L"deflate" || method == L"deflate64")
        {
            std::uint64_t size1 = 3 * mb + 1 * mb;
            estimate.compressBytes += size1 * mainZipThreads;
            estimate.decompressBytes = 2 * mb;
            estimate.known = true;
            return estimate;
        }

        if (method == L"bzip2")
        {
            estimate.decompressBytes = 7 * mb;
            estimate.compressBytes += 10 * mb * threads;
            estimate.known = true;
            return estimate;
        }

        estimate.known = false;
        return estimate;
    }

    bool ParseSizeText(const std::wstring& text, std::uint64_t& bytes)
    {
        const std::wstring value = Trim(text);
        if (value.empty())
        {
            bytes = 0;
            return true;
        }
        std::uint64_t number = 0;
        size_t index = 0;
        while (index < value.size() && value[index] >= L'0' && value[index] <= L'9')
        {
            const std::uint64_t digit = static_cast<std::uint64_t>(value[index] - L'0');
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
        if (index < value.size())
        {
            std::wstring suffix = ToLower(value.substr(index));
            if (suffix == L"b") multiplier = 1;
            else if (suffix == L"k" || suffix == L"kb") multiplier = 1ULL << 10;
            else if (suffix == L"m" || suffix == L"mb") multiplier = 1ULL << 20;
            else if (suffix == L"g" || suffix == L"gb") multiplier = 1ULL << 30;
            else if (suffix == L"t" || suffix == L"tb") multiplier = 1ULL << 40;
            else return false;
        }
        if (multiplier != 1 && number > UINT64_MAX / multiplier)
        {
            return false;
        }
        bytes = number * multiplier;
        return true;
    }

    std::wstring FormatSizeText(std::uint64_t bytes)
    {
        if (bytes == 0)
        {
            return {};
        }
        static const wchar_t* const kSuffixes[] = { L"", L"k", L"m", L"g", L"t" };
        std::uint64_t value = bytes;
        size_t suffix = 0;
        while (value >= 1024 && (value % 1024) == 0 && suffix + 1 < sizeof(kSuffixes) / sizeof(kSuffixes[0]))
        {
            value /= 1024;
            ++suffix;
        }
        return std::to_wstring(value) + kSuffixes[suffix];
    }

    std::vector<Core::CompressProperty> ParseAdvancedProperties(const std::wstring& text)
    {
        std::vector<Core::CompressProperty> result;
        std::wstring current;
        auto flush = [&result, &current]()
        {
            const std::wstring token = Trim(current);
            current.clear();
            if (token.empty())
            {
                return;
            }
            // Allow both "-mfoo=bar" and "foo=bar" forms.
            std::wstring body = token;
            if (body.size() > 2 && (body[0] == L'-' || body[0] == L'/') && (body[1] == L'm' || body[1] == L'M'))
            {
                body = body.substr(2);
            }
            Core::CompressProperty property;
            const size_t eq = body.find(L'=');
            if (eq == std::wstring::npos)
            {
                property.name = body;
            }
            else
            {
                property.name = body.substr(0, eq);
                property.value = body.substr(eq + 1);
            }
            if (!property.name.empty())
            {
                result.push_back(std::move(property));
            }
        };

        for (wchar_t c : text)
        {
            if (std::iswspace(c) || c == L';')
            {
                flush();
            }
            else
            {
                current.push_back(c);
            }
        }
        flush();
        return result;
    }

    std::wstring GetFormatExtension(const std::wstring& format)
    {
        if (const CompressFormatInfo* info = FindCompressFormat(format))
        {
            return info->extension;
        }
        return L"." + ToLower(format);
    }
}
