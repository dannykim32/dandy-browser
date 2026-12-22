# Same-machine extension upgrade fixture

This Manifest V3 fixture has only `storage` permission. It has no host permissions, remote code, account access or real credentials. Its popup writes a synthetic marker through `chrome.storage.local` and reads it automatically when reopened.

Use only an explicitly disposable browser profile:

1. Build the old and new pinned standalone versions. Keep their bundles immutable and separate.
2. In the old browser, load this folder through `chrome://extensions` → Developer mode → Load unpacked. Leave the fixture at the same absolute path throughout the test; an unpacked extension ID depends on its path.
3. Open its popup, enter a nonsecret marker such as `old-version-check`, select Save marker, and confirm Stored marker shows that value.
4. Confirm it belongs to the intended profile. An intentionally shared space should see it; an isolated Personal profile should not have it installed.
5. Quit the old browser normally and require exit 0. Take a closed-profile backup, then copy it to a separate newer-version destination. Never launch the old browser on that destination.
6. Launch the new browser on the copy. Verify the extension is enabled/pinned as before and its popup automatically displays the old marker **without selecting Save**. Repeat after a clean new-version restart.
7. Keep the original old profile and backup for rollback. Restore the user's normal preview and stop only the test server when finished.

Combine this with synthetic HTTP-only cookies/local storage, folder/pin/alias comparison, native split/form-state restoration and browser version checks as described in docs/UPDATES.md. This fixture does not establish packaged Web Store, password-manager vault or native-messaging compatibility. Never weaken Keychain, TLS, sandboxing or session encryption to make the test pass.
