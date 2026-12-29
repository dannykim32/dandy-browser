# Contributing

Start by identifying who owns the affected state. Chromium manages profiles, extensions, live tabs, navigation and credentials. A space owns sidebar organization. Saved-page intent has a different lifetime from its live tab. [Architecture](docs/ARCHITECTURE.md)

## Running checks

With Python 3.11 or later, run the offline suite from the repository root:

```sh
python3 -m unittest discover -s tests -v
```

After [configuring a development checkout](docs/BUILD.md), build the native test executable. With the default checkout and depot tools paths, run:

```sh
project_root="$PWD"
source_dir="${CHROMIUM_WORKSPACE:-$project_root/.chromium}/src"
"$project_root/.tools/depot_tools/autoninja" -C "$source_dir/out/Personal" workspace_browser_tests
"$source_dir/out/Personal/workspace_browser_tests" \
  '--gtest_filter=ModelBridgeBrowserTest.*' \
  --test-launcher-jobs=1 --test-launcher-retry-limit=0
```

Native tests can open windows. Use a disposable test session. For a shell change, exercise the original gesture or shortcut and repeat it after switching spaces. For a saved-state change, check a close and restart. For a model action, include the page, form or permission change that should invalidate the original reference.

For Settings changes, build the app and check both a narrow pane and a full window. This uses a temporary profile with external networking disabled.

```sh
node experiments/settings-navigation.mjs "$source_dir" "$source_dir/out/Personal/Dandy.app"
```

In a visible test session, press **⌘,** and choose **Import from Chrome or Arc**. Verify the native sheet offers both browsers and cancel without selecting a source. Hide the sidebar with **⌘S**, then use **⌘T** and `>new folder`. The editor should appear with focus. Repeat with `>new space`.

When checking a password manager, record duplicate icons, popup dismissal and fill failures separately. Compare the same site and extension version in a clean second browser. Keep real credentials, filled fields and vault screenshots out of logs and bug reports.

To verify citations, run the `ModelBridgeBrowserTest.*Citation*` filter offline. For a separate live check, use a local app bundle with the current connector installed. The following command opens a visible disposable profile, registers a temporary Codex connection, and visits public GitHub, Wikipedia, MDN, Python and X pages. It requires the Codex CLI. Run it only during a foreground testing window. A blocked site or missing public feed is inconclusive.

```sh
node experiments/assistant-lookup.mjs "$source_dir" "$app_bundle" public-citations
```

## Changing Chromium integration

Edit canonical owned source under `personal/`. For an upstream hook, edit the numbered patch under `patches/` and replay the complete series against the lockfile revision. The build tool refuses conflicting patches and unmanaged edits. Use a separate checkout for a new upstream revision. [Build instructions](docs/BUILD.md)

A change description should state what a user could observe, where ownership is enforced, which test was run and any remaining limits. Use fictional data in tests and issue reports. For a sensitive report, follow the [security policy](SECURITY.md).

## Repeatable beta checks

Build the three native test executables from the same configured checkout as the candidate. From the repository root run

```sh
source_dir="${CHROMIUM_WORKSPACE:-$PWD/.chromium}/src"
.tools/depot_tools/autoninja -C "$source_dir/out/Distribution" workspace_browser_tests personal_session_unit_tests organization_prefs_tests
python3 scripts/qualify_beta.py --configuration distribution
```

The default run keeps browser tests headless and lists the deferred macOS checks. When a visible test session is available, add `--include-visible` to the Python command. For development builds use `out/Personal` and `--configuration development`. The runner checks the source overlay, then runs the binaries already built. Rebuild them after changes. It cannot attest that a ZIP contains those binaries.

The report under `.build/qualification/` separates restart setup phases from final cases. A missing, skipped, retried or failed test fails its suite. Keep raw logs local. This checks native handlers and restoration. A drop callback test does not verify physical trackpad delivery. Signed app acceptance and live service coverage are separate.
