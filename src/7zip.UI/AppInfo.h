#pragma once

#include <string>

namespace SevenZip::UI
{
    // Returns a short "7-Zip <version> (WinUI)" string for display in the shell.
    std::wstring GetAboutText();
}