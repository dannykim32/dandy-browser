# Install Dandy Browser

[View releases for Apple Silicon Macs](https://github.com/dannykim32/dandy-browser/releases)

Choose the newest Dandy beta and expand **Assets**. Download the **mac-arm64.dmg** file. The app ZIP is for the updater. GitHub's **Source code** downloads contain files for developers.

Use Dandy as a second browser for testing. Google site checks are optional and off by default. Live download verdicts are unavailable. Keep using your usual browser for sensitive tasks. [Known limits](RELEASE_STATUS.md) · [Browser data and permissions](PRIVACY_AND_DATA.md)

## Install from the disk image

1. In **Apple menu → About This Mac**, check that **Chip** says Apple M-series. Download the file ending in **mac-arm64.dmg**.
2. Quit any running copy of Dandy, including an early preview under its former name, with **⌘Q**. Double-click the DMG. If a window doesn't appear, select **Install Dandy** under **Locations** in Finder.
3. Drag **Dandy** onto the **Applications** folder in that window. Wait for the copy to finish.
4. Eject **Install Dandy** in Finder. Open **Applications** with **⇧⌘A** in Finder and double-click **Dandy** there.
5. Confirm the app name if macOS asks whether to open it. Stop if macOS says it is damaged or the developer cannot be verified. Do not disable Gatekeeper or remove quarantine.

If you see **Google API keys are missing**, the message comes from Chromium. Dandy ships without Google service credentials. You can dismiss it and use ordinary websites, including Google websites. You do not need to create or enter keys. Do not rely on this build for Chrome-equivalent site or download warnings.

## First launch

Choose **From Arc** or **From Chrome** in the sidebar, or **Start fresh** to browse immediately. You can review what transfers before confirming. If you already use Dandy, your existing Spaces stay in place. Open **Space options (…) → Import from Chrome or Arc…** for the same choices. [Transfer guide and limitations](BROWSER_IMPORT.md)

## Update or remove

With an update-enabled build installed in Applications, use **Space options → Check for updates…** or leave automatic updates on. When a verified update is ready, save any unfinished work and choose **Restart to update** at the bottom of the sidebar. The update can also install when you quit normally. **Space options → Turn off automatic updates** disables future scheduled checks.

For Beta 1, Beta 2 or any build without that menu item, check [Releases](https://github.com/dannykim32/dandy-browser/releases) regularly. Read the notes, quit Dandy, back up your profile and repeat the installation steps. Choose **Replace** when Finder asks. Dandy reuses profiles, spaces and Keychain entries from early previews. Avoid running both applications or opening an upgraded profile in an older build.

To remove the app, quit it and move Dandy from Applications to the Trash. This leaves your local browsing data on the Mac. Revoke any connections under **Settings → Model access** before uninstalling.

## Get help

[Report a bug](https://github.com/dannykim32/dandy-browser/issues/new) with the release tag, macOS version and steps using public or fictional data. For a possible vulnerability, follow the [private reporting instructions](../SECURITY.md). Developers can [build from source](BUILD.md).
