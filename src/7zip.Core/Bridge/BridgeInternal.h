#pragma once

// Internal helpers shared by the 7zip.Core Bridge translation units.
// Only Bridge .cpp files include this header: it pulls in 7-Zip headers and
// must not be included from public headers (CoreApi.h) or from WinRT code.

#include <cstdint>
#include <string>
#include <vector>

#include "CoreApi.h"

#include "Common/MyCom.h"
#include "Common/MyString.h"
#include "Common/StringConvert.h"
#include "Windows/ErrorMsg.h"
#include "7zip/UI/Common/LoadCodecs.h"
#include "7zip/UI/Common/OpenArchive.h"

namespace SevenZip::Core::Internal
{
    // Returns the process-wide codec registry (read-only after first call).
    CCodecs* GetCodecs();

    // Builds a human readable error text for a failed CArchiveLink::Open_Strict call.
    std::wstring BuildArchiveOpenError(const CCodecs* codecs, const CArchiveLink& arcLink);

    // Converts a 7-Zip UString to std::wstring.
    inline std::wstring ToStd(const UString& value)
    {
        return std::wstring(value.Ptr(), value.Len());
    }

    // Converts std::wstring to a 7-Zip UString.
    inline UString ToU(const std::wstring& value)
    {
        return UString(value.c_str());
    }

    // Formats an HRESULT using 7-Zip's system message table.
    std::wstring FormatError(HRESULT hr);
}
