# Install Dandy Browser

[View releases for Apple Silicon Macs](https://github.com/dannykim32/dandy-browser/releases)

Choose a release marked **Pre-release** and expand **Assets**. If there is no DMG, there is no installer available yet. GitHub's **Source code** downloads contain files for developers.

Use Dandy as a second browser for testing. Updates are manual and production Safe Browsing is not configured. Keep using your usual browser for sensitive tasks. [Known limits](RELEASE_STATUS.md) · [Browser data and permissions](PRIVACY_AND_DATA.md)

## Install from the disk image

1. In **Apple menu → About This Mac**, check that **Chip** says Apple M-series. Download the file ending in **mac-arm64.dmg**.
2. Quit any running copy of Dandy or Personal Chromium with **⌘Q**. Double-click the DMG. If a window doesn't appear, select **Install Dandy** under **Locations** in Finder.
3. Drag **Dandy** onto the **Applications** folder in that window. Wait for the copy to finish.
4. Eject **Install Dandy** in Finder. Open **Applications** with **⇧⌘A** in Finder and double-click **Dandy** there.
5. Confirm the app name if macOS asks whether to open it. Stop if macOS says it is damaged or the developer cannot be verified. Do not disable Gatekeeper or remove quarantine.

## First launch in Beta 2

Choose **From Arc** or **From Chrome** in the sidebar, or **Start fresh** to browse immediately. You can review what transfers before confirming. If you are upgrading from Beta 1, your existing Spaces stay in place. Open **Space options (…) → Import from Chrome or Arc…** for the same choices. [Transfer guide and limitations](BROWSER_IMPORT.md)

## Update or remove

For updates, check [Releases](https://github.com/dannykim32/dandy-browser/releases) regularly. Read the notes, quit Dandy, back up your profile and repeat the installation steps. Choose **Replace** when Finder asks. Dandy reuses Personal Chromium profiles, spaces and Keychain entries. Avoid running both applications or opening an upgraded profile in an older build.

To remove the app, quit it and move Dandy from Applications to the Trash. This leaves your local browsing data on the Mac. Revoke any connections under **Settings → Model access** before uninstalling.

## Get help

[Report a bug](https://github.com/dannykim32/dandy-browser/issues/new) with the release tag, macOS version and steps using public or fictional data. For a possible vulnerability, follow the [private reporting instructions](../SECURITY.md). Developers can [build from source](BUILD.md).
