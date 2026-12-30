# Build on macOS

For the experimental Windows component tests and SDK setup, see [Windows development](WINDOWS.md).

Use an Apple Silicon Mac with Git, Python 3.11 or newer, full Xcode and enough free space for Chromium. Open Xcode to complete its license and macOS setup. The doctor checks the selected SDK and links a small arm64 AppKit program. The setup script checks for at least 100 GiB before an initial checkout. Allow additional space for compilation and Xcode.

Chromium 160 compiles ANGLE's internal shaders during the build. In Xcode, open **Xcode → Settings → Components**, find **Metal Toolchain**, click **Get**, and wait for installation to finish. The command-line equivalent is `xcodebuild -downloadComponent MetalToolchain`. Run `python3 scripts/chromium.py doctor` to check that the selected toolchain can compile and link a macOS Metal shader.

Use a checkout path without spaces. From the project root:

```sh
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
python3 scripts/chromium.py doctor
python3 scripts/chromium.py fetch
python3 scripts/chromium.py configure
python3 scripts/chromium.py build --jobs 4
python3 scripts/chromium.py run
```

The [lockfile](../chromium.lock.json) pins Chromium and depot_tools. Fetch places the upstream checkout under `.chromium/src`. Configure installs the owned overlay, applies the numbered integration hooks, runs Chromium's dependency hooks and generates build files. Build produces the development app under `.chromium/src/out/Personal`. Reduce concurrency on smaller machines. To put the upstream checkout on another volume, set `CHROMIUM_WORKSPACE` to a dedicated absolute path before each command.

For a disposable profile, launch the executable directly and supply a new data directory. With the default workspace:

```sh
test_profile="$(mktemp -d)"
".chromium/src/out/Personal/Dandy.app/Contents/MacOS/Dandy" \
  --user-data-dir="$test_profile" --no-first-run
```

Quit that instance before running a different build. See [contributing](../CONTRIBUTING.md) to build native tests and [distribution](DISTRIBUTION.md) to build and stage a standalone app.

See the [Beta 17 migration report](BETA_17.md) for the Chromium 160 test results and recovery checks.

## Try the assistant on a fictional page

Use the app under `.build/releases/candidate/unsigned/` after the distribution staging step. The development build and the staged bundle include the Python adapter. This walkthrough uses the staged bundle. Python 3.11 or newer meets the source build requirements. For the connector alone, Python 3.9 or newer and either the Codex or Claude Code host are required on the same Mac.

1. From the project root, start the included fixture server in a Terminal window:

   ```sh
   python3 -m http.server --bind 127.0.0.1 --directory personal/tests/fixtures 8765
   ```

2. Open the staged browser with a disposable data directory. Substitute an unused port in both steps if 8765 is occupied:

   ```sh
   ".build/releases/candidate/unsigned/Dandy.app/Contents/MacOS/Dandy" \
     --user-data-dir="$(mktemp -d)" --no-first-run http://127.0.0.1:8765/agent_navigation.html
   ```

3. Follow [Model access settings](MODEL_CLIENT_SETUP.md) for the selected host. Keep page actions read-only. In a fresh assistant chat ask “What are the Standard pickup times at the depot and at the partner?” The fixture gives **4:30 PM** and **8:00 PM**, respectively.
4. When finished, revoke the test pairing in Settings and press Control-C in the Terminal window serving the fixture. Pairing registers the host with this test profile; users who already paired their everyday browser can keep that binding by using a disposable macOS user for the trial.

## Product artwork

The browser uses the [Wildflower icon](../personal/branding/dandy.svg) and a [simplified small mark](../personal/branding/dandy-small.svg). After editing the SVGs, run `cd personal/branding && swift render.swift` on macOS and review the regenerated PNGs. Xcode builds the Finder, Dock and notification icons directly from the SVGs during compilation. A recorded distribution build checks the two macOS icon resources in the app and both alert helpers.
