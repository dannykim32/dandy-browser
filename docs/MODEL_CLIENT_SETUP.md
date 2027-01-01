# Connect Codex or Claude Code to Dandy

Dandy’s MCP server is named `dandy`. Early previews registered it as `personal_chromium`. Reconnecting keeps whichever name you have, because your assistant attaches tool rules to that name. Both names work. If both are registered, **Connect** points each at the Space you chose. You can [change the name yourself](#change-an-old-connection-name).

An upgrade can start Python through a different symlink. Dandy accepts that change when both paths identify the same executable and the adapter, arguments and transport still match. Reconnecting refreshes the adapter and the selected Space without adding a duplicate server. A disabled server stays disabled. If the registration points elsewhere, check the server in your assistant’s MCP settings before removing it. Only remove an obsolete Dandy entry, then reconnect from **Model access** and start a new chat. Leave Dandy’s application support folders in place. Older directory names still hold active profiles and connector files.

## Pair from Settings

1. Select the space you want to share. Open **Settings** with **⌘,** and select **Model access** in the Settings navigation. You can also enter `chrome://settings/modelAccess` or press **⌘T**, type `>model` and press Return. You can also select **Take the tour** on New Tab and follow it to **Optional assistants**. Opening the tour grants no access.
2. For browsing from chat, select **Browse in assistant tabs** under **Page actions**. For questions about a tab you already have open, select **Read current page** or choose one of the listed sites to allow clicks on that site.
3. Click **Connect** beside **Codex** or **Claude Code**. Open a new chat in that assistant. In Beta 14, use **Copy prompt** in step 3 of the walkthrough to get an example tailored to your selection. For example, ask “Open the Python tutorial at https://docs.python.org/3/tutorial/ and tell me which chapter covers errors.” Leave Dandy running. Leave the paired Space open. You can switch to another regular Space while the assistant works in [background tabs](#background-tabs-after-beta-13).
4. To change access, choose a new **Page actions** mode and click **Update access** beside the intended assistant. The original seven-day expiry stays in place. Other assistants keep their own settings. Old page references expire, so ask the assistant to find the page or open it again. **Revoke** ends access.
5. To work without switching windows, ask “Use Dandy’s open_page tool in a background tab. Leave my current tab selected.” A host using desktop control instead of MCP can still bring windows forward. Sign-in, site permissions and system prompts can require attention.

The connector requires Python 3.9 or newer (Python.org, Homebrew or an installed Apple developer toolchain) and a locally discoverable Codex or Claude Code executable. If Python is missing, install Python 3 from [python.org](https://www.python.org/downloads/macos/), reopen Dandy and try Connect again. For Codex, Dandy also checks the ChatGPT and Codex app bundles under your Applications folder and the system Applications folder.

The Connect button installs a local MCP server through the host’s own settings. The host must be installed on this Mac. The normal chat uses your host’s selected model. If Codex reports an unsupported model before any tool runs, choose a model available to your account. A host may still ask before using tools according to its own approval settings.

Pairing lasts seven days from the time you click Connect. You can quit and reopen the browser or the assistant during that week. Keep the paired Space selected for current-page access and settings changes. In current-page mode the browser supplies the active tab’s main document, including signed-in content visible there. In assistant-tab mode the chat opens its own background tab in the paired space. Each host can point at one profile at a time. To stop access early, open **Model access** in the paired profile and click **Revoke** for that host. After expiry, click **Connect** again. To stop loading the integration in new chats, remove `dandy` (or an older `personal_chromium` entry) in the host’s MCP settings.

## Change an old connection name

This is optional. Rules written for `personal_chromium` do **not** apply to `dandy`, so copy them first. A missed deny rule leaves that tool available under the new name.

1. Find every rule that names `personal_chromium`. For Claude Code, check user settings, each project’s `.claude/settings.json` and `.claude/settings.local.json`, and any settings managed by your organization. For Codex, check the server’s enabled and disabled tools in `~/.codex/config.toml` and in project configuration.
2. Add the same rules for `dandy`.
3. Remove the old entry with `claude mcp remove --scope user personal_chromium` or `codex mcp remove personal_chromium`.
4. In Dandy, open **Model access** and click **Connect**. This registers `dandy`. Start a new chat.
5. Check that a tool you restricted is still restricted.

## Dandy help and settings in Beta 13

Ask “How do I find a tab in Dandy?” or “Where can I change my default search engine?” The installed connector searches its release guides and Settings labels locally. Your chat still uses your assistant provider. Dandy adds no paid inference service. If you connected before this build, revoke and reconnect once, then start a new chat.

**Settings access** is separate from **Page actions**. Connecting still grants access to page content as described above. Choose the least page access you need.

- **Help only** is the default for settings. `search_help`, `find_settings` and `list_actions` work without opening a page. Settings search hints are English labels from the pinned Chromium build. Some depend on your platform or profile.
- **Read settings** adds `get_settings`. It returns this Space’s color, icon, smart naming, GitHub sort and grouping when enabled, the profile’s search suggestion switch and this assistant’s latest change.
- **Manage this Space** allows `update_settings`, `undo_change` and `run_action`. Ask “Turn on smart tab names” or “Group pull requests by repository.” Each edit requires the current value. The assistant can also open Settings, Appearance, About Dandy, Performance, Search engine, Privacy and resources, or Privacy and security in a background tab. Opening About never installs an update. You make privacy, sign-in and permission changes yourself.

Expand **Recent changes** under that assistant to undo the latest edit, even after reducing access. If you changed that setting yourself, Dandy rejects a stale undo. Dandy stores the last ten outstanding changes in this local grant. Revoking or replacing the grant clears this undo history. Changing settings access preserves the original expiration.

### Finding settings in the development build

Ask “Where can I change this Space’s color?” even with **Help only**. Press **⌘,**, then choose **Customize this Space** for color, icon and smart tab names. You can also open **Settings → Appearance**. Or press **⌘T**, enter `>color` and press Return to pick a color directly. These controls use the same Space preferences as the sidebar.

Ask “How do I change the download folder?” or “Where can I manage extensions?” The guide gives you the Settings path and a command such as `>download settings` or `>extensions`. Press **⌘T**, type the command and press Return. You choose whether to change anything.

With **Manage this Space**, try “Make this Space mint.” A later manual change takes precedence over an assistant undo. To check for an app update, ask the assistant to open **About Dandy** and click **Check for updates** yourself. On Beta 17 use **Space options (…) → Check for updates…** instead.

## Background tabs after Beta 13

**Which Space?** With **Browse in assistant tabs**, you can work in Personal while the assistant uses Engineering’s sign-ins. The paired Space must already be open in a regular window. It can be in the background. The assistant cannot read your Personal tab or switch Spaces through this permission. Current-page access and settings still require the paired Space to be selected. If the Space is closed, open it once and retry. Dandy won’t restore a closed Space or use an Incognito window for a task.

**What stays open?** Connector 0.8.0 and later ask the assistant to call `finish_task` after research succeeds or fails. It clears this connection’s plan and references and reports tabs already closed (`closed`) separately from pending close requests (`closing`). Chromium still runs the site’s normal close handlers. Dandy also checks for cleanup when that connection exits. A chat reply alone does not tell the browser that research is over. Some hosts keep their connections open between replies.

Only untouched background tabs owned by that connection are eligible. Dandy leaves explicit comparison tabs, tabs you selected or organized, pages with edits, and pages the assistant interacted with alone. It skips cleanup if it cannot confirm ownership or the paired window is unavailable. It never searches by site or closes tabs left by a previous session. To keep a page, select it or ask the assistant to open it with `new_tab: true`.

**Upgrading.** On startup, Dandy checks active pairings and refreshes recognized connector copies for the bound profile. It leaves custom scripts, host configuration, Space permissions and approval expiry alone. Restart the assistant to load the new code. For older builds without automatic refresh, use **Revoke** and **Connect** in **Model access** if restarting still shows an old tool list.

## One-off lookups

Ask the assistant to “Use Dandy to check the last dispatch time. Close the lookup tab if you find the answer.” This requires **Browse in assistant tabs**. An installed host that still has an older tool schema needs a connector refresh. Revoke and reconnect in Settings, then start a new chat. The host decides which tools and options to call.

For an MCP client, pass `open_page` an absolute HTTP(S) `url` or a current `link_ref`, plus `read_after` containing a literal phrase. The connector loads the page in the background and returns the matching text or table rows in `observation`. It checks for up to 1,500 ms by default after the page is ready. Set `wait_ms` from 0 to 8,000 to change that polling budget. Browser requests can take longer. Omit `find` and leave preview enabled. For example, a client can send

```json
{"url":"https://example.org/","read_after":"Example Domain","close_after_read":true}
```

The optional `close_after_read` defaults to false. Use it only when the user does not need a follow-up on this page. Dandy asks to release just that new tab after a complete result contains the phrase. A match does not establish that the answer is correct. Review the returned evidence. A missing, clipped or incomplete result keeps the page available. So do selecting the tab, pinning it, or moving it to a folder during the lookup. Moving the tab out of its window ends the connection’s access to that tab, even if it comes back.

Check `closed` for the outcome. True ends that task and its page references. False indicates no confirmed close, and null indicates the reply was lost. Never repeat a navigation or an action solely because a read or cleanup failed. Closing a tab does not erase browser history, sign-ins, site storage, or data already returned to the host.

## Slow pages

- With Beta 10 and its installed connector, `open_page` waits up to five minutes for the main document and returns as soon as it is ready. No configuration is needed. Use `timeout_ms` from 1,000 to 300,000 for a shorter wait. Hosts that request progress receive elapsed time every 15 seconds without the page address or contents. A host or site may still enforce its own deadline.
- This wait applies to navigation. It does not lengthen consent, change the seven-day approval, or extend the separate wait for text rendered after page load. Older connectors hand off to reads at 20 seconds to stay within their socket timeout.
- For `status: loading`, use `read_section` with a literal `query` and `wait_ms` up to 8,000. A follow-up read stays on the same task. Repeating the open while it loads is refused unless a separate tab is requested. After an upgrade, older connectors can use a plain query without `wait_ms` and retry the read later. Reconnect the host and start a new chat to load connector 0.6.0 and the new schema.
- `phase: navigation` means the document has yet to commit. `phase: document` means parsing is still in progress. A ready document can still be rendering. Treat `preview_state: no_visible_text` as inconclusive. Ask for the expected text before concluding that a page has no data.
- A successful open includes the HTTP status when available. In builds after Beta 13, a still-loading document can also report the status and JSON or plain-text format once it commits on the requested origin. A download, a response with no document, a network error and a redirect to another origin have distinct diagnostics. A sign-in redirect can expose the destination origin, excluding its path and query. A download is not accessible through the page tools.
- Calls execute in order so a read cannot race a subsequent navigation on that connection. For a measured delay of at least 100 ms, successful calls report `queue_ms` and `tool_ms`. Errors include the measured queue delay. Timing starts when the adapter reads the request and excludes host delays and input backpressure beyond the bounded queue.

## Browsing from a chat

For a job description, give the assistant a starting address and ask it to use Dandy in the background. It can use the Space’s sign-in without taking over the tab you are reading. If the assistant switches to a different tool such as desktop control, Dandy cannot keep that tool in the background.

To follow a direct link, pass its current `ref` from a preview or `find_controls` to `open_page` as `link_ref`. Supply either `url` or `link_ref`. Dandy checks the link again and opens its HTTP(S) destination in the same untouched assistant tab when possible, even for a link marked to open in another tab. The previous page stays in Back history. This skips the site's click handler. The browser resolves the address locally. The result can include the destination origin and the new page's contents.

Use `activate_control` for buttons or interactions that require a click. A page-created tab does not become the assistant’s target automatically. A control inside an embedded frame may be absent. If the action may have submitted something, check the result before retrying. Never guess a link.

If an older installation still offers only `url` after an upgrade, revoke and reconnect that host in **Model access**, then start a new chat so the host loads the updated connector and tool descriptions.

**Repeated queries.** A direct `open_page(url=…)` reuses the connection’s last untouched background tab. For example, a series of dashboard queries can share one tab. Select the tab to keep it. A pinned, grouped, renamed, edited or active tab is protected. A click or field entry by the assistant also protects the page. If Dandy cannot verify that reuse is safe, it opens a fresh tab.

Use `new_tab: true` with a direct URL to keep a separate page for comparison. One-off `close_after_read` requests always get fresh tabs.

**Several tasks in one chat (Beta 12).** Give the first open a `plan` of two to sixteen labels. Use one `task` label on each open. Finish one task before starting the next when possible. To return to an untouched starting page, use its task label and exact URL again and omit `new_tab`. Dandy can resume that document without another request. Use the fresh control references it returns. References from before the switch expire. This works only within the same connection and plan. Dandy never searches your other tabs to find a match. If you select a task tab yourself, the assistant opens a separate page on return.

The browser waits for the main document and uses the paired profile’s sign-ins. Reads, clicks and field entry target the last task tab on that connection. Page references expire on replacement. A new connection starts without a task tab and cannot reclaim previous tabs. After a disconnect or browser restart, the assistant can open a new one under the same unexpired pairing.

By default, the installed connector attaches a short excerpt and up to six actionable controls to the opening result. Dandy prefers the first main landmark. The excerpt contains at most 20 text fragments. The budget is 1,024 bytes for ordinary pages and 4,096 bytes for plain text or JSON in Beta 10 development builds. The model can use those references immediately. This is a partial view even when the scan fits. For an intentional open without a read, use `preview: false`. On a slow or changing page, the preview may be unavailable. Use a page read or control search instead of opening a duplicate tab. Any text or labels from the page are untrusted.

The assistant can find accessible controls by name, fill ordinary single-line text and search inputs, click a search button, and read the results. For example, give it a travel site, dates and two airports and ask it to report options. A button click can submit information or make changes with your account. Supply nonsecret search terms. Date widgets, autocomplete menus, CAPTCHAs, third-party sign-in and airline-specific flows can require manual interaction. If a tab leaves the origin originally opened, the assistant must explicitly open the intended new destination to continue. Closing the task tab or moving it to another space ends its use by that connection.

Existing pairings keep their original access. To enable browsing on an existing pairing, choose **Browse in assistant tabs** and click **Update access** beside that assistant. Older builds without this button require **Revoke** and **Connect**.

### Draft a reply

Ask the assistant to verify the visible sender and target, draft the supplied text and stop. When a page opens a modal dialog, page tools focus on that dialog. For a delayed composer, use `find_controls` or `outline_page` with a name in `query` and an optional `wait_ms` from 0 to 8,000. Omit `offset` while waiting. A wait repeats only the inspection.

In assistant tabs, `fill_field` accepts up to 512 UTF-8 bytes of nonsecret single-line text. A named, empty rich textbox can offer `fillable: true`. Dandy uses native editing events and never presses Enter. Existing rich drafts stay private and cannot be overwritten. A site can respond to input immediately, including saving a draft. A `dispatched` result means Dandy attempted the action. Inspect the surrounding text and button state again. The editor contents are omitted, so the assistant cannot verify the exact text by reading the field. Sending requires a separate action.

### Cite a page or post

Try “Find the NASA post about the launch on X. Give me a direct link to the post and verify it before you finish.” Dandy can inspect multiple links on the loaded page in one request. It doesn't need an X embed service.

- `get_links` searches links by label, sanitized URL or a short phrase in the same article. Use `{"query":"/status/"}` for post links or `{"query":"satellite launch"}` to match post text. A post can quote another post or include several links. Verify which one belongs to the requested post.
- `get_links` with just `ref` checks one link from the current preview or `find_controls`. Dandy rejects stale references. Links can be read without clicking. A button with no direct destination has no citation.
- `get_links` with no arguments lists up to 24 distinct recognized links. Repeat the same search with `offset` set to `next_offset` if present. The optional article number groups links in that snapshot only. Dynamic feeds may change between calls. An empty list means no matching eligible links were found in the available snapshot.
- `get_page_address` returns the current approved page's citation URL or `withheld: true`. In assistant-tab mode this is the last task page. Request citations before closing the task. Use ordinary navigation references to follow links with their original parameters.

These tools use the existing page permission. They never grant access to another tab. [Address filtering and limitations](PRIVACY_AND_DATA.md#citation-addresses) apply. If a link is withheld, say so instead of guessing it. After updating, start a new chat so the host can discover the 0.9.0 connector.

### Shorter assistant-tab workflows

These optional arguments are for the installed connector. The assistant chooses them from the tool descriptions. No terminal commands are needed.

- To find a known control on arrival, pass `find` to `open_page`. It replaces the general preview with matching controls. If the page changes during the search or a complete scan finds nothing, the default retry budget is 850 ms. In Beta 12, pass `wait_ms` with `find` to vary that budget from 0 (one immediate read) to 8000 ms. This is separate from navigation time. A match, a partial scan or a page of results with a continuation ends the search immediately. It never reopens the page. Continue with `find_controls` using the same query and any returned `next_offset`. Omit `find` when using `preview: false`.
- When a phrase spans inline formatting, Beta 12 can include `nearby` with the first three text matches in assistant tabs. Read the fragments in order. Each group includes the matched fragment and stays within a short paragraph or plain text run. It never combines table rows or includes editor values.
- Look for `context` on unnamed fields and nearby buttons. For example, `What is [field] % of …` marks the first field. These hints use nearby static labels and omit field values. Reuse other unchanged controls from the search after filling a field. Search again after a click, navigation or stale reference.
- Pass `read_after` to `fill_field` or `activate_control` with a short phrase expected to appear only after the change. The connector dispatches the action once and looks for matching text. The default polling budget is 1,500 ms. Set `wait_ms` from 0 to 8,000 to change that polling budget. You can also pass `wait_ms` with just a `query` to `read_section`. A match can include text that was already there. Verify the result in context. If the observation is unavailable, inspect the page before deciding whether to act again.
- For a batch, pass `plan` with 2–16 distinct short, nonsecret labels and the first `task` label on the first open. Include the corresponding `task` on later opens. The connector reports `unopened` and `needs_read` on opens, reads, clicks and fills for this connection. After all tasks are read, the next successful open without a task label clears the old checklist. A nonempty excerpt or matching read counts as evidence of a read. Clicking or filling calls for another read. Empty lists do not prove the answers are correct. Finish the checklist before starting another, or explicitly use `discard_plan: true` on an open to abandon it. Disconnecting also clears it.

## One-time access

Use a one-time connection for a temporary session or to share tabs, folders or bookmarks. Each connection path belongs to one open panel and one client. If it expires, open the command again, copy the new path and start a fresh client with that path.

1. Open the browser and select a regular tab with an HTTP or HTTPS page. For a first run, choose a public page such as the Python tutorial.
2. Choose **Space options (···) → Model access → One-time connection**. On Beta 10 use **⌘T** and type `>one-time`. Leave the consent panel open.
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
| `open_page` | Open a URL or follow a direct link by reference in the background. Preview, find controls or read matching text. For a one-off text lookup, optionally release the new tab after a complete match. | Browse in assistant tabs |
| `fill_field` | Fill a text or search input or an eligible empty rich textbox by a fresh control reference. | Browse in assistant tabs |
| `outline_page` | Headings, landmarks, dialogs, forms and tables with references. Optional name filter. | Selected page or site interaction |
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
