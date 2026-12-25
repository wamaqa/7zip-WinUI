# Third-Party Notices and Attributions

This project (7-Zip WinUI) is a Windows GUI implementation built with WinUI 3 that statically links parts of
7-Zip as a read-only git submodule (`Contrib/7zip`, commit `d3296e3`, version 26.06).

## 7-Zip

- Copyright (C) 1999-2026 Igor Pavlov.
- 7-Zip is free software. Most source files are licensed under the **GNU Lesser
  General Public License (LGPL)**, version 2.1 or later.
- RAR decompression code (`CPP/7zip/Compress/Rar*`) is under the GNU LGPL with the
  **unRAR license restriction**.
- `CPP/7zip/Compress/LzfseDecoder.cpp`, `C/ZstdDec.c` are under the BSD 3-clause license.
- `C/Xxh64.c` is under the BSD 2-clause license.
- Some files are public domain as stated in their source headers.

Full license texts are included in [`docs/licenses/`](docs/licenses/):

- `7-Zip-License.txt` (from `Contrib/7zip/DOC/License.txt`)
- `7-Zip-unRAR-License.txt` (from `Contrib/7zip/DOC/unRarLicense.txt`)
- `LGPL-2.1.txt` (from `Contrib/7zip/DOC/copying.txt`)

Because `7zip.Core` embeds 7-Zip source code statically, redistribute this
application only in compliance with the GNU LGPL and, where applicable, the unRAR
license restriction. The `Contrib/7zip` source tree is available at
<https://github.com/wamaqa/7zip> and from the 7-Zip project at <https://www.7-zip.org/>.

## Windows App SDK / WinUI 3 / C++/WinRT

This application uses Windows App SDK 2.7.2 (including WinUI 3 and
C++/WinRT), distributed under the MIT License. See the license files in the
corresponding NuGet packages (`Microsoft.WindowsAppSDK`, `Microsoft.Windows.CppWinRT`).

## Windows SDK headers and libraries

Used for compilation and linking under the terms of the Windows SDK license.
