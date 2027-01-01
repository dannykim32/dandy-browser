# Windows Store packaging and release checks

Dandy for Windows is a private x64 test build. The public Mac release, its Sparkle feed and its signing keys are separate. Never offer the lab package or its temporary certificate as a download.

## Distribution choice

Use a packaged Win32 app (MSIX) for the first Windows Store submission. The [Microsoft Store signs the submitted package](https://learn.microsoft.com/windows/msix/package/sign-msix-package-guide) and manages delivery. The normal in-place upgrade is important. Uninstalling this package removed the test profile in the lab. Tell testers to update in place and to export anything they need before uninstalling.

The manifest declares full trust because the existing desktop executable needs a normal user process, including Chromium's subprocesses, local user data, profile imports and file dialogs. It does not request elevation or install a service. HTTP, HTTPS, HTML and HTM are user-selectable associations. Chromium receives the shell value as one argument. Do not set a default for the user.

## Owner setup

Use [individual developer registration](https://learn.microsoft.com/windows/apps/publish/whats-new-individual-developer) if eligible. Complete verification on Microsoft's site. Reserve a product name in Partner Center and select the packaged MSIX path. Copy the public fields from [Product identity](https://learn.microsoft.com/windows/apps/publish/view-app-identity-details) into a local file outside source control. Use the exact reserved display name.

```json
{
  "Name": "the assigned Package/Identity/Name",
  "Publisher": "CN=the assigned Package/Identity/Publisher value",
  "PublisherDisplayName": "the assigned Package/Properties/PublisherDisplayName",
  "DisplayName": "Dandy Browser"
}
```

The Publisher string already includes CN=. Copy it once. The account owner keeps passwords, identity documents and recovery codes. Choose a private audience for initial qualification. Review the [Store policies](https://learn.microsoft.com/windows/uwp/publish/store-policies) on web browsers, signing, app updates, permissions and privacy before submission.

## Prepare the package

1. Follow [Windows development](WINDOWS.md) to cross-build the standalone ZIP. Record the reviewed Git revision and SHA-256. Use the SHA-256 from the build record, independent of the transferred archive.
2. Run the release watch against Windows. Exit 1 means the check could not run. Exit 2 requires review of the pin and the Windows rollout. Verify security advisories separately. Do not downgrade an engine to clear a version warning.
3. Stage on the Mac from the pinned tree. Use a new folder for each layout. A lab build omits `--store-identity`. The Store version must increase with each submission and the fourth number must be zero.

```sh
python3 scripts/check_upstream_release.py --windows-x64 --include-staged
python3 scripts/windows/stage_msix.py .build/windows/Dandy-Preview-x64.zip .build/windows/Layout \
  --sha256 "$REVIEWED_SHA256" --version 1.0.1.0 --store-identity "$IDENTITY_FILE"
```

4. Transfer the reviewed layout to a private Windows build machine. Keep it in a fresh directory. Include licenses and assets. Keep private SDK files, test launchers, profiles and debugging tools out of the payload. In PowerShell, supply the full path of the SDK's x64 MakeAppx.exe and an unused output path.

```powershell
.\scripts\windows\pack-msix.ps1 -Layout C:\Build\Layout -MakeAppx $sdkTool -Output C:\Build\Dandy.msix
```

5. The packer checks the SDK signature and compares each payload entry with the layout by SHA-256 before writing the final file. Check the transfer against the original layout separately. Record the output digest and inspect the identity. This command produces an unsigned package. A lab signature is for a disposable VM only. Never install a lab certificate on a tester's PC. For a public candidate use the Store identity and submit through Partner Center only after owner approval. Do not attach the unsigned MSIX to a GitHub release.

6. Copy the unsigned MSIX back to the staging machine. Verify it against the **original** local layout and the same identity file. Use the SHA-256 printed by the SDK packaging script on Windows.

```sh
python3 scripts/windows/verify_msix.py Dandy.msix .build/windows/Layout \
  --sha256 "$PACKAGED_SHA256" --version 1.0.1.0 --store-identity "$IDENTITY_FILE"
```

The comparison covers every file and the exact intended manifest before submission. A Store-signed download has different metadata. Test that download separately.

## Standard user acceptance

- On a fresh supported Windows 11 x64 machine, install from the private Store audience. Leave Windows protections on. A block or publisher mismatch is a stop condition. No developer tools, Azure account or admin access should be needed to run Dandy.
- Keep the current browser as default. Check Start, taskbar identity, resize, high DPI, keyboard navigation and web link handling. Open [the offline checklist](../scripts/windows/physical-check.html) with Ctrl+O. Use sample text only. The copy button returns only five outcomes.
- With disposable data, try Chrome and Arc imports, an extension toolbar popup, profile isolation and a download. Review protection settings against the actual Windows build. Confirm no Mac-only assistant or updater claims.
- Create a second Space and pin a page. Install a newer version over the first. Verify both Spaces, the pin, settings and default handler. Check launches after a restart. Confirm that an older package cannot replace the new one through a normal install. Rehearse a forward recovery with a higher-version build containing a known-good fix. A rejected downgrade alone does not prove recovery.
- Uninstall only in a disposable account. Check user data removal, registrations and the prior browser. Install again and check for a clean profile.

## Submission notes

Explain the full-trust capability and optional import flow to reviewers. Supply the privacy policy, release-specific limitations, support contact, screenshots captured from the Windows build, and test instructions that need no personal sign-in. Verify the actual distribution rights for the final binaries, the license bundle, package name, public publisher label and Store certification report. Keep the Windows listing private until all gates pass.

## Draft for private Store reviewers

Dandy is a desktop web browser for Windows 11 x64. It uses the full-trust capability to launch its Win32 browser process and Chromium subprocesses, open local files that the user chooses and read local browser profiles during optional imports. Installation requires no browser account. Users can leave their default browser unchanged.

1. Open Dandy from Start. Choose **Start fresh** and skip imports.
2. Press **Ctrl+T** to open a page. Press **Ctrl+D** to pin it. Create a Space using **+** in the sidebar and return to the first Space.
3. Press **Ctrl+N**. Pick different tabs in each window. Close the second window and reopen the app. Check that the pin is still available.
4. To inspect migration without copying data, use **Ctrl+T**, type `>import` and select the import command. Choose a browser with a disposable profile. Review the proposed import and press **Esc**. Leave all personal profiles untouched.

### Before submitting this text

Confirm the first-run labels, test the shortcuts with a Store-delivered build and use only verified Windows screenshots. Confirm the standalone Windows label and the Dandy Browser profile path. Component builds retain their separate Dandy Dev identity. Keep the profile path stable after that build. Review the Windows data flows separately from the Mac feature list, including any network requests, limits of protection and the effect of uninstalling.

## Lab evidence on December 31, 2026

On a disposable Windows Server 2025 x64 desktop a standard user installed 1.0.1.0, pinned a page, created a second Space and updated to 1.0.2.0 with the same browser payload. Both the pin and Space persisted. The HTTPS default remained Edge. Targeted Windows activation preserved a loopback HTTP query and opened a local HTML path containing spaces. The network service showed its sandbox. Uninstall removed the package's local profile, and reinstall started fresh.

With test profiles, Chrome and Arc imports left the seven synthetic source files unchanged. A 1024 × 768 display exposed clipped import dialogs. We switched to Chromium's browser-modal host and rebuilt. An in-place update to 1.0.3.0 preserved the imported Chrome pin and both Arc Spaces. All three import dialogs fit inside the work area. Windows blocked both downgrade attempts.

These are lab versions with disposable signing. That run used files extracted from the verified Store layout. The [private Store install](WINDOWS.md#private-store-installation) was a separate Windows 11 test. Keep the first Store installation intact for the update check.

The frame build passed both desktop runs on the server. The lab upgrade retained the pin and both Spaces and left HTTP and HTTPS unchanged. The packaged taskbar ID matched the registration. Dragging the title and bottom corner, maximizing, restoring, snapping left with Win+Left and entering and exiting fullscreen all worked. DWM reported the requested main-window material. The server rendered a solid title bar.

[Repeatable VM checks](WINDOWS_REGRESSION.md) cover browser restarts and lab package servicing.

## Private Windows update 1.0.1.0

The Store submission targets x64. Compared with the 1.0.0.0 layout, only the version in the manifest and the browser DLL changed. The Windows build skips automatic Chromium taskbar, default-browser and PDF promotions. Dandy's tour still offers default-browser setup.

The disposable Windows Server 2025 x64 test used the outgoing and incoming browser files with a separate lab identity and lab version numbers. Five native checks, first launch and restart passed. The desktop run covered installation, resize, maximize, restore, the optional tour offer, two windows, a second Space, upgrade, rejection of a downgrade, a saved pin and clean exits. The HTTP and HTTPS defaults stayed unchanged. On both launches after the update, the accessibility checks and a visual review showed no Chromium promotion.

On Windows 11 Enterprise x64 in a VM, the Microsoft Store updated the installed private 1.0.0.0 package to 1.0.1.0. Repeat this test for 1.0.2.0. A package signed for a lab can exercise the browser and migration logic but cannot test Store delivery or entitlement.

## Public release checklist

- Confirm a current [engine review](ENGINE_MAINTENANCE.md). Compare the reviewed binaries with the Store upload and record its SHA-256.
- Keep manual publishing and the private audience for the candidate. Preserve the existing installation. Confirm the update, package family, first and repeated launches, pins, sign-ins using test data, both Spaces, and unchanged Windows defaults.
- Have the owner approve expanding the audience. Microsoft documents the [one-way change to public visibility](https://learn.microsoft.com/en-us/windows/apps/publish/publish-your-app/msix/visibility-options). A public direct-link listing is accessible to anyone eligible with the link.
- Before announcing, test the public listing with a separate, uninvited account in a supported market. Confirm Get, install, cold launch and relaunch. Confirm the listing and the download links work without a developer login. Update the README and posts only after this passes.

## Forward recovery

On January 1, 2027, a standard user on a native x64 Windows Server 2025 VM installed copies of the outgoing and incoming Store layouts under a disposable lab identity. The first rehearsal compared the browser payloads of 1.0.0.0 and 1.0.1.0. After the in-place update, a higher lab version restored the old files. A fourth version returned to the new files. Each recovery matched all 257 browser files against the reference package. Both profiles showed clean exits, the pin and two Spaces survived and Windows kept its original default handlers.

The five close-to-process-exit measurements were 887, 893, 790, 970 and 876 ms. These are individual VM observations. The lab identities, Windows version, storage and processor differ from the Windows 11 Store test. This run measured browser process exit, while the emulated Windows 11 test waited for all helpers too. The difference does not establish what caused the emulated delay.

[Repeat the recovery drill](WINDOWS_REGRESSION.md#forward-recovery-drill). Store recovery means publishing a higher version containing a compatible fix. Never distribute an obsolete engine to roll back an application feature.

## Private submission candidate 1.0.2.0

Windows 11 x64. Browser sources [1accc16](https://github.com/dannykim32/dandy-browser/commit/1accc16) include [Chromium maintenance](ENGINE_MAINTENANCE.md). The unsigned package for Partner Center has SHA-256 `a62f8e2e177cecedb7501688fe1d92d3c859e5d0ef126ac885e4f720c0b1df1e`. It matched all 267 staged files, including the production identity. Microsoft signs the Store copy. Its signature and delivery still require a private Store test.

The Windows branch passed 262 offline checks. The five x64 test programs ran successfully as a standard user on Windows Server 2025. A new [recovery drill](#forward-recovery) paired the previous Store payload with this candidate. All 257 browser files matched in each direction. Closing the active window took 988, 889, 817, 971 and 900 ms to exit the browser process in sequence. The first and fourth timings used the previous build. The two profiles closed cleanly, the pin survived and the default browser did not change. These are lab observations with disposable certificates and version numbers.

### Additional desktop checks

On the same x64 VM, two separate profiles each started without the other profile’s local storage for a sample site. The original profile recognized the site on relaunch. The sample download matched its expected contents. We opened a second window and checked the About page, installed lab version and local warning at `https://site-warning.dandy.test/`.

At 150% display scaling, the standalone layout kept a test extension popup open and restored its saved marker on reopening. We also inspected the problem report dialog. The [local warning check](WINDOWS_REGRESSION.md#local-phishing-warning) passed in a fresh profile. The first navigation produced no request to the signed list host or Mac relay. The reserved test address checks the warning UI independently of list freshness.

After opt-in, the lab browser downloaded signed list version 3 from the public host. Its 187,028 bytes matched the independently downloaded file (SHA-256 `719ac319ac21e062f577796d7b47c48bc45553f517f85d59f35887ad739190b5`). The collection date changed from December 27 to January 1. About Dandy showed the new date and successful check after a cold launch. We turned off downloads and restarted again. The choice stayed off and the current local list was retained.

The first test waited 24 seconds and saw no file. That was too short to evaluate the randomized initial delay. The successful run used the normal schedule.
