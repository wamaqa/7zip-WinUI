#include "AppInfo.h"

#include "CoreApi.h"

namespace SevenZip::UI
{
    std::wstring GetAboutText()
    {
        return L"7zip-WinUI " + SevenZip::Core::Get7ZipVersion();
    }
}