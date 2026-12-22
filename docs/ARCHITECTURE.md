# Architecture

## One window, multiple account contexts

A Chromium profile owns cookies, storage, credentials, extensions and navigation sessions. Each space maps to one profile. The workspace controller presents one regular native browser at a time and parks the others. Switching a space presents the appropriate existing browser. A tab keeps its original profile for its entire life. When opening a link in another profile, the destination creates a new navigation with its own sign-ins. These rules keep native extension popups and credential prompts attached to their original owner. [Workspace controller](../personal/workspace.cc) · [External link routing](../personal/external_link_preview.cc)

For example, a research space can use work sign-ins while retaining its own tabs:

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
