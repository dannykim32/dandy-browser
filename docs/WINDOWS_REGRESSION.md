# Windows regression run

Use disposable x64 guests. The first check runs on Windows 11 without admin access, a compiler, a Store account or an internet connection. The second check exercises package servicing under a separate lab identity on an interactive Windows desktop. Neither one tests Microsoft Store delivery.

## Check the browser bytes on both VMs

Use the reviewed [Store layout](WINDOWS_STORE.md), the returned unsigned MSIX and the preview ZIP that supplied the layout. Supply independently recorded digests from packaging and the build. Choose a new output directory.

```sh
python3 scripts/windows/regression_kit.py "$MSIX" "$LAYOUT" "$PREVIEW_ZIP" "$OUTPUT" \
  --store-identity "$IDENTITY_FILE" --version 1.0.0.0 \
  --sha256 "$PACKAGE_SHA256" --preview-sha256 "$PREVIEW_SHA256"
```

Transfer the entire output over a trusted channel. The launcher checks the archive against its embedded digest. Keep the kit private. Use a new, offline VM snapshot with a writable NTFS user profile and no other browsers running. From cmd.exe in the kit directory, run

```bat
run.cmd --no-pause
```

Require exit code zero and the final VERIFIED line with the first 12 characters of the reviewed package digest. Each launch uses a fresh folder under %LOCALAPPDATA% and a separate profile under %TEMP%. The five native programs cover profile paths, Windows desktop integration, organization, undo and the phishing list. The browser opens an offline form, selects a text range, writes a test marker, exits and reads the marker in a second process. The runner records result.json, rendered HTML and stderr in the printed results directory. A digest or extraction failure can stop it before the results directory exists. Use a VM timeout and keep Windows protections on.

## Check packaged installation and update

Start with a clean disposable VM. Finish Windows first-sign-in dialogs, including the diagnostic data choice, before starting desktop automation. A system prompt can cover a responsive Dandy window and cause a foreground title timeout. Check the foreground window before diagnosing a startup hang.

Use the outgoing browser payload for lab1 and the candidate for lab2. Using the same payload twice only exercises packaging. Prepare two signed lab fixtures with name Dandy.BrowserLab, publisher CN=Dandy Browser Disposable QA, versions 1.0.1.0 and 1.0.2.0, named lab1.msix and lab2.msix. Use [lab layouts](WINDOWS_STORE.md#prepare-the-package) without a Store identity. Only trust disposable signing material inside that test VM. Never import a QA certificate on a tester's personal PC. Keep the VM offline for browser tests.

Use an unlocked English Windows desktop. Make sure the clipboard is empty, leave the keyboard alone and run from non-elevated PowerShell. Put both packages in the fixture folder.

```powershell
$fixtures = 'C:\DandyQA'
Copy-Item .\scripts\windows\preview\* -Destination $fixtures
.\scripts\windows\test-desktop.ps1 -LabFixtures $fixtures -DisposableVM
```

The desktop test installs the first package, opens and pins the demo, resizes the window twice, maximizes and restores it, checks the tour offer, exercises a second window, creates a Space, switches between both Spaces and closes the app. It upgrades, checks persisted state, relaunches, checks both Spaces again and removes the lab installation. On the first two installed launches after the upgrade, it checks for an unwanted “Pin Chromium” or default-browser prompt. Run on an English desktop so it can verify that the toolbar is accessible. It uses the clipboard for a file URI and the local tour text. If the wrong process owns the front window, the runner stops sending keys. Investigate a failure in place, then restart from a clean snapshot.

For a phased run with screenshots or firewall setup between steps, use the following sequence instead. The script rejects other identities, a preexisting lab installation, a different fixture directory, unexpected package state and HTTP or HTTPS default changes.

```powershell
$test = '.\scripts\windows\test-msix.ps1'
$fixtures = 'C:\DandyQA'
& $test -Phase Install -Fixtures $fixtures -DisposableVM
# Launch from Start, pin the local demo, create Studio, switch back and exit.
& $test -Phase Upgrade -Fixtures $fixtures -DisposableVM
& $test -Phase Check -Fixtures $fixtures -DisposableVM
# Relaunch. Check the pin and both Spaces, then exit.
& $test -Phase Check -Fixtures $fixtures -DisposableVM
& $test -Phase Remove -Fixtures $fixtures -DisposableVM
```

Upgrade checks in-place replacement and requires Windows to reject the older package with 0x80073D06. Remove uninstalls the lab app and can delete its data. Destroy the disposable environment after collecting the logs. A Windows Server pass does not establish Windows 11 Store activation, Store updates or hardware acceleration.

See also [the desktop shortcut checks](../scripts/windows/test-desktop.ps1) and [physical hardware checks](../scripts/windows/physical-check.html).

## Check the Windows 11 frame

On an unlocked Windows 11 desktop, restore a regular Dandy window. Drag it by the title, resize it from the bottom corner, then hover over Maximize with Snap layouts enabled. Snap it beside another app and drag the divider. Confirm that only one row of window controls appears, the first row of sidebar controls works, and F11 hides the title bar and restores the previous bounds on exit. Repeat with the sidebar collapsed. Check the taskbar icon after launching a second Space.

On Windows 11 22H2 and later, Dandy requests the [Mica system backdrop](https://learn.microsoft.com/en-us/windows/apps/develop/ui/system-backdrops) for regular window frames. Check light and dark mode, high contrast and disabled transparency on hardware. Windows may supply a solid surface on a VM or remote display. Page content stays opaque. Check snap and restore at 100% and 150% scaling, including across monitors.

In an installed test package, open **Ctrl+T → >tour → Make Dandy my default**. Approve opening Settings once. Verify that Windows opens Default apps for the lab package. Close Settings without choosing Set default and verify that HTTP and HTTPS still open as before. The portable ZIP has no registration and omits the link.
