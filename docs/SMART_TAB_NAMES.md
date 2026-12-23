# Smart tab names

In a development build, open **…** next to the Space name and choose **Turn on smart tab names**. A brief message confirms the setting. A small diamond appears beside a smart name when the tab is selected, hovered or keyboard-focused. Hover for the original title. Right-click **Use original title** to revert the current page or **Use smart name** to switch back. The override ends on a new document or URL. Double-click to give it a permanent name of your own. Use the same menu to turn suggestions off. The setting starts off independently in each Space.

Dandy looks for the part that distinguishes tabs at a glance. For example, five database reference pages all began with “PostgreSQL: Documentation”. The sidebar can show **SELECT · PostgreSQL** and **UPDATE · PostgreSQL**. A ticket number near the end of a long heading can move to the front.

The feature runs locally with no account, API key, model or additional network request. It only changes the sidebar presentation of live tabs, including split rows. Saved names win. Page titles, URLs, history, bookmarks, the GitHub feed and the order of tabs stay intact.

## How it works

[SmartTabNames](../personal/smart_tab_names.cc) observes the active tab and waits 350 ms after activation, navigation, title changes or a completed load. It examines the main document's title, address and up to eight candidate level-one headings in an isolated world. The rules skip forms, editable headings, hidden elements and common navigation labels. Private browsing, internal pages, error documents and non-HTML content are excluded.

The suggestion lives with its document. Results from an old document, URL or title are discarded. The setting survives restart, while suggestions are recomputed as pages become active. Dormant tabs are never loaded to get a suggestion. An app that changes a heading without changing its title or URL may retain the previous suggestion until you return to the tab. Page headings can contain sensitive text and may become visible during screen sharing.

## Sidebar comparison, December 22, 2026

The test asked whether a target word or identifier was visible before truncation. It used a 160-point text area, a 14-point macOS system font and an ellipsis. The exact space available in Dandy depends on nesting, split panes and window size.

| Public pages (202 across 48 hostnames) | Original | Local | Claude Haiku |
| --- | ---: | ---: | ---: |
| Target visible | 180 | 192 | 194 |
| Whole name fits | 67 | 131 | 179 |
| Same visible text as another tab on that host | 9 | 0 | 0 |
| Target within the first 24 characters | 183 | 194 | 199 |

Local rules gained 12 visible targets and lost none relative to the original titles in this sample. Claude gained six and lost four compared with local. AI was particularly useful on long titles such as “Apply for your first provisional driving licence”, which it reduced to “First driving licence”. On the museum page titled “Space”, it added the museum name before the subject and pushed the target out of view.

The first 137 pages informed rule changes. On 65 subsequent pages from 17 new hosts, the initial local rules and AI each showed 60 targets, compared with 57 for the originals. We then fixed a generic search heading obscuring the destination of a hotel listing. The revised local result was 61. Two incorrect city cues were corrected from the actual page destinations before model comparison. The table above reports the final replay, including the pages used for iteration.

A separate synthetic test used nine families of 100 tabs with similar names, including tickets, orders and flights. Original titles showed 175 of 900 IDs, local showed 900, and Claude showed 891. Moving long trailing record IDs forward recovered 25 local misses. The artificial headings always contained the correct ID. These cases measure truncation and rule behavior, and do not estimate performance on signed-in sites.

**Limits.** Of 262 requested public pages, 208 returned usable HTTP responses. Four challenge pages and two empty titles were excluded. The sample includes programming references, travel, shopping, museums, public services and multiple languages. Static HTML replay omits client-side rendering and external styles. A matching cue can be ambiguous, and a synonym can miss. Neither metric measures how quickly a person finds a tab. A two-page difference is weak evidence for adding a hosted model.

## Reproduce the comparison

Use macOS with Python 3.10+, Swift, Node and Puppeteer Core. Start at the repository root. Set DANDY_EXE to a disposable build's executable and PUPPETEER_JS to the absolute path of Puppeteer Core's JS entry point. Run in a fresh, private directory. The [development](../experiments/tab_names/sites.txt) and [second](../experiments/tab_names/holdout.txt) lists specify public URLs and cues. Network availability and page contents will vary.

```sh
bench=experiments/tab_names
run=$(mktemp -d)
mkdir -p "$run/home"
python3 "$bench/download.py" "$run/html"
python3 "$bench/download.py" "$run/holdout/html" --holdout
HOME="$run/home" CFFIXED_USER_HOME="$run/home" node "$bench/replay.mjs" "$run" "$DANDY_EXE" "$PUPPETEER_JS"
HOME="$run/home" CFFIXED_USER_HOME="$run/home" node "$bench/replay.mjs" "$run/holdout" "$DANDY_EXE" "$PUPPETEER_JS" --holdout
```

The replay checks capture hashes and runs the exact production expression in headless Chromium with a disposable profile. The reported replay used a copy of signed Beta 5 as the renderer. Native tests run against the new build. The local-only steps end here.

The following optional benchmark uses a signed-in Claude CLI and consumes model quota. Only run on the provided anonymous sample and synthetic fixtures. It transmits batches of up to 30 hostnames, page titles and eligible headings. It withholds target words, local suggestions, full URLs and HTML. No agent tools are enabled. Batches use a fixed shuffle. Malformed responses are retried, and the scorer checks input hashes against the replay. The browser never invokes this script.

```sh
python3 "$bench/compare_ai.py" "$run" --send-public-sample
python3 "$bench/compare_ai.py" "$run/holdout" --holdout --send-public-sample
python3 "$bench/compare_ai.py" "$run" --stress --send-public-sample
swiftc "$bench/measure.swift" -o "$run/measure"
python3 "$bench/score.py" "$run" --inspect
```

See [aggregated measurements](../experiments/results/tab-names-159.json). Estimated USD values are the CLI's list-price estimates for accepted batches only. They exclude discarded runs and retries. They are neither invoices nor estimates for one-call-per-tab deployments. Keep captures and model replies outside the repository.
