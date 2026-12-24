#include "CoreApi.h"

#include <cstdint>
#include <string>

#include "7zCrc.h"
#include "7zVersion.h"

namespace SevenZip::Core
{
    std::wstring Get7ZipVersion()
    {
        const wchar_t* version = L"" MY_VERSION;
        return std::wstring(version);
    }

    std::uint32_t Crc32(const void* data, std::size_t size)
    {
        static const bool initialized = []
        {
            CrcGenerateTable();
            return true;
        }();
        (void)initialized;
        return static_cast<std::uint32_t>(CrcCalc(data, size));
    }
}