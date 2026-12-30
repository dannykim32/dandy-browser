# Dandy phishing list publisher

Set this up once on the personal signing Mac. Use this kit instead of the earlier manual weekly signing instructions. No Chromium checkout or app signing certificate is needed.

## One-time setup

1. Use your personal macOS login. Have an encrypted removable volume ready with file ownership enabled. Choose a unique recovery passphrase and keep it separate from the drive. The installer checks that the volume is mounted separately. Confirm encryption in Disk Utility yourself.
2. In Terminal, change to the extracted kit directory. You can type `cd `, drag the folder into Terminal and press Return. Check that `python3 --version` is 3.11 or newer, `openssl version` is OpenSSL 3 or 4, `xcrun --find swiftc` works and `gh api user --jq .login` returns `dannykim32`. Install missing tools with Xcode Command Line Tools and Homebrew as needed. Use `gh auth login` on the personal Mac if needed. The setup requires permission to create the public repository, add a write deploy key and enable Pages. Never paste secrets into chat.
3. Replace the quoted example below with your backup volume path. You can drag the volume from Finder into Terminal after typing a space after `install`.

```sh
python3 scripts/weekly_mac.py install "/Volumes/Dandy Backup"
```

4. Enter the recovery passphrase at OpenSSL's prompts. When prompted, eject and reconnect the backup to test recovery. Eject it again and keep it offline. Confirm the GitHub action by typing `dandy-lists` in Terminal. This creates or uses the empty public repository `dannykim32/dandy-lists`, adds a dedicated write deploy key and publishes the first signed list to the `pages` branch. Pages may take a few minutes.
5. Wait for **Verified background signing, Git and Pages**. Send the build Mac only the two lines starting with `weekly ` and `recovery `. Each contains 64 public hexadecimal characters. Never transfer the publisher folder, the SSH private file named `deploy`, the Keychain entry or a PEM file. These public values are required to activate downloads in a new Dandy build.

## After installation

The installer requests an immediate background check with `launchctl kickstart` after registration, even if macOS deferred the initial launch. It leaves an already running job alone. A user LaunchAgent runs at login and at 00:17, 06:17, 12:17 and 18:17 local time. It checks the public copy. Once the list is 24 hours old, the job downloads both sources. It signs and pushes their intersection only after both sources change and the checks pass. The next check verifies the deployed bytes.

“Waiting for both feeds to change” is normal. The job keeps the current list and retries on the next check. At seven days an unchanged source triggers a freshness alert. The signing key still uses the name `weekly`. Browser downloads are a separate opt-in.

Missed calendar jobs can run on wake. If the Mac is off, the next login catches up. It needs internet access, a logged-in user and an accessible login Keychain. The backup drive stays disconnected.

The Mac records the last result in `~/.dandy-list-publisher/status.txt` and requests a macOS notification on the first failure in a series. Notifications depend on macOS settings. A powered-off Mac cannot alert you. After the browser channel ships on the default branch, its independent Chromium release watch checks the published list daily. Enable GitHub Actions failure notifications for that workflow. The check is separate from the age of the snapshot bundled in each browser.

The installed copy is frozen under `~/.dandy-list-publisher`. It runs without the kit or GitHub CLI. Keep the installed Python and OpenSSL paths available. You can check the latest result or stop future runs from the kit directory.

```sh
python3 scripts/weekly_mac.py status
python3 scripts/weekly_mac.py stop
```

Stopping leaves the keys and last list intact. Run `python3 scripts/weekly_mac.py enable` to resume. To retire this Mac, also revoke its deploy key in the dandy-lists repository.

## Troubleshooting

- If GitHub setup failed, address the reported error and rerun `python3 scripts/weekly_mac.py publish`. When Pages is live, run `python3 scripts/weekly_mac.py enable`. A pending Pages deployment can take longer than the initial wait.
- If the job is installed but the first background check is pending, run `python3 scripts/weekly_mac.py status` and inspect `~/.dandy-list-publisher/job-errors.log`. Use `launchctl kickstart "gui/$(id -u)/io.github.dannykim32.dandy-lists"` to retry. Wait for a successful background check before sending public keys.
- A stale feed, a change larger than half the list, a bad signature, unsynchronized Pages or a conflicting remote version holds the release. Check before changing anything. The pending file preserves the exact signed bytes across interrupted pushes. Never clear it merely to make a retry succeed.
- Setup resumes with the existing keys. If recovery generation was interrupted after creating the PEM, use `python3 scripts/prepare_list_channel.py export recovery "/Volumes/Dandy Backup/dandy-recovery"` only if the matching public file is missing.
- For recovery, correcting a false positive or updating the frozen copy, see the maintainer guide in `docs/PUBLISHING_LISTS.md`.
