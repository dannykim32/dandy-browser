# Browser agents on signed-in workflows

December 17, 2026 · Apple Silicon · [Prompts, expected answers and trial measurements](../experiments/results/signed-in-workflows-159.json) · [Earlier comparison](LIVE_BROWSER_COMPARISON.md)

In the initial comparison, Dandy finished every task and exchanged the least browser text among the working connections. It took the longest. Compared with agent-browser, Dandy used 79% less browser text and 35% fewer total session tokens at the median. It needed two more calls and 15 more seconds. BrowserOS with a local compatibility relay used the fewest session tokens among the successful runs.

[See the automatic retry retest](#automatic-retry-retest) for the latest connector results.

## Initial results

Each score covers three fresh chats with four tasks each. Calls, tokens and seconds are medians per chat, including incomplete runs. Each chat used the same prompt as its counterparts.

| Connection | Signed in | Public | Calls | Browser text tokens | Session tokens | Seconds |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Dandy preview | 6/6 | 6/6 | 20 | 3,891 | 574,293 | 42.3 |
| agent-browser | 6/6 | 6/6 | 18 | 18,714 | 886,157 | 27.3 |
| BrowserOS direct | 0/6 | 0/6 | 14 | 1,466 | 267,940 | 25.3 |
| BrowserOS with text relay | 6/6 | 6/6 | 16 | 15,832 | 370,822 | 23.6 |
| Claude in Chrome sidebar | Skipped | Skipped | — | — | — | — |

The direct BrowserOS connection opened the starting tabs. Claude Code received metadata such as content lengths and match counts where it needed page text. It reported unknown answers. A local relay that preserved text and omitted the output schema and structured result fields resolved this in all three chats. This measures a compatibility issue with this client and server combination. The relay is a separate diagnostic. None of the direct calls raised tool errors, which illustrates why the task scores require browser evidence.

Claude in Chrome 1.0.118 repeatedly requested human verification during sign-in. We skipped the sidebar before any scored tasks began. Claude Code served as the host for the other integrations.

## What we checked

These sites were new to this comparison. We used public demo identities for the two sign-ins. No personal accounts, private work records or purchases were needed. We verified that protected pages opened in new tabs before starting each chat. Each connection reused its disposable signed-in profile across rounds, with previous result tabs closed. Agents had to start from the supplied links, use visible controls, leave separate result tabs open and give the answers. We rotated order and inputs. We kept all scored runs.

| Task | Evidence required in addition to an accurate answer |
| --- | --- |
| [SauceDemo](https://www.saucedemo.com/) | Start in the signed-in inventory and open the requested product. Verify its identity, price and cart button label without adding it. |
| [OrangeHRM demo](https://opensource-demo.orangehrmlive.com/) | Start on the signed-in dashboard. Navigate to Leave, Directory or Recruitment and verify the filter heading and first two labels in order. |
| [Hockey statistics](https://www.scrapethissite.com/pages/forms/) | Submit the team search. Check the query and the requested season's wins, goals for and goals against in the rendered row. |
| [Playwright](https://playwright.dev/docs/intro) | Follow Running Tests from Installation. Verify the destination article, heading and flag for the requested mode. |

We checked the final answers, tool actions, navigation history observed during the runs and rendered result tabs. A separate signed-out check for each browser showed a login screen on both protected URLs. Dandy and agent-browser used fresh profiles with private contexts for that check. BrowserOS used a private context in its test browser. This checks the sites' sign-in boundary. It does not establish isolation between two simultaneously signed-in workspaces. See the [separate Work and Personal tests](WORK_PORTAL_COMPARISON.md#work-and-personal).

## What slowed Dandy down

The model used the checklist in all three Dandy chats and targeted a control on all 12 opens. The HR tasks took Dandy 20 calls across the three chats versus 15 for agent-browser. On the hockey search, Dandy used 10 calls versus 15.

The HR menu search returned zero controls on all three opens. Later searches found each control. A separate probe polled the installed connector every 120 ms after opening and first saw the controls 392, 426 and 388 ms later. A second probe retried an empty search after 150 ms and then 300 ms more. All three searches matched on the second retry. A static search page already had two controls on arrival. These probes did not contribute to the scores.

## Automatic retry retest

Connector 0.5.1 found the requested controls in **6 of 6 signed-in opening calls**, up from **1 of 6** with 0.5.0 in the same experiment. Each agent still completed all 12 tasks. Browser text fell 11% versus the old connector and 81% versus agent-browser. Session tokens fell 1.4% and 24% respectively.

| Final comparison | Correct | Calls | Browser text tokens | Session tokens | Seconds |
| --- | ---: | ---: | ---: | ---: | ---: |
| Dandy 0.5.0 | 12/12 | 23 | 4,512 | 614,147 | 53.5 |
| Dandy 0.5.1 | 12/12 | 23 | 4,011 | 605,578 | 42.7 |
| agent-browser 0.45.1 | 12/12 | 22 | 21,363 | 801,345 | 31.1 |

We repeated the same three prompts with all three connections in each experiment. Each connection ran three fresh chats in order, with the connections running concurrently. The rows show per-chat medians. All 18 chats across the two experiments ended with four verified tabs and zero tool errors. The [trial data](../experiments/results/signed-in-workflows-159.json) includes both experiments under `opening_retry_retest`. “Dandy prior” is 0.5.0 and “Dandy preview” is the variant being tested.

### Why we changed the retry

The first variant retried only a complete search that found nothing. It found all three HR menus on opening, but all three shop previews were unavailable. In a separate six-open probe, the shop changed during four inspections. Searching again 150 ms later recovered all four. Here are the measurements from that first experiment.

| Earlier comparison | Correct | Calls | Browser text tokens | Session tokens | Seconds |
| --- | ---: | ---: | ---: | ---: | ---: |
| Dandy 0.5.0 | 12/12 | 22 | 4,310 | 592,300 | 33.6 |
| Dandy empty search only | 12/12 | 23 | 3,205 | 626,299 | 31.5 |
| agent-browser 0.45.1 | 12/12 | 22 | 23,499 | 857,770 | 27.6 |

The final connector also retries a read if the browser reports navigation or a document change during inspection. It waits at most 850 ms in total between attempts, plus the reads themselves. Only the last result reaches the model. It never repeats the navigation or an action. In a separate shop probe, all six opens returned the requested controls in 91–261 ms.

### What remains slow

The final median gap to agent-browser narrowed from 22.4 to 11.6 seconds within the matched comparison. The baseline itself varied from 33.6 to 53.5 seconds between experiments. Three chats per condition cannot establish a stable speedup. The clearest gain is reliable opening results. Median calls stayed at 23. A documentation task still needed ten calls in one chat, and the model sometimes waited for a guessed price. Next, test returning short inline code with its explanatory sentence and reading a compact destination summary after a click. Use unseen tasks to measure total calls and elapsed time alongside token use.

## Reproduction and limits

Use the linked prompts in order with the sites' published demo sign-ins in separate test profiles. Verify the start pages and close setup tabs before timing. The protocol digest covers the UTF-8 JSON object containing only the first two fields, `rules` and `rounds`, in their listed order, using two-space indentation, literal Unicode and a final newline. Each prompt also has a digest over its exact text without a trailing newline.

We used Dandy 159.0.8154.108 with connector 0.5.0 from the local preview, agent-browser 0.45.1 with Chrome 159.0.8154.113, and BrowserOS neo 0.52.1.1 with Chromium 155.0.8318.26. The signed Dandy download predates these connector changes. The headless MCP runs used Claude Code 2.1.352 with Sonnet 5.5, one server per chat, a 32-turn limit and a 270-second deadline. The BrowserOS skill loaded during relay rounds two and three.

Use `python3 experiments/work-portal-score.py RUN.jsonl --metrics-only` with tiktoken installed. Browser text counts MCP arguments and replies using o200k_base. Session tokens include input, cache creation, cache reads and output as reported by the host. Neither number is a dollar cost. Timings cover the model process, excluding setup. Runs overlapped, the relay ran later, and network and host context varied. Three rounds on demo accounts cannot establish production reliability, general speed or performance behind enterprise sign-in. Keep raw transcripts and profiles private.
