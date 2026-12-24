#include "AppInfo.h"

#include "CoreApi.h"

namespace SevenZip::UI
{
    std::wstring GetAboutText()
    {
        return L"7-Zip " + SevenZip::Core::Get7ZipVersion() + L" (WinUI 3)";
    }
}