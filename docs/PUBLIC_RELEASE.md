# Download Dandy Browser

Dandy is an experimental browser for Apple Silicon Macs. Work and personal spaces have separate sign-ins, and a paired assistant can browse in its own tabs when you enable that access.

**Beta availability.** An earlier Apple Silicon build passed signing and notarization. The current candidate still needs signing, notarization and a fresh Finder install on another Mac. Signed builds and their SHA-256 checksums will appear in [Dandy Browser releases](https://github.com/dannykim32/dandy-browser/releases). Developers can [build Dandy from source](BUILD.md) today.

## Installing the beta when it is available

1. Download the macOS arm64 ZIP from the release you want and double-click it in Finder.
2. Finder shows the **Dandy** application next to the ZIP. There is no installer window. If you already opened it, press **⌘Q** to quit. Quit any older Personal Chromium app too.
3. Select the extracted **Dandy** app in Finder and press **⌘C**. Press **⇧⌘A** to open Applications, then **⌘V** to copy it there. Open **Dandy** from Applications. If macOS asks for confirmation, check the app name before choosing **Open**.
4. If you used Personal Chromium, Dandy uses the same local profiles, saved spaces and Keychain entries. Launch **Dandy** from now on. If you pinned the old app in the Dock, replace that shortcut with the new one.

Updates are manual. The beta has no production Safe Browsing service configured. Read the [release limits](RELEASE_STATUS.md) and [data and permissions guide](PRIVACY_AND_DATA.md) before using it as your everyday browser.
