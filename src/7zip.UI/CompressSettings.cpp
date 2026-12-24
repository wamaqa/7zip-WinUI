#include "CompressSettings.h"

#include <algorithm>
#include <cwctype>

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
            options.solid = settings.solid ? 1 : 0;
        }
        options.threads = settings.threads;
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
        return options;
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
