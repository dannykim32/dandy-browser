# Four browser agents on unfamiliar sites

December 17, 2026 · Apple Silicon · [Prompts, answers and trial data](../experiments/results/live-workflows-159.json) · [Earlier signed-in portal](WORK_PORTAL_COMPARISON.md)

In the initial comparison Dandy exchanged the least browser text among the working text integrations and missed one task. BrowserOS with a compatibility workaround used the fewest total session tokens among the integrations that completed the tasks and reported usage. A [Dandy-only retest](#dandy-retest) completed all 12 tasks after changes informed by this comparison.

## What counted

Each fresh chat got four independent tasks, one per tab. The three rounds rotated the starting task and changed the table and calculator inputs. These sites were new to this comparison. The same sites recur across rounds, and a model may know them already.

- Follow CREATE INDEX from [SQLite's language reference](https://www.sqlite.org/lang.html) and identify both the schema format and the release that made it the default.
- Follow Example 2 on [The Internet](https://the-internet.herokuapp.com/dynamic_loading), press Start and read text that appears after a delay.
- Filter the [DataTables Ajax example](https://datatables.net/examples/core/ajax/simple.html) using the table search and report the count, highest paid employee and salary.
- Find the requested row among similar forms in [Calculator.net](https://www.calculator.net/percent-calculator.html), enter both inputs and submit it.

We fixed the prompts and scoring rules before the first run. Credit required the right answer, evidence of the requested browser actions and a result tab left open. We checked navigation, rendered text, filter values and rows, and calculator parameters and result. We reviewed the sidebar separately using its visible action history and tabs. A guessed wait target alone earned no credit. In all three agent-browser runs the agent waited for a familiar string, then read the rendered result independently.

## Initial results

Each numeric column after the score is a median per four-task chat, including incomplete runs. Browser text counts tool arguments and replies with o200k_base. Session usage sums Claude Code input, cache creation, cache reads and output. They are different measures and neither is a bill.

| Integration | Verified tasks | Browser calls | Browser text tokens | Session tokens |
| --- | ---: | ---: | ---: | ---: |
| Dandy local preview | 11/12 | 25 | 5,234 | 743,014 |
| agent-browser | 12/12 | 22 | 20,159 | 1,180,187 |
| BrowserOS neo direct | 0/12 | 14 | 1,365 | 314,856 |
| BrowserOS neo with text relay | 12/12 | 20 | 16,256 | 437,846 |
| Claude in Chrome sidebar | 12/12 | — | — | — |

Even if we restrict the text comparison to rounds one and two, where the working integrations all finished, Dandy exchanged 9,965 tokens across those chats versus 39,000 for agent-browser and 31,445 for BrowserOS with the relay. That is about 74% and 68% less text respectively. Dandy used 53 calls in those two chats, the same as agent-browser and 13 more than the relay. Smaller replies alone did not minimize session usage.

### Where the integrations struggled

**Dandy.** In round three the model claimed all four tasks were done, then marked WAIT as unstarted. The trace and final tabs confirm it never opened the site. This was a planning miss. It had completed that task twice before. Separately, in rounds one and three the first read after submitting the calculator returned a stale reference. Both recovered. In two chats the model described choosing unlabeled fields by position.

**BrowserOS.** In three direct HTTP MCP chats, the agent opened all four sites but reported unknown answers. The Claude Code transcripts contained lengths and other metadata where page text was needed. A separate client reading the local server saw page text in `content` and metadata in `structuredContent`. We repeated all three rounds with a local stdio relay forwarding tool names and arguments to the same server, omitting `outputSchema` from tool listings and `structuredContent` from replies, preserving the text blocks. All twelve tasks then passed. This isolates a compatibility problem in the tested combination. The direct and adapted results must stay separate. The relay is a diagnostic, outside Dandy.

**agent-browser.** Each round had one failed tool attempt, including two misses selecting the SQLite link. All three recovered and the agent verified the rendered text even when it anticipated the delayed result.

**Claude in Chrome.** We used extension 1.0.118 with Sonnet 5.5 Medium in three new sidebar chats. The isolated CLI attempt stopped before opening a page due to local client instructions. The sidebar displayed 36, 31 and 23 actions and also showed a failed click placeholder in round three. In round one it used screenshots and coordinate clicks after link clicks failed, despite the text instruction. We count the verified outcomes separately from the text-only comparison. Its action labels and hidden usage do not support an MCP call count or token comparison.

## Repeating the comparison

Use the exact prompts in the linked data, one fresh chat per round. Save the original result tabs for verification before clearing them. For the command-line runs we used Claude Code 2.1.352 with Sonnet 5.5, a single MCP integration, at most 32 turns and 270 seconds per chat. Shell, file tools, web search and direct fetch were disabled. Only browser MCP actions counted as browser calls. The third relay chat also loaded the BrowserOS skill. We excluded a setup attempt that routed a Chrome request to BrowserOS and the overlapping BrowserOS attempt. No scored model miss was replaced.

Dandy 159.0.8154.108 used the local preview with assistant tabs and the opening preview from aba50d9. The signed download predates that change. agent-browser 0.45.1 used Chrome 159.0.8154.113. Both started fresh headless profiles each round. BrowserOS neo 0.52.1.1 used Chromium 155.0.8318.26 and server 0.0.104 in a reused disposable headless profile with the previous task tabs closed. The Chrome sidebar ran visibly in a separate disposable profile. Elapsed seconds in the data cover the Claude Code process, excluding browser startup. Network conditions, parallel work, caching and different host contexts make small timing differences hard to interpret.

For an individual Claude Code stream-JSON file, install tiktoken and run `python3 experiments/work-portal-score.py RUN.jsonl --metrics-only`. Compare each answer to the expected values and the final browser state separately. The scorer never infers success from a model's claim of completion. Keep raw logs private. Live pages can change. The sites required no accounts, so these trials do not measure Work and Personal separation or signed-in reliability.

## Findings from the initial comparison

1. Check that every requested task has browser evidence before reporting completion. Distinguish skipped tasks from failed interactions.
2. After a submission, let a read wait briefly for the new document and return fresh evidence. Keep rejecting stale actions and never replay a submission automatically.
3. Expose nearby form labels or row context when identical inputs have no accessible names. Retest with new tasks and measure full session usage alongside reply size.

## Dandy retest

We reran the same three prompts twice with the same model and scoring rules. We checked the answers against the tabs again. These are regression runs on familiar tasks after inspecting failures. We did not rerun competitors. The changes are in the local preview, outside the signed download.

| Dandy build | Verified | Tool errors across three chats | Median calls | Median browser text tokens | Median session tokens | Median elapsed |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Initial | 11/12 | 2 | 25 | 5,234 | 743,014 | 36.9 s |
| First revision | 12/12 | 2 | 29 | 6,001 | 910,912 | 50.4 s |
| Revised connector and browser | 12/12 | 0 | 21 | 3,972 | 694,185 | 45.0 s |

The first revision tracked unopened tasks, added context to unnamed inputs and let the model request a text observation after an action. It cost more calls. Seven of 16 observations were unavailable. A navigation could begin while the browser was capturing the page, and searching for a submit button could invalidate field references. The calculator also placed its button in a different cell from its inputs.

The revised browser recognizes navigation during capture, keeps a bounded set of references within the same document, checks each control again before acting and uses static text from the same form row. The installed connector can return matching controls directly on open. It retries only a fresh text query when waiting. A click or fill is dispatched once. All three chats used a four-task plan, 11 of 12 opens used targeted search and all 15 combined actions returned matching text. A match can still be incomplete. For example, the model sometimes received the heading alone and needed another read for the answer.

Across the first two rounds, where both the initial and revised builds finished all tasks, calls fell from 53 to 42, browser text from 9,965 to 6,779 tokens and total session usage from 1,519,129 to 1,220,589 tokens. Elapsed time rose from 93.2 to 110.6 seconds. Fewer model calls can still involve multiple internal browser queries. The sample is small and does not establish a speed improvement. The [next comparison](SIGNED_IN_COMPARISON.md) uses four new sites and two signed-in demo accounts.
