# Connect Codex or Claude Code to Dandy

Fresh connections use the MCP server name `dandy`. If you already connected through `personal_chromium`, Dandy keeps that registration so your existing chats and tool permissions continue to work. Both names refer to the same browser integration.

An upgrade can start Python through a different symlink. Dandy accepts that change when both paths identify the same executable and the adapter, arguments and transport still match. Reconnecting refreshes the adapter and the selected Space without adding a duplicate server. A disabled server stays disabled. If the registration points elsewhere, check the server in your assistant’s MCP settings before removing it. Only remove an obsolete Dandy entry, then reconnect from **Model access** and start a new chat. Leave Dandy’s application support folders in place. Older directory names still hold active profiles and connector files.

## Pair from Settings

1. Select the space you want to share. Open **Settings** with **⌘,** and select **Model access** in the Settings navigation. You can also enter `chrome://settings/modelAccess` or search the command bar for **Model access**.
2. For browsing from chat, select **Browse in assistant tabs** under **Page actions**. For questions about a tab you already have open, select **Read current page** or choose one of the listed sites to allow clicks on that site.
3. Click **Connect** beside **Codex** or **Claude Code**. Start a new chat in that assistant. For example, ask “Open the Python tutorial at https://docs.python.org/3/tutorial/ and tell me which chapter covers errors.” The browser must be running with the paired space selected. You can leave your foreground tab on another page or in Settings.
4. To change access, choose a new **Page actions** mode and click **Update access** beside the intended assistant. The original seven-day expiry stays in place. Other assistants keep their own settings. Old page references expire, so ask the assistant to find the page or open it again. **Revoke** ends access.
5. To work without switching windows, ask “Use Dandy’s open_page tool in a background tab. Leave my current tab selected.” Keep Dandy running in the paired space. A host using desktop control instead of MCP can still bring windows forward. Sign-in, site permissions and system prompts can require attention.

C92 testers use **⌘T → Model access** and the site checkbox in the earlier preview. Existing seven-day approvals carry over to the Settings version. The connector requires Python 3.9 or newer (Python.org, Homebrew, or an installed Apple developer toolchain) and a locally discoverable Codex or Claude Code executable. A fresh Mac still needs qualification for this integration.

The Connect button installs a local MCP server through the host’s own settings. The host must be installed on this Mac. The normal chat uses your host’s selected model. If Codex reports an unsupported model before any tool runs, choose a model available to your account. A host may still ask before using tools according to its own approval settings.

Pairing lasts seven days from the time you click Connect. You can quit and reopen the browser or the assistant during that week. Keep the paired space selected when asking about a page. In current-page mode the browser supplies the active tab’s main document, including signed-in content visible there. In assistant-tab mode the chat opens its own background tab in the paired space. Each host can point at one profile at a time. To stop access early, open **Model access** in the paired profile and click **Revoke** for that host. After expiry, click **Connect** again. To stop loading the integration in new chats, remove `dandy` (or your earlier `personal_chromium` registration) in the host’s MCP settings.

## Browsing from a chat

Each `open_page` request opens a new temporary tab through Chromium and waits for the main document. New tabs use the paired profile’s existing sign-ins. Reads, clicks and field entry in this mode act on the last tab opened by that chat’s connection. You can use other tabs in the same space while it works. The tabs remain available in the sidebar afterward. Another chat starts with no task tab. After a disconnect or browser restart, the assistant can open a new one under the same unexpired pairing.

By default, the installed connector attaches a short excerpt and up to six actionable controls to the opening result. Dandy prefers the first main landmark. The excerpt contains at most 20 text fragments and 1,024 bytes of text. The model can use those references immediately. This is a partial view even when the scan fits. For an intentional open without a read, use `preview: false`. On a slow or changing page, the preview may be unavailable. Use a page read or control search instead of opening a duplicate tab. Any text or labels from the page are untrusted.

The assistant can find accessible controls by name, fill ordinary single-line text and search inputs, click a search button, and read the results. For example, give it a travel site, dates and two airports and ask it to report options. A button click can submit information or make changes with your account. Supply nonsecret search terms. Date widgets, autocomplete menus, CAPTCHAs, third-party sign-in and airline-specific flows can require manual interaction. If a tab leaves the origin originally opened, the assistant must explicitly open the intended new destination to continue. Closing the task tab or moving it to another space ends its use by that connection.

Existing pairings keep their original access. To enable browsing on an existing pairing, choose **Browse in assistant tabs** and click **Update access** beside that assistant. Older builds without this button require **Revoke** and **Connect**.

### Shorter assistant-tab workflows

These optional arguments are for the installed connector. The assistant chooses them from the tool descriptions. No terminal commands are needed.

- To find a known control on arrival, pass `find` to `open_page`. It replaces the general preview with matching controls. If the page changes during the search or a complete scan finds nothing, the connector retries the search up to three times, waiting 150, 300 and 400 ms between attempts. A match, a partial scan or a page of results with a continuation ends the search immediately. It never reopens the page. Continue with `find_controls` using the same query and any returned `next_offset`. Omit `find` when using `preview: false`.
- Look for `context` on unnamed fields and nearby buttons. For example, `What is [field] % of …` marks the first field. These hints use nearby static labels and omit field values. Reuse other unchanged controls from the search after filling a field. Search again after a click, navigation or stale reference.
- Pass `read_after` to `fill_field` or `activate_control` with a short phrase expected to appear only after the change. The connector dispatches the action once and looks for matching text. The default polling budget is 1,500 ms. Set `wait_ms` from 0 to 8,000 to change that polling budget. You can also pass `wait_ms` with just a `query` to `read_section`. A match can include text that was already there. Verify the result in context. If the observation is unavailable, inspect the page before deciding whether to act again.
- For a batch, pass `plan` with 2–16 distinct short, nonsecret labels and the first `task` label on the first open. Include the corresponding `task` on later opens. The connector reports `unopened` and `needs_read` for this connection. A nonempty excerpt or matching read counts as evidence of a read. Clicking or filling calls for another read. Empty lists do not prove the answers are correct. A new plan or a disconnected browser clears the previous checklist.

## One-time access

Use a one-time connection for a temporary session or to share tabs, folders or bookmarks. Each connection path belongs to one open panel and one client. If it expires, open the command again, copy the new path and start a fresh client with that path.

1. Open the browser and select a regular tab with an HTTP or HTTPS page. For a first run, choose a public page such as the Python tutorial.
2. Press **⌘T**, type **One-time model connection**, and select the matching command. Leave the consent panel open.
3. For a reading session, uncheck **Tabs and folders** and check **Read the selected web page**. For an interaction session, choose **Read pages and activate links and buttons on this site in this tab**. A button can submit a form or change site data with the account already signed into this tab.
4. Click **Copy connection path**. Use the copied path in one of the commands below. The bundled adapter requires Python 3.9 or later. Each recipe starts a new local CLI session using your existing host login.
5. When the browser shows the client you just started, click **Allow selected access**. Closing this panel ends the connection. Reopen the one-time connection for a new session or a different site.

The panel shows the selected origin. A local process supplies its own display name. The browser grants access to one client over a private Unix socket. Page content and website labels are input from the website. Any returned content becomes visible to your chosen model host under its own data-handling settings.

## Codex

In Terminal, run the following. Replace the first path with the complete path to the app you opened. Paste the copied connection path when prompted. For an interactive session, Codex can request confirmation for an action.

```sh
APP="/Applications/Dandy.app"
ADAPTER="$APP/Contents/Resources/personal_model_bridge_mcp.py"
printf 'Paste the connection path and press Return: '
IFS= read -r ENDPOINT
ARGS="$(python3 -c 'import json,sys; print(json.dumps([sys.argv[1],"--endpoint",sys.argv[2],"--client-name","Codex browser session"]))' "$ADAPTER" "$ENDPOINT")"
codex --sandbox read-only \
  -c 'mcp_servers.dandy_once.command="python3"' \
  -c "mcp_servers.dandy_once.args=$ARGS" \
  -c 'mcp_servers.dandy_once.enabled_tools=["outline_page","find_controls","read_section","activate_control"]' \
  -c 'mcp_servers.dandy_once.tool_timeout_sec=150' \
  'Use the dandy_once tools. Find a section or link named Data Structures on the open Python tutorial and tell me what you found.'
```

Use **codex exec** with read tools for noninteractive lookups. A noninteractive host can decline actions that require confirmation. The browser has its own consent check in both modes.

## Claude Code

1. In a temporary directory, save the following in **browser-mcp.json**. Replace the app location and the socket path with the values from your Mac.

```json
{
  "mcpServers": {
    "dandy_once": {
      "type": "stdio",
      "command": "python3",
      "args": [
        "/Applications/Dandy.app/Contents/Resources/personal_model_bridge_mcp.py",
        "--endpoint", "REPLACE_WITH_COPIED_PATH",
        "--client-name", "Claude browser session"
      ]
    }
  }
}
```

2. In that directory, run the following and approve the matching connection in the browser.

```sh
claude --restricted --tools '' --strict-mcp-config \
  --mcp-config ./browser-mcp.json --setting-sources '' \
  --allowedTools 'mcp__dandy_once__outline_page,mcp__dandy_once__find_controls,mcp__dandy_once__read_section' \
  'Use the dandy_once tools. Find a section or link named Data Structures on the open Python tutorial and tell me what you found.'
```

3. For a navigation task, select the site interaction checkbox when connecting. Allow the named **activate_control** operation in Claude when you want it to click. For either host, session-scoped MCP settings leave your other projects’ configurations alone.

## Available operations

| Operation | What the model receives or can do | Browser permission |
|---|---|---|
| `open_page` | Open a background tab in the paired space with a general preview or targeted control search. | Browse in assistant tabs |
| `fill_field` | Set an ordinary text or search input by a fresh control reference. | Browse in assistant tabs |
| `outline_page` | Headings, landmarks, forms and tables with references. Optional name filter. | Selected page or site interaction |
| `find_controls` | Links, buttons and fields with role, region and available state. Assistant tabs may include nearby form context. A link to another origin can include its destination origin. | Selected page or site interaction |
| `read_section` | A query alone searches text and table rows across the page. A section reference restricts the read to that section. | Selected page or site interaction |
| `activate_control` | Dispatch the default action on a link or button using a valid reference. | Site interaction |
| `list_tabs`, `activate_tab` | List and select a live tab in the approved space. Switching uses a fresh reference from the list. | List and switch between open tabs |
| `get_space`, `list_tabs`, `list_folders` | Space identity, tabs including saved tabs, and folder hierarchy. | Tabs and folders |
| `search_bookmarks` | Matching bookmarks in the account group backing the space. | Search this account’s bookmarks |
| `get_selected_page` | The earlier bounded text-extraction operation for the originally approved document. | Read the selected web page |

Add the exact names of any extra tools you want to the host’s tool list above. Site interaction includes structured page reading. It stays with the original tab through same-origin page changes. A different origin, including a single sign-on provider, ends that grant. Switching tabs never transfers page permission. Selected-document reading expires on a change of primary document, including reload. Internal pages, file URLs and private windows are outside the page tools.

## Working with results

- For a content question, try `read_section({"query":"Standard"})`. When several tables contain that row, use the returned region names and column labels to choose the right value.
- Start with a targeted name, such as `find_controls({"query":"sign in"})`. Compare roles, regions, state and destination origins before choosing a control. English login variants match one another. Search other labels in the site's own language.
- Pass a reference exactly as returned. A new search or navigation may invalidate it. After an action returns `dispatched`, inspect the new page state before taking another action. Some links open a new tab or cross to a different origin.
- Pass `next_offset` to the same read or search for more records. Output is bounded. A `scan_limited` response means the scan hit a known limit. A failed lookup can also reflect missing accessible labels. Repeat after a loading or expanding page settles.
- The structured tools read the primary web frame and omit editor values. Cross-frame controls, canvas-only widgets, typing credentials, file pickers and arbitrary JavaScript are outside this interface. The user can finish sign-in directly in the browser and open a fresh grant afterward.
