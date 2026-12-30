# Windows development

The first Windows targets are offline tests of Dandy's C++ components. There is no Windows browser installer yet. Keep the Mac release checkout and the Windows development outputs separate.

## Check a PC

On Windows, double-click [check-pc.cmd](../scripts/windows/check-pc.cmd). It prints OS and processor architecture, logical processors, usable RAM, system drive space and two toolchain indicators. It runs locally without elevation. No compiler is needed to run the tests. Detection of the SDK header alone does not verify the SDK patch level or Debugging Tools.

Prefer a supported Windows 11 x64 PC for the Microsoft tools. A smaller computer can run the tests while the Mac compiles. A native ARM64 PC is useful for the second target. Check the hardware architecture before choosing a binary.

## Build the standalone checks

Get a host build of [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw/releases) with UCRT. Verify its archive against the release digest. From the Dandy repository on the Mac, run

```sh
export LLVM_MINGW=/path/to/extracted/llvm-mingw
python3 scripts/windows/build_checks.py --llvm-mingw "$LLVM_MINGW" --arch x64
python3 scripts/windows/build_checks.py --llvm-mingw "$LLVM_MINGW" --arch arm64
cp scripts/windows/run-checks.cmd .build/windows/
python3 -m unittest discover -s tests -p test_windows_port.py -v
```

Copy the two architecture folders and the runner together to Windows and open `run-checks.cmd`. Use `--no-pause` for automated runs. Keep platform protections enabled if Windows blocks an unsigned developer executable.

The checks cover profile directory validation, saved tabs and folders, drag and drop rules, undo and phishing list handling. They use synthetic data. The Mac-side test verifies the target machine and imported DLLs. Only execution on Windows exercises the Windows binaries.

## Build Chromium next

Follow Chromium's [Windows requirements](https://chromium.googlesource.com/chromium/src/+/5889dad322d30e3302e2bdaed2c4ad7cdb46a4a6/docs/windows_build_instructions.md) and [cross-build instructions](https://chromium.googlesource.com/chromium/src/+/5889dad322d30e3302e2bdaed2c4ad7cdb46a4a6/docs/win_cross.md). Recheck tool versions when changing the Chromium pin.

1. For the 160.0.8195.44 pin, use Visual Studio 2026 with Desktop development with C++, x64 MFC/ATL, Windows 11 SDK 10.0.28000.2270 and SDK Debugging Tools 10.0.26100.3323 or newer. Check the [Community edition terms](https://visualstudio.microsoft.com/vs/community/) for your use. Include the ARM64 tools and MFC if targeting both architectures.
2. Use the pinned depot_tools on Windows to package the SDK for private local use. From an empty working directory run `python path/to/depot_tools/win_toolchain/package_from_installed.py 2026 -w 10.0.28000.0 --noarm` for x64 only. Omit `--noarm` when ARM64 tools are installed. The SDK directory version differs from its package version. Keep the generated archive out of source control and release files.
3. In a separate pinned Chromium checkout on the Mac, set `target_os = ['win']` in `.gclient`. Set `DEPOT_TOOLS_WIN_TOOLCHAIN_BASE_URL` to the directory containing the ZIP, and `GYP_MSVS_HASH_3bfcb536c8` to its ten-character basename without the extension. Sync using the pinned revision. Use a new GN output with `target_os="win" target_cpu="x64" is_debug=false is_component_build=true use_remoteexec=false`. Start with stock Chromium, then the Dandy organization target and the browser shell.
4. Before a browser release, port the AppKit window handoff, external links, import and updater. Verify browser identity, separate profile storage, extension popups, keyboard routing, assistant permissions and signed updates on native hardware. Keep the macOS release workflow separate.
