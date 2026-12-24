#pragma once

#include "FileItem.g.h"
#include "pch.h"

#include <cstdint>

namespace winrt::SevenZip::Fm::implementation
{
    struct FileItem : FileItemT<FileItem>
    {
        FileItem() = default;

        winrt::hstring Name() { return winrt::hstring(m_name.c_str(), static_cast<uint32_t>(m_name.size())); }
        winrt::hstring FullPath() { return winrt::hstring(m_fullPath.c_str(), static_cast<uint32_t>(m_fullPath.size())); }
        winrt::hstring SizeText() { return winrt::hstring(m_sizeText.c_str(), static_cast<uint32_t>(m_sizeText.size())); }
        winrt::hstring ModifiedText() { return winrt::hstring(m_modifiedText.c_str(), static_cast<uint32_t>(m_modifiedText.size())); }
        winrt::hstring AttributesText() { return winrt::hstring(m_attributesText.c_str(), static_cast<uint32_t>(m_attributesText.size())); }
        winrt::hstring CrcText() { return winrt::hstring(m_crcText.c_str(), static_cast<uint32_t>(m_crcText.size())); }
        winrt::hstring MethodText() { return winrt::hstring(m_methodText.c_str(), static_cast<uint32_t>(m_methodText.size())); }
        winrt::hstring IconGlyph() { return winrt::hstring(m_iconGlyph.c_str(), static_cast<uint32_t>(m_iconGlyph.size())); }
        bool IsDirectory() { return m_isDirectory; }
        bool IsReparsePoint() { return m_isReparsePoint; }
        bool IsEncrypted() { return m_isEncrypted; }
        bool HasCrc() { return m_hasCrc; }
        std::uint32_t Crc() { return m_crc; }
        std::uint64_t Size() { return m_size; }
        std::uint64_t Modified() { return m_modified; }

        // Raw data used by code-behind (not projected).
        std::wstring m_name;
        std::wstring m_fullPath;
        std::wstring m_sizeText;
        std::wstring m_modifiedText;
        std::wstring m_attributesText;
        std::wstring m_crcText;
        std::wstring m_methodText;
        std::wstring m_iconGlyph;
        bool m_isDirectory = false;
        bool m_isReparsePoint = false;
        bool m_isEncrypted = false;
        bool m_hasCrc = false;
        std::uint32_t m_crc = 0;
        std::uint64_t m_size = 0;
        std::uint64_t m_modified = 0;
    };
}

namespace winrt::SevenZip::Fm::factory_implementation
{
    struct FileItem : FileItemT<FileItem, implementation::FileItem>
    {
    };
}