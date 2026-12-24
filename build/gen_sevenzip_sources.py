#!/usr/bin/env python3
"""Generate src/7zip.Core/SevenZipSources.props from the 7-Zip submodule makefiles.

The 7-Zip submodule (Contrib/7zip) is treated as read-only third-party source.
Its nmake makefiles are parsed to obtain the object lists for the static archive
formats/codecs (Format7zF/Arc.mak) and the shared UI logic (UI/Common), and then
mapped onto CPP/... and C/... source paths.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
SEVEN_ZIP = REPO_ROOT / "Contrib" / "7zip"

GROUP_DIRS = {
    "COMMON_OBJS": "CPP/Common",
    "WIN_OBJS": "CPP/Windows",
    "WIN_CTRL_OBJS": "CPP/Windows/Control",
    "7ZIP_COMMON_OBJS": "CPP/7zip/Common",
    "AR_OBJS": "CPP/7zip/Archive",
    "AR_COMMON_OBJS": "CPP/7zip/Archive/Common",
    "7Z_OBJS": "CPP/7zip/Archive/7z",
    "CAB_OBJS": "CPP/7zip/Archive/Cab",
    "CHM_OBJS": "CPP/7zip/Archive/Chm",
    "COM_OBJS": "CPP/7zip/Archive/Com",
    "ISO_OBJS": "CPP/7zip/Archive/Iso",
    "NSIS_OBJS": "CPP/7zip/Archive/Nsis",
    "RAR_OBJS": "CPP/7zip/Archive/Rar",
    "TAR_OBJS": "CPP/7zip/Archive/Tar",
    "UDF_OBJS": "CPP/7zip/Archive/Udf",
    "WIM_OBJS": "CPP/7zip/Archive/Wim",
    "ZIP_OBJS": "CPP/7zip/Archive/Zip",
    "COMPRESS_OBJS": "CPP/7zip/Compress",
    "CRYPTO_OBJS": "CPP/7zip/Crypto",
    "UI_COMMON_OBJS": "CPP/7zip/UI/Common",
    "AGENT_OBJS": "CPP/7zip/UI/Agent",
    "CONSOLE_OBJS": "CPP/7zip/UI/Console",
    "EXPLORER_OBJS": "CPP/7zip/UI/Explorer",
    "FM_OBJS": "CPP/7zip/UI/FileManager",
    "GUI_OBJS": "CPP/7zip/UI/GUI",
    "C_OBJS": "C",
}

# Groups compiled into 7zip.Core (Bridge + static 7-Zip core).
INCLUDED_GROUPS = {
    "COMMON_OBJS", "WIN_OBJS", "7ZIP_COMMON_OBJS",
    "AR_OBJS", "AR_COMMON_OBJS", "7Z_OBJS", "CAB_OBJS", "CHM_OBJS",
    "COM_OBJS", "ISO_OBJS", "NSIS_OBJS", "RAR_OBJS", "TAR_OBJS",
    "UDF_OBJS", "WIM_OBJS", "ZIP_OBJS", "COMPRESS_OBJS", "CRYPTO_OBJS",
    "UI_COMMON_OBJS", "C_OBJS",
}

# Additional files that FM's bundle makefile adds to the shared groups.
FM_EXTRA_OBJECTS = {
    "COMMON_OBJS": ["CommandLineParser", "Lang", "ListFileUtils", "Random"],
    "WIN_OBJS": [
        "Clipboard", "CommonDialog", "DLL", "ErrorMsg", "FileLink",
        "MemoryGlobal", "MemoryLock", "Menu", "ProcessUtils", "Registry",
        "ResourceString", "SystemInfo", "Shell", "Window",
    ],
    "7ZIP_COMMON_OBJS": ["FilePathAutoRename", "FileStreams", "MultiOutStream"],
}


def strip_comments(text: str) -> str:
    return "\n".join(line for line in text.splitlines() if not line.lstrip().startswith("#"))


def parse_mak(path: Path, variables: dict[str, list[str]], visited: set[Path]) -> None:
    if path in visited:
        return
    visited.add(path)
    text = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
    # Join backslash-continued lines.
    text = re.sub(r"\\\r?\n", " ", text)
    for line in text.splitlines():
        m = re.match(r"\s*!include\s+\"?([^\"]+)\"?\s*$", line)
        if m:
            inc = (path.parent / m.group(1)).resolve()
            if inc.exists():
                parse_mak(inc, variables, visited)
            continue
        m = re.match(r"\s*([A-Za-z0-9_]+)\s*=\s*(.*)$", line)
        if not m:
            continue
        name, rhs = m.group(1), m.group(2)
        if name not in GROUP_DIRS:
            continue
        objs = re.findall(r"\$O[\\/]([A-Za-z0-9_]+)\.obj", rhs)
        # Assignments with continuation are accumulated; simple overwrite matches nmake enough here.
        variables.setdefault(name, []).extend(objs)


def resolve_source(group: str, name: str) -> Path | None:
    base = GROUP_DIRS[group]
    for ext in (".cpp", ".c"):
        p = SEVEN_ZIP / base / f"{name}{ext}"
        if p.exists():
            return p
    return None


def main() -> int:
    variables: dict[str, list[str]] = {}
    visited: set[Path] = set()
    parse_mak(SEVEN_ZIP / "CPP/7zip/Bundles/Format7zF/Arc.mak", variables, visited)
    parse_mak(SEVEN_ZIP / "CPP/7zip/UI/FileManager/FM.mak", variables, visited)
    parse_mak(SEVEN_ZIP / "CPP/7zip/Bundles/Fm/makefile", variables, visited)
    # C fallbacks for the x64 assembler (MASM) objects listed under ASM_OBJS.
    # We avoid MASM objects by compiling the portable C implementations instead.
    variables.setdefault("C_OBJS", []).extend([
        "7zCrcOpt", "XzCrc64Opt", "LzFindOpt", "Sort",
        "Sha1Opt", "Sha256Opt", "AesOpt",
    ])
    for group, names in FM_EXTRA_OBJECTS.items():
        variables.setdefault(group, []).extend(names)

    sources: list[tuple[str, Path]] = []
    seen: set[Path] = set()
    missing: list[str] = []
    for group, names in variables.items():
        if group not in INCLUDED_GROUPS:
            continue
        for name in names:
            src = resolve_source(group, name)
            if src is None:
                missing.append(f"{group}/{name}")
                continue
            if src in seen:
                continue
            seen.add(src)
            sources.append((group, src))

    sources.sort(key=lambda item: str(item[1]).lower())

    # Registration translation units (REGISTER_ARC / REGISTER_CODEC) rely on
    # static initializers. Static libraries drop unreferenced object files, so
    # these are compiled instead into a single generated TU that pulls them in,
    # each inside its own namespace (see SevenZipRegistrations.cpp).
    registration_sources: list[Path] = []
    compile_sources: list[tuple[str, Path]] = []
    for group, src in sources:
        text = src.read_text(encoding="utf-8", errors="replace")
        has_inline_registration = bool(re.search(r"\bREGISTER_(?:(?:ARC|CODEC|FILTER)_|HASHER\b)", text))
        if src.name.endswith("Register.cpp") or has_inline_registration:
            registration_sources.append(src)
        else:
            compile_sources.append((group, src))
    sources = compile_sources

    lines = [
        '<?xml version="1.0" encoding="utf-8"?>',
        '<Project xmlns="http://schemas.microsoft.com/developer/msbuild/2003">',
        '  <!-- AUTO-GENERATED by build/gen_sevenzip_sources.py from Contrib/7zip makefiles. Do not edit by hand. -->',
        '  <ItemDefinitionGroup>',
        '    <ClCompile>',
        '      <AdditionalIncludeDirectories>$(SevenZipRoot);$(SevenZipRoot)CPP;$(SevenZipRoot)C;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>',
        '    </ClCompile>',
        '  </ItemDefinitionGroup>',
        '  <ItemGroup>',
    ]
    for group, src in sources:
        rel = src.relative_to(SEVEN_ZIP).as_posix()
        lines.append(f'    <ClCompile Include="$(SevenZipRoot){rel.replace("/", chr(92))}">')
        lines.append(f'      <SevenZipGroup>{group}</SevenZipGroup>')
        lines.append('      <PrecompiledHeader>NotUsing</PrecompiledHeader>')
        lines.append('    </ClCompile>')
    lines.append('  </ItemGroup>')
    lines.append('</Project>')

    out = REPO_ROOT / "src" / "7zip.Core" / "SevenZipSources.props"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Wrote {out} with {len(sources)} source files")
    write_registrations(registration_sources)
    if missing:
        print("Missing sources: " + ", ".join(sorted(missing)), file=sys.stderr)
    return 0


def write_registrations(registration_sources: list[Path]) -> None:
    """Generate src/7zip.Core/Generated/SevenZipRegistrations.cpp.

    Static-library linking removes object files that nobody references by symbol,
    which includes every *_Register.cpp object that only registers handlers in
    static initializers. This TU includes them all: their headers are pre-included
    at global scope (so include guards keep class definitions in the real
    namespaces), then each Register.cpp is included inside a unique namespace so
    its file-local registration objects do not collide.
    """
    global_headers: list[str] = []
    seen_headers: set[str] = set()
    blocks: list[str] = []
    for index, src in enumerate(registration_sources):
        rel = src.relative_to(SEVEN_ZIP)
        include_path = rel.as_posix()
        # Pre-include every header the register file includes (relative to its own dir).
        text = src.read_text(encoding="utf-8", errors="replace")
        for m in re.finditer(r'^\s*#include\s+"([^"]+)"', text, flags=re.M):
            inc_rel = (rel.parent / m.group(1))
            # Normalise ".." segments.
            parts: list[str] = []
            for part in inc_rel.as_posix().split("/"):
                if part == "..":
                    if parts:
                        parts.pop()
                elif part not in (".", ""):
                    parts.append(part)
            path = "/".join(parts)
            if path not in seen_headers and (SEVEN_ZIP / path).exists():
                seen_headers.add(path)
                global_headers.append(path)
        # Each register file opens its own real namespace (NArchive::NZip,
        # NCompress::NDeflate, NCrypto, ...), so its file-local static
        # registration objects never collide with other register files once
        # their headers are pre-included globally above.
        rename_names = [
            "g_ArcInfo", "CRegisterArc", "CRegisterArcDecSig", "g_RegisterArc",
            "CreateArc", "CreateArcOut", "CreateDec", "CreateEnc",
            "CreateCodec", "CreateCodecOut", "g_CodecsInfo", "g_RegisterCodecs",
            "CreateHasherSpec", "g_HasherInfo", "g_RegisterHasher",
        ]
        # File-scope static helper functions named like Get16/Get32/... appear in
        # several handlers at global scope; give them per-unit names so including
        # multiple handler sources in this TU does not clash.
        rename_names += re.findall(r'^static\s+[A-Za-z_][\w:]*\s+(Get\w+)\s*\(', text, flags=re.M)
        define_lines = "\n".join(
            f"#define {name} {name}_R{index}" for name in rename_names
        )
        # Also clean up any object-like/function-like macros the included .cpp
        # defines (several handlers define Get16/Get32 helpers without #undef).
        local_macros = sorted(set(re.findall(r'^\s*#\s*define\s+([A-Za-z_]\w*)', text, flags=re.M)))
        local_macros = [m for m in local_macros if m not in rename_names]
        undef_names = rename_names + local_macros
        undef_lines = "\n".join(f"#undef {name}" for name in undef_names)
        blocks.append(
            f"{define_lines}\n"
            f'#include "{include_path}"\n'
            f"{undef_lines}\n"
        )
    lines = [
        "// AUTO-GENERATED by build/gen_sevenzip_sources.py. Do not edit by hand.",
        "// Pulls in the 7-Zip archive/codec registration units so their static",
        "// initializers run even when linked from a static library.",
        "",
    ]
    lines += [f'#include "{h}"' for h in global_headers]
    lines.append("")
    lines += blocks
    lines.append("// Anchor referenced by CoreCodecs.cpp so the linker keeps this object file.")
    lines.append('extern "C" void SevenZipCore_LinkRegistrations() {}')
    out = REPO_ROOT / "src" / "7zip.Core" / "Generated" / "SevenZipRegistrations.cpp"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(lines), encoding="utf-8")
    print(f"Wrote {out} with {len(registration_sources)} registration units")


if __name__ == "__main__":
    raise SystemExit(main())