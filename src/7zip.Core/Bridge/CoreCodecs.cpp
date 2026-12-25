#include <mutex>
#include <string>

#include "BridgeInternal.h"

#include "7zCrc.h"
#include "XzCrc64.h"
#include "7zip/UI/Common/HashCalc.h"

using namespace NWindows;

extern "C" void SevenZipCore_LinkRegistrations();

namespace SevenZip::Core::Internal
{
    CCodecs* GetCodecs()
    {
        static std::once_flag s_once;
        static CCodecs* s_codecs = nullptr;

        std::call_once(s_once, []
        {
            // Forces the generated registration TU (and with it every archive
            // handler and codec) to be linked from the static library.
            SevenZipCore_LinkRegistrations();
            // 7-Zip normally initializes the CRC table in its executable entry
            // point; library hosts must do it before any handler computes CRCs.
            CrcGenerateTable();
            Crc64GenerateTable();

            auto* codecs = new CCodecs();
            if (codecs->Load() == S_OK)
            {
                // 7zG/7zFM register the in-memory "hash" archive handler (a -thash, t -thash)
                // after loading the built-in handlers.
                Codecs_AddHashArcHandler(codecs);
                s_codecs = codecs;
            }
            else
            {
                delete codecs;
                s_codecs = nullptr;
            }
        });
        return s_codecs;
    }

    std::wstring FormatError(HRESULT hr)
    {
        UString message = NError::MyFormatMessage(hr);
        return ToStd(message);
    }
}
