# Windows development

Dandy for Windows is in development. The [Windows workflow](../.github/workflows/windows-components.yml) runs five standalone programs on both x64 and ARM64. An Apple Silicon Mac builds the x64 browser. A standard user on Windows Server 2025 has exercised both headless and desktop launches. The same standalone ZIP also passed a smoke test on emulated Windows 11 Enterprise x64. The first [MSIX package](WINDOWS_STORE.md) passed Microsoft Store certification and a private Windows 11 x64 install. The private Store also delivered the 1.0.0.0 → 1.0.1.0 update. See the [Windows privacy notice](WINDOWS_PRIVACY.md). Testing so far used VMs. There is no public Windows download.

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

## Prepare the Microsoft tools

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

To compile the native preferences and session tests, run `python3 scripts/windows/build_browser.py tests --sdk "$sdk"` after configure. These targets produce `organization_prefs_tests.exe` and `personal_session_unit_tests.exe`. Run them with their matching GN runtime dependencies in a disposable Windows account. Keep their test-only dependencies separate from the browser ZIP.

## Make a private test ZIP

After building the browser, use the same LLVM-MinGW toolchain as for the standalone checks.

```sh
python3 scripts/windows/package_preview.py --llvm-mingw "$LLVM_MINGW"
```

The script reads GN's runtime dependencies, rebuilds the five checks, verifies the ZIP and the machine type of every executable and DLL, then prints its SHA-256. It replaces the local `.build/windows/Dandy-Dev-x64.zip` only after verification. For a native ARM64 test machine, build with `--arch arm64` and pass the same option to the packager. Keep these unsigned developer builds private.

For a self-contained x64 build with fewer DLLs, a separate output directory and generated Chromium credits, use the same switch for all three steps. The resulting `.build/windows/Dandy-Preview-x64.zip` is also unsigned and private.

```sh
python3 scripts/windows/build_browser.py configure --standalone --sdk "$sdk"
python3 scripts/windows/build_browser.py browser --standalone --sdk "$sdk"
python3 scripts/windows/package_preview.py --standalone --llvm-mingw "$LLVM_MINGW"
```

## Exercise the ZIP

1. Transfer the ZIP to a disposable Windows account with standard user privileges. Compare `Get-FileHash .\Dandy-Dev-x64.zip` in PowerShell with the Mac's digest. Extract the entire ZIP to a new local NTFS folder owned by that account. For the standalone package, substitute its filename.
2. Disconnect the guest network for the test. Double-click `Smoke-Test.cmd` or run `Smoke-Test.cmd --no-pause` in Command Prompt. Keep Windows protections enabled. The runner checks the five executables and loads two local pages across separate headless launches of Dandy using one new profile. Logs and test data stay under the temporary directory printed at startup.
3. Confirm the final pass message. Double-click `Start-Dandy.cmd` for a visual check with a new temporary profile. Open the link on the first page and try typing on the second page. Never launch this preview against your usual profile.

### Regression checks

- Both launchers prepare read and execute access to the extracted `Dandy` runtime for Chromium’s two installation file capabilities. These entries come from [Chromium’s installer](https://chromium.googlesource.com/chromium/src/+/5889dad322d30e3302e2bdaed2c4ad7cdb46a4a6/chrome/installer/setup/configure_app_container_sandbox.cc). ZIP extraction alone omits them. Never apply permissions to a profile, disable the sandbox or elevate the launcher.
- Keep the window open for at least five minutes. Earlier component builds could fail a delayed sandbox check even after a successful smoke test. Confirm that the browser is responsive and there is no new crash report in the temporary profile.
- Try minimize, restore, maximize, fullscreen, Ctrl+L, Ctrl+T and Ctrl+J. Use Ctrl+N to create a mirror and verify that closing it leaves the original window open.
- Create a second Space, switch between both and close the last visible window. Confirm that the browser exits with no hidden Space keeping it alive. Relaunch with the same disposable user data directory and check that both Spaces can be opened. Check that the default HTTPS handler is unchanged.

### Repeat the desktop check

In a disposable English-language Windows desktop, extract a trusted preview and complete the smoke test. Close any other apps, keep the desktop unlocked and run the following command as a standard user from the repository root. Substitute the directory containing `demo.html`. Leave the keyboard and mouse alone until the check finishes.

```powershell
.\scripts\windows\test-desktop.ps1 -Preview C:\DandyQA
```

The script sends keyboard shortcuts to a new browser process, with a foreground process check before each sequence. It checks mirror creation and closure, creates a second Space, switches twice, closes the last window and repeats the switches after a restart. A clean run prints three PASS lines. On failure inspect the disposable guest before removing it. The script leaves the temporary profile in place and never force-closes a browser.

### Native windows

Regular Windows 11 windows use the system title bar, caption controls and resize borders. Windows handles snapping. Fullscreen removes the frame. On Windows 11 22H2 and later the title bar requests Mica. The OS chooses the material and can render a solid background. Private windows, standalone windows, popups and web apps retain Chromium's existing frame.

The packaged app uses its registered taskbar identity. **Ctrl+T → >tour** offers to open Windows Settings for the installed app. Only the user can choose **Set default**. Portable builds omit this option. See [the Windows regression guide](WINDOWS_REGRESSION.md) to test these paths.

### Results on Windows Server 2025 x64

Chromium 160.0.8195.44 passed six organization checks and 188 session tests on a component build. On a fresh VM, the standalone preview passed the five packaged checks, both local page loads, the desktop script and a six-minute open-window check. Its default profile used `Dandy Dev`. The temporary launcher left the regular profile directories alone and the default HTTPS handler stayed unchanged.

The Windows build enables the Chromium network sandbox by default, subject to the platform and policy checks in Chromium. Check the Network Service row in `chrome://sandbox` on a supported x64 machine. The interactive test showed a Network AppContainer without a launch override.

The server desktop exercised Split View across Space changes, a loopback page and form, a file download with a content check, the Downloads view, pinned tabs after restart, opening and closing Incognito, and native window controls. This leaves hardware rendering and notifications on client Windows to verify. One direct executable launch took more than 30 seconds to finish shutting down. Further runs exited normally in under a second. Repeat on a physical PC before relying on shutdown timing.

### Results on Windows 11 Enterprise x64

The native-frame build passed five offline programs and two headless launches on a fresh-profile rerun using the [MSIX regression kit](WINDOWS_REGRESSION.md). The first attempt stalled on a blank page for more than eight minutes and was stopped. The emulated guest logged a network-service restart and GPU and model backend errors. We could not establish a cause. A separate visible run showed the native Snap Layouts flyout when hovering over Maximize. The short restored window required scrolling in the welcome panel. At 800 × 600 maximized, Start fresh was fully visible and worked. Repeat on a cold Windows 11 device with hardware graphics before public distribution.

The emulated evaluation guest ran the same private ZIP on an 800 × 600 desktop. All five programs and both headless loads passed. In a fresh visible window, Start fresh dismissed the welcome panel, the sample link opened, text entry worked and Ctrl+L selected the full address. Ctrl+N opened another window in the same Space. Selecting the original tab there loaded a separate view with an empty field. Closing the second window left the first window’s draft intact. The draft is local to its page, so this check does not imply draft syncing or persistence across restarts.

After closing the last window, processes remained for over three minutes and exited on their own within five minutes. The guest recorded a normal exit. Use a physical PC to evaluate responsiveness. The emulator translates x64 code on an ARM host.

## Packaged Windows app

Use the [Store packaging and test guide](WINDOWS_STORE.md) for installer builds. The private ZIP and the installed app have different data paths. Windows redirected the installed app's local data to its package folder on the test VM. Updating in place preserved the profile. **Uninstalling deleted it.** Export anything you need before removing an installation.

### Private Store installation

Version 1.0.0.0 installed from the Microsoft Store on the emulated Windows 11 x64 guest. The Store and Start menu both launched Dandy. An HTTPS page pinned in one session reopened after a clean exit. The third launch showed Chromium’s taskbar promotion. Windows builds now skip the automatic default-browser, PDF and taskbar promotions. The tour still offers to open Windows default-app settings.

The same guest received the Store-signed 1.0.1.0 package in place. It retained an HTTPS pin, package family and both Windows defaults. The second Space in this test was created **after** the upgrade and survived subsequent launches. Across three launches we saw no Chromium promotion. The first shutdown took up to about five minutes to reach zero processes on emulated x64, with shorter waits on later runs. No forced exit was required. See the [native x64 recovery tests](WINDOWS_STORE.md#forward-recovery) for comparison.

Two earlier headless checks stalled under load. An idle rerun completed all eight probes. Keep tracking startup under load. The result doesn't establish a cause or predict physical hardware performance.

## Before offering a Windows download

- Launch only on a disposable Windows user account with synthetic data. Confirm component builds use `Dandy Dev`, standalone builds use `Dandy Browser` and the installed app uses package-local storage. Existing Chromium profiles and file associations must stay unchanged. Keep the sandbox and OS protections enabled.
- Verify the frame, tab switching, Ctrl shortcuts, split view, Space changes during modal dialogs, quick lookup, extension popups, and actual Chrome and Arc imports. Validate Windows Arc storage and sidebar formats against an export with no personal data.
- Verify URL handling, settings and site protection on Windows. The development build uses Chromium's normal external-link handling. The macOS assistant transport, Sparkle updater and macOS-only settings are excluded.
- Validate the production Store identity, permissions, signing and update recovery before distribution. Do not run the stock Chromium installer or register the preview as a default browser.
