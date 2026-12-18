# C91 website-agent benchmark

For the later signed-in comparison, see [Work portal results](WORK_PORTAL_COMPARISON.md).

This benchmark asks two different questions. How much context does it take to retrieve a specified piece of evidence? Can a real agent figure out which tools to use and complete a task? The first experiment uses deterministic queries. The second gives Codex CLI and Claude Code ordinary-language requests and scores the final answer.

[Per-site measurements, HTML hashes and agent usage](../experiments/results/website-agent-c91.json) · [Public site and task manifest](../experiments/page-corpus.json) · [Client setup](MODEL_CLIENT_SETUP.md)

## Twenty public sites

Each row below covers twenty attempted sites. Matched sites are those on which all three methods found the expected evidence in that run. The last three columns are medians across that common set. Tool tokens include the request name, arguments and visible text result across all calls needed for the task. Wire tokens include the complete MCP result, including the native adapter's repeated structured result. Query time excludes browser startup, first consent and page navigation.

| Mode | Method | Successful tasks | Matched sites | Tool tokens | Wire tokens | Query ms |
|---|---|---:|---:|---:|---:|---:|
| Replay | C91 | 15/20 | 14 | 82 | 174 | 13 |
| Replay | DevTools snapshot | 15/20 | 14 | 4,208 | 4,506 | 26 |
| Replay | DevTools targeted script | 14/20 | 14 | 204 | 221 | 3,108 |
| Live | C91 | 15/20 | 9 | 100 | 221 | 25 |
| Live | DevTools snapshot | 11/20 | 9 | 7,173 | 7,502 | 36 |
| Live | DevTools targeted script | 9/20 | 9 | 143 | 159 | 209 |

The desktop browser was built from Chromium 158.0.8127.37 for Apple silicon. The two DevTools methods used the official Chrome DevTools MCP 1.15.0 server. We measured the external tools on C91 revision 1 and reran the native tools on revision 2 after adding whole-page text and table search. Both builds use the same pinned Chromium revision. One method read the full accessibility snapshot. A stronger alternative ran a reusable, task-specific DOM query and returned only selected evidence. The latter includes the script text in its token count. Timing includes the server's own waiting and serialization. Queries ran in a fixed order. Tool token estimates use tiktoken 0.9.0 and o200k_base. They do not represent an API invoice. [DevTools tool reference](https://github.com/ChromeDevTools/chrome-devtools-mcp/blob/main/docs/tool-reference.md)

**Replay** serves the same anonymous HTML bytes to both browsers on loopback. A content policy disables scripts, external resources and form submission. Each fetched document has a SHA-256 digest. **Live** grants the native tool fresh access to each HTTPS page and navigates a separate anonymous DevTools session to the same URL. Live sessions can receive different markup, redirects, consent pages or service challenges. A missing result stays in the denominator. Third-party HTML and user profiles are excluded from the repository.

The table shows C91 / DevTools snapshot / targeted script. A check means the scorer found the expected label, nearby excerpt or row value. A miss means the expected evidence was absent from that method's output. A successful control lookup does not establish that clicking the control would complete a workflow.

| Website | Task | Replay | Live |
|---|---|---|---|
| [python](https://docs.python.org/3/tutorial/index.html) | control | ✓ / ✓ / ✓ | ✓ / ✓ / ✓ |
| [w3c](https://www.w3.org/WAI/tutorials/) | control | ✓ / ✓ / ✓ | miss / miss / miss |
| [wikipedia](https://en.wikipedia.org/wiki/Browser_engine) | control | ✓ / ✓ / ✓ | ✓ / ✓ / ✓ |
| [hackernews](https://news.ycombinator.com/) | control | ✓ / ✓ / ✓ | ✓ / ✓ / ✓ |
| [pypi](https://pypi.org/) | control | ✓ / ✓ / ✓ | miss / miss / miss |
| [github](https://github.com/login) | control | ✓ / ✓ / ✓ | ✓ / ✓ / ✓ |
| [mozilla](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/Array/map) | section | ✓ / ✓ / ✓ | ✓ / ✓ / ✓ |
| [npm](https://www.npmjs.com/) | control | n/a / n/a / n/a | ✓ / error / error |
| [govuk](https://www.gov.uk/browse/driving) | control | ✓ / ✓ / ✓ | ✓ / load error / load error |
| [books](https://books.toscrape.com/catalogue/a-light-in-the-attic_1000/index.html) | table | ✓ / ✓ / ✓ | ✓ / load error / load error |
| [httpbin](https://httpbin.org/forms/post) | control | ✓ / ✓ / ✓ | ✓ / load error / load error |
| [postgres](https://www.postgresql.org/docs/current/datatype-boolean.html) | table | ✓ / ✓ / miss | ✓ / ✓ / miss |
| [rust](https://doc.rust-lang.org/book/ch01-01-installation.html) | section | ✓ / ✓ / ✓ | ✓ / ✓ / ✓ |
| [ietf](https://www.rfc-editor.org/rfc/rfc9110.html) | control | ✓ / ✓ / ✓ | ✓ / ✓ / ✓ |
| [gnu-es](https://www.gnu.org/home.es.html) | control | ✓ / ✓ / ✓ | load error / error / miss |
| [service-fr](https://www.service-public.gouv.fr/) | control | miss / miss / miss | miss / miss / miss |
| [debian-de](https://www.debian.org/index.de.html) | control | miss / miss / miss | miss / miss / miss |
| [example](https://example.org/) | absent | ✓ / ✓ / ✓ | ✓ / ✓ / ✓ |
| [quotes](https://quotes.toscrape.com/js/) | section | miss / miss / miss | ✓ / ✓ / ✓ |
| [archive](https://archive.org/) | control | miss / miss / miss | ✓ / ✓ / miss |

Five replay cases did not produce the requested evidence in C91. The npm fetch returned HTTP 403. Service Public served a maintenance page. Debian used the queried German word in a paragraph below a differently named support link. Quotes to Scrape generated its quotes in JavaScript, which replay disables. The archived Internet Archive HTML contained zero anchor tags before scripts ran. We kept all five in the denominator because a real user still needs an answer in each case. The live run exercises script-rendered content separately.

## Playwright MCP

Playwright MCP 0.0.86 offers a built-in accessibility search that returns matching nodes, references and nearby context. We measured both this search and its full snapshot on the same corpus and Chromium build. Search used the control label, row key or section name from the task. Login queries used a case-insensitive expression covering English spelling variants. Public replay digests match across browsers. Each row compares context size on the subset where C91 and that particular Playwright method both succeeded. The three-way comparison above uses a different matched set. [Microsoft Playwright MCP](https://github.com/microsoft/playwright-mcp)

| Mode | Playwright operation | Successful tasks | Matched with C91 | C91 tool tokens | Playwright tool tokens | Playwright query ms |
|---|---|---:|---:|---:|---:|---:|
| Replay | find | 14/20 | 14 | 82 | 435 | 36 |
| Replay | snapshot | 15/20 | 15 | 83 | 4,440 | 17 |
| Live | find | 14/20 | 12 | 72 | 372 | 40 |
| Live | snapshot | 16/20 | 14 | 73 | 4,394 | 17 |

## Actual Codex and Claude sessions

Each host used each interface on five questions about public replay pages. The questions covered book inventory, a Python subsection number, a Rust command, a database storage size, and a Spanish navigation label. The expected answer stayed in the scorer. Each host also ran two rounds of two fictional tasks. One required choosing the right depot table. The other required expanding the customer menu, ignoring a similar carrier link and reading a random marker at the customer destination. The server checked the actual navigation. Each session had its own disposable profile. The public-page tasks were read-only; the synthetic navigation allowed form-free actions.

| Host | Interface | Public questions | Synthetic tasks | Median calls on successes | Median seconds on successes | Median host input tokens on successes |
|---|---|---:|---:|---:|---:|---:|
| Codex | native | 5/5 | 4/4 | 1 | 11.3 | 69,212 |
| Codex | devtools | 5/5 | 4/4 | 1 | 13.6 | 76,528 |
| Claude | native | 5/5 | 4/4 | 3 | 12.3 | 14,190 |
| Claude | devtools | 5/5 | 4/4 | 3 | 9.8 | 30,373 |

Both interfaces completed all 18 trials across the two hosts. Codex used the new whole-page lookup in eight of nine C91 trials and Claude used it in seven of nine. Codex used a median of one call with the final native tools, down from two on the revision 1 native pilot. Claude used three on both revisions. In this sample Codex finished sooner with the native tools, while Claude finished sooner with DevTools. Host input was lower with C91 for both. No invoices were measured.

The host totals include prompts, tool definitions, conversation history and caches. Codex reports aggregate input including cache hits. For Claude the table adds its input, cache-read and cache-creation buckets. The raw per-host breakdown is in the receipt. These totals are comparable within a host, and even there session caching and model choices can dominate a small task. The fixtures use the installed clients' configured models. CLI versions were Codex 0.154.0 and Claude Code 2.1.341. The second synthetic round reversed the host order. The two interfaces ran in separate sessions. Revision 1 pilot runs are recorded separately and excluded from the final scores.

## Interpretation

On identical replay pages, C91 found the requested evidence in 15 of 20 attempts, matching both full-snapshot methods. On their 15 common successes, C91 used a median of 83 tool tokens and the DevTools snapshot used 4,582. The more relevant comparison for a targeted lookup is Playwright’s built-in search. On their 14 common successes, C91 used 82 tokens and Playwright search used 435. The median per-task reduction on those 14 was 80%. The native table search also reduced each public table task from two calls to one in both live and replay runs.

The live success counts were C91 15, Playwright snapshot 16, Playwright search 14, DevTools snapshot 11 and targeted DevTools script 9. Service responses and navigation failures differed across fresh browser sessions. These results favor narrower output for known questions and show why a full snapshot still matters for discovery.

The corpus deliberately mixes login discovery, headings, tables, multilingual labels, client-rendered pages and an expected absence. It does not sample the web at random. The deterministic task supplies the query, role or section to the runner. The hosted trials have two clients and few repetitions. This supports a bounded claim about the tested workflows. It gives no estimate of success on arbitrary websites, total token savings across everyday sessions or fleet-wide latency. Full snapshots remain valuable when the agent needs to see an unfamiliar page in one step. Explicitly scoped DOM scripts can also be competitive when the caller already knows the structure.

Embedded frames, canvas-only controls, third-party SSO and credential entry remain outside the structured page tools. No actual customer account, checkout or payment was used. A grant can follow same-origin navigation in the selected tab. A cross-origin redirect requires the user to open a new grant. For the differences between page reading and site interaction, see [the capability table](MODEL_CLIENT_SETUP.md).

## Reproduce

1. Build `chrome` and `workspace_browser_tests` in the development output. From a fresh clone the drivers use `.chromium/src/out/Personal`. For another checkout, set `CHROMIUM_WORKSPACE` to the same absolute path used for the build. A custom test output can be selected with `PERSONAL_CHROMIUM_TEST_OUT`. Use a macOS testing window for the native test process. The native browser harness and disposable headless launches use mock keychain storage. Everyday profiles keep their normal macOS storage.
2. With Python 3.11+ and Node.js 24 with npm, install the comparison tools into the ignored build directory. Default runs reuse downloaded HTML and may need network access on the first run to fill the cache.

```sh
python3 -m venv .build/page-map-metrics
.build/page-map-metrics/bin/pip install tiktoken==0.9.0
npm install --prefix .build/agent-corpus-deps chrome-devtools-mcp@1.15.0
npm install --prefix .build/agent-playwright-deps @playwright/mcp@0.0.86
```

3. Run each mode separately. Replay HTML is cached under `.build/agent-corpus-cache`. If a source changes, its digest changes. Live runs require network access.

```sh
.build/page-map-metrics/bin/python experiments/website-corpus.py --results .build/replay.json
.build/page-map-metrics/bin/python experiments/website-corpus.py --live --results .build/live.json
.build/page-map-metrics/bin/python experiments/website-playwright.py --results .build/pw-replay.json
.build/page-map-metrics/bin/python experiments/website-playwright.py --live --results .build/pw-live.json
```

4. With the authenticated Codex and Claude CLIs available locally, run the hosted trials. They send the task and returned public or fictional page evidence to the selected host.

```sh
python3 experiments/website-host-trial.py --tasks lookup navigation books python rust postgres gnu-es --results .build/hosts-a.json
python3 experiments/website-host-trial.py --hosts claude codex --methods devtools native --tasks navigation lookup --results .build/hosts-b.json
```

The paired flight-search check starts with a blank page, registers a disposable host through Settings, and gives the assistant a local URL, two airports and a date. The fixture returns its randomized quote code only when the submitted values match. Run `python3 experiments/website-host-trial.py --methods paired --tasks flights --hosts codex claude` with the test output and paired bundle for the same build. This test uses an ordinary HTML form and never books travel.
