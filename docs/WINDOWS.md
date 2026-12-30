# Windows development

Dandy for Windows is in development. The [Windows workflow](../.github/workflows/windows-components.yml) runs five standalone programs on both x64 and ARM64. The full browser still needs a Microsoft toolchain build and an interactive Windows test. There is no Windows installer.

## What runs on Windows today

A push to the public `codex/windows-bringup` branch runs the checks on standard GitHub-hosted Windows runners. The workflow uses read-only repository access. Neither a user profile nor a private SDK archive is needed. On a developer PC with Visual Studio, use `scripts\windows\build-native.cmd x64` or `scripts\windows\build-native.cmd arm64` for the native host architecture.

The tests exercise profile names, saved tabs and folders, drag rules, undo, the local phishing list, synthetic Chrome and Arc directories, and a hidden Win32 window with a disabled owner. CI also verifies that profile discovery rejects a real NTFS junction. No test opens a personal browser or reads accounts.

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

The Mac test checks the target architectures and imported DLLs. CI builds its own executables with MSVC. To exercise the cross-compiled binaries, run them on Windows separately.

## Build Chromium next

Follow Chromium's [Windows requirements](https://chromium.googlesource.com/chromium/src/+/5889dad322d30e3302e2bdaed2c4ad7cdb46a4a6/docs/windows_build_instructions.md) and [cross-build instructions](https://chromium.googlesource.com/chromium/src/+/5889dad322d30e3302e2bdaed2c4ad7cdb46a4a6/docs/win_cross.md). Recheck tool versions when changing the Chromium pin.

1. For the 160.0.8195.44 pin, use Visual Studio 2026 with Desktop development with C++, x64 MFC/ATL, Windows 11 SDK 10.0.28000.2270 and SDK Debugging Tools 10.0.26100.3323 or newer. Check the [Community edition terms](https://visualstudio.microsoft.com/vs/community/) for your use. Include the ARM64 tools and MFC if targeting both architectures.
2. Use the pinned depot_tools on Windows to package the SDK for private local use. From an empty working directory run `python path/to/depot_tools/win_toolchain/package_from_installed.py 2026 -w 10.0.28000.0 --noarm` for x64 only. Omit `--noarm` when ARM64 tools are installed. The SDK directory version differs from its package version. Keep the generated archive out of source control and release files.
3. Copy the original ZIP privately to a folder outside the repo on your Mac. Keep the ten-character name. Never add this package to a branch, a public workflow, or a browser download.

## Build on an Apple Silicon Mac

Run these commands from the repository root, substituting your package path. The doctor checks the archive index and the Mac tools before any large download. Only use a package from a trusted installation. The index check cannot establish its origin.

```sh
sdk="$HOME/PrivateSDK/0123456789.zip"
python3 scripts/windows/build_browser.py doctor --sdk "$sdk"
python3 scripts/windows/build_browser.py fetch
python3 scripts/windows/build_browser.py configure --sdk "$sdk"
python3 scripts/windows/build_browser.py components --sdk "$sdk"
python3 scripts/windows/build_browser.py browser --sdk "$sdk"
```

The default is x64. For ARM64, repeat the steps after fetch with `--arch arm64` and a package containing ARM64 support. Fetch uses the lock file, a dedicated `.build/windows/chromium` workspace and no build hooks. Configure applies the shared series followed by `patches/windows/`, installs the owned sources, runs hooks and generates a separate local output for each architecture. Allow space for another Chromium checkout and its build products. A changed SDK requires a fresh configure. Remote execution is off.

## Before offering a Windows download

- Launch only on a disposable Windows user account with synthetic data. Confirm that the default profile root is under `Dandy Dev`, and existing Chromium profiles and file associations are unchanged. Keep the sandbox and OS protections enabled.
- Verify the frame, tab switching, Ctrl shortcuts, split view, Space changes during modal dialogs, quick lookup, extension popups, and actual Chrome and Arc imports. Validate Windows Arc storage and sidebar formats against an export with no personal data.
- Verify URL handling, settings and site protection on Windows. The development build uses Chromium's normal external-link handling. The macOS assistant transport, Sparkle updater and macOS-only settings are excluded.
- Finish Windows-specific install and service identities, permission handling, signing and update recovery before distribution. Do not run the stock Chromium installer or register the preview as a default browser.
