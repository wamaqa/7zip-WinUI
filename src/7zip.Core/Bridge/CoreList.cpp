#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>

#include "BridgeInternal.h"

#include "Windows/FileDir.h"
#include "Windows/FileFind.h"
#include "Windows/PropVariant.h"
#include "Windows/PropVariantUtils.h"
#include "Windows/TimeUtils.h"
#include "7zip/PropID.h"
#include "7zip/Archive/IArchive.h"
#include "7zip/UI/Common/OpenArchive.h"

using namespace NWindows;
using namespace NFile;
using namespace NFind;

namespace SevenZip::Core
{
    namespace
    {
        std::wstring JoinPath(const std::wstring& dir, const std::wstring& name)
        {
            if (dir.empty())
            {
                return name;
            }
            std::wstring result = dir;
            const wchar_t last = result.back();
            if (last != L'\\' && last != L'/')
            {
                result.push_back(L'\\');
            }
            result += name;
            return result;
        }

        std::uint64_t FileTimeToU64(const FILETIME& ft)
        {
            return (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
        }

        class OpenCallbackUI final : public IOpenCallbackUI
        {
        public:
            explicit OpenCallbackUI(PasswordCallback* passwordCallback)
                : _getPassword(passwordCallback)
            {
            }

            bool canceled = false;
            bool passwordWasAsked = false;

            Z7_IFACE_IMP(IOpenCallbackUI)

        private:
            PasswordCallback* _getPassword;
        };

        HRESULT OpenCallbackUI::Open_CheckBreak()
        {
            return S_OK;
        }

        HRESULT OpenCallbackUI::Open_SetTotal(const UInt64* /*files*/, const UInt64* /*bytes*/)
        {
            return S_OK;
        }

        HRESULT OpenCallbackUI::Open_SetCompleted(const UInt64* /*files*/, const UInt64* /*bytes*/)
        {
            return S_OK;
        }

        HRESULT OpenCallbackUI::Open_Finished()
        {
            return S_OK;
        }

        HRESULT OpenCallbackUI::Open_CryptoGetTextPassword(BSTR* password)
        {
            if (password == nullptr)
            {
                return E_POINTER;
            }
            *password = nullptr;
            if (_getPassword == nullptr || !*_getPassword)
            {
                canceled = true;
                return E_ABORT;
            }

            std::wstring value;
            const bool previousFailed = passwordWasAsked;
            passwordWasAsked = true;
            bool ok = false;
            try
            {
                ok = (*_getPassword)(value, previousFailed);
            }
            catch (...)
            {
                ok = false;
            }
            if (!ok)
            {
                canceled = true;
                return E_ABORT;
            }
            *password = ::SysAllocStringLen(value.c_str(), static_cast<UINT>(value.size()));
            return *password != nullptr ? S_OK : E_OUTOFMEMORY;
        }

        bool GetBoolProp(IInArchive* archive, UInt32 index, PROPID id, bool defaultValue)
        {
            NCOM::CPropVariant prop;
            if (archive->GetProperty(index, id, &prop) == S_OK && prop.vt == VT_BOOL)
            {
                return prop.boolVal != VARIANT_FALSE;
            }
            return defaultValue;
        }

        bool GetU64Prop(IInArchive* archive, UInt32 index, PROPID id, std::uint64_t& value)
        {
            NCOM::CPropVariant prop;
            if (archive->GetProperty(index, id, &prop) != S_OK)
            {
                return false;
            }
            switch (prop.vt)
            {
            case VT_UI1: value = prop.bVal; return true;
            case VT_UI2: value = prop.uiVal; return true;
            case VT_UI4: value = prop.ulVal; return true;
            case VT_UI8: value = static_cast<std::uint64_t>(prop.uhVal.QuadPart); return true;
            case VT_I1: value = static_cast<std::uint64_t>(prop.cVal); return true;
            case VT_I2: value = static_cast<std::uint64_t>(prop.iVal); return true;
            case VT_I4: value = static_cast<std::uint64_t>(prop.lVal); return true;
            case VT_I8: value = static_cast<std::uint64_t>(prop.hVal.QuadPart); return true;
            default: return false;
            }
        }

        bool GetUInt32Prop(IInArchive* archive, UInt32 index, PROPID id, std::uint32_t& value)
        {
            std::uint64_t v = 0;
            if (!GetU64Prop(archive, index, id, v))
            {
                return false;
            }
            value = static_cast<std::uint32_t>(v);
            return true;
        }

        bool GetFileTimeProp(IInArchive* archive, UInt32 index, PROPID id, std::uint64_t& value)
        {
            NCOM::CPropVariant prop;
            if (archive->GetProperty(index, id, &prop) == S_OK && prop.vt == VT_FILETIME)
            {
                value = FileTimeToU64(prop.filetime);
                return true;
            }
            return false;
        }

        std::wstring GetStringProp(IInArchive* archive, UInt32 index, PROPID id)
        {
            NCOM::CPropVariant prop;
            if (archive->GetProperty(index, id, &prop) == S_OK && prop.vt == VT_BSTR && prop.bstrVal != nullptr)
            {
                return std::wstring(prop.bstrVal, ::SysStringLen(prop.bstrVal));
            }
            return {};
        }

        std::wstring LeafName(const std::wstring& pathInArchive, bool isDir)
        {
            size_t end = pathInArchive.size();
            while (end > 0 && (pathInArchive[end - 1] == L'\\' || pathInArchive[end - 1] == L'/'))
            {
                --end;
            }
            const size_t slash = pathInArchive.find_last_of(L"\\/", end == 0 ? 0 : end - 1);
            if (slash == std::wstring::npos || slash >= end)
            {
                return pathInArchive.substr(0, end);
            }
            return pathInArchive.substr(slash + 1, end - slash - 1);
        }

        std::wstring TrimTrailingSeparators(const std::wstring& path)
        {
            std::wstring result = path;
            while (result.size() > 1 && (result.back() == L'\\' || result.back() == L'/'))
            {
                if (result.size() == 3 && result[1] == L':')
                {
                    break;
                }
                result.pop_back();
            }
            return result;
        }
    }

    namespace Internal
    {
        std::wstring BuildArchiveOpenError(const CCodecs* codecs, const CArchiveLink& arcLink)
        {
            std::wstring text;
            if (arcLink.PasswordWasAsked)
            {
                text = L"Cannot open encrypted archive. Wrong password?";
            }
            else if (arcLink.NonOpen_ErrorInfo.ErrorFormatIndex >= 0 && codecs != nullptr)
            {
                const UString& format = codecs->Formats[static_cast<unsigned>(arcLink.NonOpen_ErrorInfo.ErrorFormatIndex)].Name;
                text = L"Cannot open the file as ";
                text += ToStd(format);
                text += L" archive";
            }
            else
            {
                text = L"Cannot open the file as archive";
            }
            if (!arcLink.NonOpen_ErrorInfo.ErrorMessage.IsEmpty())
            {
                text += L": ";
                text += ToStd(arcLink.NonOpen_ErrorInfo.ErrorMessage);
            }
            return text;
        }
    }

    DirectoryListing ListDirectory(const std::wstring& directoryPath)
    {
        DirectoryListing result;
        std::wstring dir = TrimTrailingSeparators(directoryPath);
        if (dir.empty())
        {
            result.error = L"Empty path";
            return result;
        }

        const DWORD attrs = ::GetFileAttributesW(dir.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES)
        {
            const DWORD err = ::GetLastError();
            result.error = Internal::FormatError(HRESULT_FROM_WIN32(err));
            return result;
        }
        if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            result.error = L"The item is not a directory";
            return result;
        }

        try
        {
            FString prefix = Internal::ToU(dir);
            prefix.Add_PathSepar();

            CEnumerator enumerator;
            enumerator.SetDirPrefix(prefix);
            CFileInfo fi;
            while (enumerator.Next(fi))
            {
                FileEntry entry;
                entry.name = Internal::ToStd(fi.Name);
                entry.fullPath = JoinPath(dir, entry.name);
                entry.isDir = fi.IsDir();
                entry.isReparsePoint = fi.HasReparsePoint();
                entry.size = static_cast<std::uint64_t>(fi.Size);
                FILETIME ft{};
                FiTime_To_FILETIME(fi.MTime, ft);
                entry.mtime = FileTimeToU64(ft);
                FiTime_To_FILETIME(fi.CTime, ft);
                entry.ctime = FileTimeToU64(ft);
                FiTime_To_FILETIME(fi.ATime, ft);
                entry.atime = FileTimeToU64(ft);
                entry.attributes = static_cast<std::uint32_t>(fi.Attrib);
                result.entries.push_back(std::move(entry));
            }
            result.ok = true;
        }
        catch (...)
        {
            result.ok = false;
            result.error = L"Unexpected error while listing directory";
        }
        return result;
    }

    std::vector<DriveInfo> GetDrives()
    {
        std::vector<DriveInfo> drives;
        wchar_t buffer[512]{};
        const DWORD length = ::GetLogicalDriveStringsW(ARRAYSIZE(buffer) - 1, buffer);
        if (length == 0)
        {
            return drives;
        }

        for (const wchar_t* p = buffer; *p != 0; p += std::wcslen(p) + 1)
        {
            DriveInfo info;
            info.rootPath = p;
            info.driveType = ::GetDriveTypeW(p);

            wchar_t volumeName[MAX_PATH + 1]{};
            wchar_t fileSystem[MAX_PATH + 1]{};
            if (::GetVolumeInformationW(p, volumeName, ARRAYSIZE(volumeName), nullptr, nullptr, nullptr, fileSystem, ARRAYSIZE(fileSystem)))
            {
                info.volumeLabel = volumeName;
                info.fileSystem = fileSystem;
            }

            ULARGE_INTEGER total{}, freeBytes{};
            if (::GetDiskFreeSpaceExW(p, nullptr, &total, &freeBytes))
            {
                info.totalBytes = total.QuadPart;
                info.freeBytes = freeBytes.QuadPart;
            }

            std::wstring driveLetter = info.rootPath.substr(0, 2); // "C:"
            std::wstring kind;
            switch (info.driveType)
            {
            case DRIVE_FIXED: kind = L"Local Disk"; break;
            case DRIVE_REMOVABLE: kind = L"Removable Disk"; break;
            case DRIVE_REMOTE: kind = L"Network Drive"; break;
            case DRIVE_CDROM: kind = L"CD Drive"; break;
            case DRIVE_RAMDISK: kind = L"RAM Disk"; break;
            default: kind = L"Drive"; break;
            }

            if (!info.volumeLabel.empty())
            {
                info.displayName = info.volumeLabel + L" (" + driveLetter + L")";
            }
            else
            {
                info.displayName = kind + L" (" + driveLetter + L")";
            }
            drives.push_back(std::move(info));
        }
        return drives;
    }

    bool IsDirectory(const std::wstring& path)
    {
        const DWORD attrs = ::GetFileAttributesW(path.c_str());
        return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }

    bool PathExists(const std::wstring& path)
    {
        return ::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    }

    ArchiveListing ListArchive(const std::wstring& archivePath, PasswordCallback passwordCallback, const std::wstring& archiveType)
    {
        ArchiveListing result;
        try
        {
            CCodecs* codecs = Internal::GetCodecs();
            if (codecs == nullptr)
            {
                result.error = L"7-Zip codecs failed to load";
                return result;
            }

            OpenCallbackUI openCallback(&passwordCallback);

            CObjectVector<COpenType> types;
            if (!archiveType.empty())
            {
                if (!ParseOpenTypes(*codecs, Internal::ToU(archiveType), types))
                {
                    result.error = L"Unsupported archive type: " + archiveType;
                    return result;
                }
            }
            CIntVector excludedFormats;
            CObjectVector<CProperty> props;
            COpenOptions options;
            options.codecs = codecs;
            options.types = &types;
            options.excludedFormats = &excludedFormats;
            options.props = &props;
            options.filePath = Internal::ToU(archivePath);

            CArchiveLink arcLink;
            const HRESULT openResult = arcLink.Open_Strict(options, &openCallback);
            if (openCallback.canceled || openResult == E_ABORT)
            {
                result.canceled = true;
                result.error = L"Canceled";
                return result;
            }
            if (openResult != S_OK)
            {
                result.error = Internal::BuildArchiveOpenError(codecs, arcLink);
                return result;
            }

            const CArc& arc = arcLink.Arcs.Back();
            result.formatName = codecs->GetFormatNamePtr(arc.FormatIndex);

            IInArchive* archive = arcLink.GetArchive();
            UInt32 numItems = 0;
            if (archive == nullptr || archive->GetNumberOfItems(&numItems) != S_OK)
            {
                result.error = L"Cannot read archive item list";
                return result;
            }

            result.entries.reserve(numItems);
            for (UInt32 i = 0; i < numItems; ++i)
            {
                ArchiveEntry entry;

                CReadArcItem item;
                if (arc.GetItem(i, item) == S_OK)
                {
                    entry.path = Internal::ToStd(item.Path);
                    entry.isDir = item.IsDir;
                }
                else
                {
                    entry.path = GetStringProp(archive, i, kpidPath);
                    entry.isDir = GetBoolProp(archive, i, kpidIsDir, false);
                }

                // Normalize separators and drop a trailing separator on folders.
                for (wchar_t& c : entry.path)
                {
                    if (c == L'/')
                    {
                        c = L'\\';
                    }
                }
                while (!entry.path.empty() && entry.path.back() == L'\\')
                {
                    entry.path.pop_back();
                }
                entry.name = LeafName(entry.path, entry.isDir);
                if (entry.name.empty())
                {
                    entry.name = entry.path;
                }

                entry.encrypted = GetBoolProp(archive, i, kpidEncrypted, false);

                std::uint64_t value = 0;
                if (GetU64Prop(archive, i, kpidSize, value))
                {
                    entry.sizeDefined = true;
                    entry.size = value;
                }
                if (GetU64Prop(archive, i, kpidPackSize, value))
                {
                    entry.packedSizeDefined = true;
                    entry.packedSize = value;
                }
                if (GetFileTimeProp(archive, i, kpidMTime, value))
                {
                    entry.mtimeDefined = true;
                    entry.mtime = value;
                }
                std::uint32_t value32 = 0;
                if (GetUInt32Prop(archive, i, kpidAttrib, value32))
                {
                    entry.attribDefined = true;
                    entry.attributes = value32;
                }
                if (GetUInt32Prop(archive, i, kpidCRC, value32))
                {
                    entry.crcDefined = true;
                    entry.crc = value32;
                }
                if (!entry.isDir)
                {
                    entry.method = GetStringProp(archive, i, kpidMethod);
                }

                result.entries.push_back(std::move(entry));
            }

            arcLink.Close();
            result.ok = true;
        }
        catch (...)
        {
            result.ok = false;
            result.error = L"Unexpected error while opening archive";
        }
        return result;
    }

    bool IsArchiveFile(const std::wstring& archivePath, PasswordCallback passwordCallback)
    {
        if (IsDirectory(archivePath))
        {
            return false;
        }
        return ListArchive(archivePath, std::move(passwordCallback)).ok;
    }
}
