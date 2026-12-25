# Architecture

## Space windows and account contexts

A Chromium profile owns cookies, storage, credentials, extensions and navigation sessions. Each space maps to one profile. The workspace controller presents one regular Space window by default. A second view can show the same Space or another Space. The other windows stay parked. Switching a space presents the appropriate existing browser. A tab keeps its original profile for its entire life. When opening a link in another profile, the destination creates a new navigation with its own sign-ins. These rules keep native extension popups and credential prompts attached to their original owner. [Workspace controller](../personal/workspace.cc) · [External link routing](../personal/external_link_preview.cc)

Two windows of one Space share the sidebar order and can select different tabs. A live tab belongs to one native strip at a time. Selecting an ordinary background tab in the other window moves the live tab, preserving edits. Selecting an eligible page already visible in the other window creates a temporary second view. Pages that cannot be copied, including split pairs and assistant tabs, stay in their original window. Before a window closes, Dandy returns its tabs to the surviving view. Local session restore combines a saved pair into one window. [Try the two-window workflow](BETA_13.md#two-windows-in-one-space).

A research space can use work sign-ins while retaining its own tabs.

```mermaid
flowchart LR
    Work["Work space"] --> WorkProfile["Work profile"]
    Research["Research space"] -->|shares accounts| WorkProfile
    Personal["Personal space"] --> PersonalProfile["Personal profile"]
    WorkProfile --> WorkData["Work cookies, credentials and extensions"]
    PersonalProfile --> PersonalData["Personal cookies, credentials and extensions"]
```

The cost is that parked windows still have live state. Delayed commands must check that their original browser, space, tab and document are still valid. Reopening a saved tab can reuse its durable ID while creating a new WebContents. An old pending command must not act on that replacement.

## Sidebar and storage

Folders, order, saved addresses and stable IDs are organization metadata in profile preferences, scoped to each space. A closed saved page can be reopened without retaining a copy of Chromium's browsing session. Splits use Chromium's native tab pair and sizing; the sidebar presents that pair as one row. [Organization model](../personal/organization_model.cc) · [Persistence](../personal/organization_prefs.cc) · [Saved pages](../personal/saved_pages.cc) · [Split views](../personal/split_view.cc)

The GitHub folder is a dedicated provider. It requests search pages using the owning regular profile and parses the returned results. Review, assignment and author queries, caching and expiry live together. GitHub can change its markup, and a user's organization policy can affect the results. [GitHub folder](../personal/github_folder.cc)

## Assistant access

The local MCP adapter translates tool calls into requests to the browser over a Unix socket. The browser checks the host grant, space and selected page, extracts bounded structured results, and revalidates control references before dispatch. Pairing has a seven-day lifetime. Reading and acting have different permissions; link and button grants are bound to an origin. Chromium keeps the underlying cookie store and password manager. The relevant host may receive what it reads. [Pairing](../personal/model_pairing.cc) · [Page tools](../personal/model_page_tools.cc) · [Adapter](../scripts/model_bridge_mcp.py) · [Privacy](PRIVACY_AND_DATA.md)

## Maintaining an upstream fork

The repository contains the owned browser sources, a lockfile and patches. The build tool fetches pinned Chromium and depot_tools, verifies source revisions, applies ordered hooks and installs the overlay. Release staging requires recorded build provenance and checks the app identity and required resources. Changing the Chromium pin requires a patch replay, updated dependency inputs and another native acceptance run. [Build](BUILD.md) · [Distribution](DISTRIBUTION.md)

## Shared views and assistant settings

Two regular windows can share one Space. Inactive pages move between native tab strips. A temporary second view shares the original sidebar ID, with independent scroll and form state. Navigation to a different URL makes it a separate tab. Explicit copies always have their own IDs. The local tab finder searches one Space, while address suggestions use Chromium’s profile providers.

The installed MCP connector searches packaged guides locally. The browser validates each settings request against the paired host, Space, expiry and access level. Only Space presentation and PR organization have setters. A bounded per-grant history supports conditional undo. Page tools cannot grant settings access.

## Local phishing checks

One function chooses between the list compiled into the app and a signed update. Updates are switched off until a server and keys are pinned. The navigation check and the Settings row both call it. Lookups read memory only. The chooser and file reader use the standard library alone, so the offline suite runs the production code. [List choice](../personal/site_protection_list.cc) · [Navigation check](../personal/site_protection.cc) · [Update choice and schedule](../personal/site_protection_updates.cc) · [Design and update format](SITE_PROTECTION.md)
