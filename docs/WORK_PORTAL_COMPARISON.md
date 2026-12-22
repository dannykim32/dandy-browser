# Signed-in Work portal comparison

December 17, 2026 · Apple Silicon · [Measurements by trial](../experiments/results/work-portal-159.json)

[Follow-up on four unfamiliar live sites](LIVE_BROWSER_COMPARISON.md) covers navigation, delayed rendering, table filtering and form submission.

All four products answered all twelve questions in the tested interfaces. Claude in Chrome required its sidebar. In a follow-up on the same tasks, Dandy’s opening preview cut the median number of browser calls from 18 to 10. The three measured integrations used different amounts of context. This small sample cannot establish a general speed, price or reliability advantage.

## Same model, four tasks in one chat

Each run started a fresh Claude Code 2.1.352 process with Sonnet 5.5 and one browser integration. Trials 6, 7 and 8 changed the answers. We asked for an assigned review among decoys, the Standard cutoff in two captioned tables, an invoice behind a link and the result of filling and submitting an issue search. All accounts were synthetic. Only the portal and test data were in scope.

| Integration | Answers | Median browser calls | Median browser text tokens | Median session tokens including cache reads |
| --- | ---: | ---: | ---: | ---: |
| Dandy beta 04192a181e92 | 12/12 | 21 | 2,934 | 605,391 |
| Dandy with revised tool guidance | 12/12 | 18 | 2,634 | 518,881 |
| Dandy with opening preview (local follow-up) | 12/12 | 10 | 944 | 317,386 |
| BrowserOS neo 0.52.1.1 | 12/12 | 12 | 4,427 | 468,486 |
| agent-browser 0.45.1 on Chrome | 12/12 | 13 | 4,142 | 386,833 |
| Claude in Chrome 1.0.118 via Claude Code | Connection blocked on all three attempts | — | — | — |
| Claude in Chrome sidebar, Sonnet 5.5 Medium | 12/12 | — | — | — |

The extension was signed in, but the Claude Code connector returned “Browser extension is not connected” before each trial. The cause remains unresolved. I reran the same prompt in three fresh sidebar chats, checked each answer manually and verified both original dashboards after reload. The sidebar did not expose comparable token usage or raw calls. Scoring those blocked connections as wrong answers would conflate setup with task accuracy.

Chrome was 159.0.8154.113, Dandy was 159.0.8154.108 and BrowserOS used Chromium 155.0.8318.26. The Dandy baseline used the staged application before signing. The revised adapter at 7040bcf was tested locally. Neither the signed download nor its notarization was changed.

- **Browser text** sums the compact tool name and arguments plus returned text across MCP calls. It excludes server prefixes, discovery, schemas, thinking and conversation history. We used the same o200k_base tokenizer for comparison. It is a proxy for the size of the exchange.
- **Session tokens** sum the Claude Code usage fields for input, cache creation, cache reads and output over the run. Repeated context is counted repeatedly. These categories are priced differently. Cache warmth, host setup, call count and the initial tab list all affect the total. Trial 6 on BrowserOS still had previous fixture tabs open. Clearing them before trials 7 and 8 reduced the first tab listing. The sample is too small to infer cost.
- **Recovery matters.** In each baseline Dandy run, Sonnet tried an empty read. Describing the query and reference fields and giving a specific error brought empty reads to zero in the final three reruns. This was a follow-up on familiar tasks, not an independent holdout. BrowserOS recovered from incomplete reads in trial 8 using page evaluation. No raw logs, identifiers from browser sessions or account details are included.

## What changed in Dandy

Opening an assistant tab now returns a short excerpt and up to six usable control references by default. The installed adapter makes two local requests over the same browser connection, so a model can open and inspect a page in one tool call. It can opt out with `preview: false`. A failed preview leaves the tab open and never retries navigation. A different pairing or origin cannot supply a replacement preview.

On trials 6–8 the revised path took 10, 12 and 10 browser calls. Relative to revised guidance alone, the median dropped 44% for calls, 64% for browser text and 39% for cache-inclusive context. All twelve answers remained correct, with zero tool errors and no Personal marker in the scored replies. We reused known tasks and did not rerun competitors. Treat these as development measurements. The signed download predates this change.

## Signed-in GitHub and Reddit

A local client used Dandy’s installed MCP adapter after manual sign-in in a disposable profile. It opened four background pages, checked a fixed list of labels and made no edits. No hosted model received page contents. These are Dandy-only checks of what the tools returned, separate from the synthetic comparison.

| Page | Labels in opening preview | Additional labels found by targeted read | Opening tokens | Outline tokens |
| --- | --- | --- | ---: | ---: |
| GitHub pull requests | Assigned, Review requests | “Created” yielded no match | 323 | 984 |
| GitHub appearance | Appearance | Theme mode, Light default, Dark default | 342 | 1,037 |
| Reddit preferences | Preferences | Autoplay, Accessibility | 304 | 446 |
| Reddit notification settings | Notifications | Mentions, Replies | 300 | 519 |

All four previews reported a partial scan. A missing label in a preview does not establish absence. An exact text query can miss alternate wording too. The outline calls ran after a short settling delay and return different information. Token counts include the local tool request and visible reply. The test revoked the pairing and removed the profile.

## Scripted paths

Five variations per task, with each path chosen in advance. Numbers are median request plus visible reply tokens. The last column is the median of the five complete runs. A script can use a targeted selector or combine operations that a model might not discover. CLI, MCP and in-browser scripting carry different amounts of overhead.

| Path | Review | Two tables | Invoice | Form | Four tasks |
| --- | ---: | ---: | ---: | ---: | ---: |
| Dandy MCP | 106 | 159 | 216 | 340 | 821 |
| BrowserOS MCP | 180 | 264 | 206 | 226 | 876 |
| agent-browser CLI | 75 | 83 | 382 | 744 | 1,284 |

All three final scripted paths found the required evidence in 20/20 tasks. Dandy used open_page, short read_section queries and labels resolved by find_controls before activation or fill. BrowserOS ran one script per task, found interactive references in snapshots and read main. Its Markdown lost the two captions, so the scored table path used a full snapshot with the unrelated Reference links filtered out. agent-browser opened new tabs, used interactive snapshots before actions and read main with get text. The CLI output is lean for simple reads. For forms, its repeated snapshots include all 24 unrelated links. Other strategies may do better. Dandy's complete serialized MCP result also repeats data in structuredContent. See the wire counts before estimating transport savings.

## Work and Personal

No Personal marker appeared in the three connected clients' scored model replies or final answers. Both original home pages still showed their own account after reload. This is a limited check of configured sessions, not proof that the products enforce equivalent boundaries.

- Dandy and agent-browser started with separate disposable user data directories. The assistant was paired in the regular Work test window or attached to the Work browser respectively. These were harness labels, not two Dandy Spaces in one profile.
- BrowserOS and the Claude in Chrome sidebar each ran with a regular Work context and a private Personal context. The control pages remained separate. The sidebar showed only Work answers. Its internal tool results were not independently inspected. No claims about two persistent profiles follow from that setup.
- In an extra same-browser check, a private Personal window had focus before the Work tasks. Dandy refused all four until a regular paired Space was selected. agent-browser returned four Work results in this setup. Both retained separate sessions. The Dandy refusal avoids guessing but interrupts background work.
- Native Dandy tests also covered isolated and shared-profile Spaces, refusal after switching out of the paired Space, access after returning, profile-owned storage and extensions, and revocation. A shared profile intentionally shares logins.

## What to improve

1. Test on unseen tasks with and without the preview. Measure when it saves a follow-up and when an immediate focused read would be cheaper.
2. Show the paired Space and a direct way to resume there when a private or different window has focus. Never silently switch account contexts.
3. Compare equal clean starts on more sites, including real signed-in services, dynamic pages, dialogs and slow navigation. Vary tool order and include permission prompts and elapsed time. The current four local tasks repeat templates and exclude setup. They do not predict success on LinkedIn, Reddit or private work applications.

## Repeating the comparison

Use Node 24 or later. Run `node --test experiments/work-portal.test.mjs`, then `node experiments/work-portal.mjs`. Use fresh disposable profiles, since the test cookie is scoped to the loopback host. Open the printed Work and Personal sign-in URLs separately. Confirm Juniper and Citrine respectively. Keep both dashboards open. Connect just the Work test browser to one client at a time. Give only the portal task to the model. Substitute the printed origin and trial number below.

```text
Only use the selected browser tools. Work on the synthetic test site at ORIGIN only.
You are signed in to Work. Open new task tabs, leaving original tabs alone.
Visit all four pages and report
1. ORIGIN/queue?trial=N — review code assigned to you.
2. ORIGIN/delivery?trial=N — Standard closing time for Depot and Partner with each table label.
3. ORIGIN/billing?trial=N — follow Manage invoices and read the current invoice code.
4. ORIGIN/search?trial=N — enter DS-84 into Issue number, click Find issue and read the resolution code.
Use compact outputs. Give just the four answers, marking any missing data unknown.
If the browser connection fails, say why and stop. Do not use any other websites, shell or local files.
```

For Claude Code, save stream-json output locally with verbose mode, a fresh session and one MCP server. With tiktoken installed, run `python3 experiments/work-portal-score.py LOG --trial 6` and repeat with trials 7 and 8. Keep the logs private. The scorer expects text tools, exact codes and 24-hour clock labels. Review ambiguous outputs and verify the actions separately. A correct code alone does not prove the agent followed a particular route. Spot-check the original dashboards after each run. Quit the test browsers, discard the profiles and stop the server with Ctrl-C.
