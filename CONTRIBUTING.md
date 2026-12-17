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

## Changing Chromium integration

Edit canonical owned source under `personal/`. For an upstream hook, edit the numbered patch under `patches/` and replay the complete series against the lockfile revision. The build tool refuses conflicting patches and unmanaged edits. Use a separate checkout for a new upstream revision. [Build instructions](docs/BUILD.md)

A change description should state what a user could observe, where ownership is enforced, which test was run and any remaining limits. Use fictional data in tests and issue reports. For a sensitive report, follow the [security policy](SECURITY.md).
