#pragma once

#include <string>

namespace SevenZip::UI
{
    // Returns a short "7zip-WinUI <version>" string for display in the shell.
    std::wstring GetAboutText();
}