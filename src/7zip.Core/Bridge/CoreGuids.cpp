// Single translation unit that instantiates the 7-Zip COM interface IIDs
// (IID_IInStream, IID_IProgress, IID_ICryptoGetTextPassword, ...) used by the
// statically linked core. The 7-Zip headers declare the GUIDs with
// DEFINE_GUID; including MyInitGuid.h in exactly one TU emits their storage.

#include "Common/MyInitGuid.h"

// Global module handle expected by 7-Zip's Windows/DLL.cpp (console defines this in its main TU).
HINSTANCE g_hInstance = nullptr;

#include "7zip/Archive/IArchive.h"
#include "7zip/ICoder.h"
#include "7zip/IProgress.h"
#include "7zip/IPassword.h"
#include "7zip/IStream.h"
#include "7zip/UI/Common/ArchiveExtractCallback.h"
#include "7zip/UI/Common/ArchiveOpenCallback.h"
#include "7zip/UI/Common/Extract.h"
#include "7zip/UI/Common/IFileExtractCallback.h"
#include "7zip/UI/Common/LoadCodecs.h"
#include "7zip/UI/Common/OpenArchive.h"