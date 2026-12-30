# Site and download protection options

The December 25, 2026 comparison used first-party documentation. The [December 29 verification](BETA_18_SITE_CHECKS.md) exercised Google website checks in the Beta 18 candidate.

**No option found here documents download reputation for an independent Chromium browser.** Signed local updates are the only option that improves freshness without a new agreement.

| | Bundled list (today) | Signed local updates | Google Safe Browsing | Google Web Risk |
| --- | --- | --- | --- | --- |
| Status in Dandy | Shipping | [Opt-in since Beta 17](SITE_PROTECTION.md) | [Opt-in in Beta 18 development](BETA_18_SITE_CHECKS.md) | Not configured |
| Permitted use | MIT data | MIT data | [Noncommercial only][usage], defined as not for sale or revenue generation | Google's [commercial alternative][sb] |
| Quota | None | Set by the chosen host | [Shown in the developer console][usage]. More on request | [600 list updates and 6,000 hash searches a minute][quota] per project |
| Key in the app | None | Public key only | API key. See below | API key. Distribution not addressed on the pages read |
| Leaves the device | Nothing | A fixed request. The host sees IP and time | Local list mode: [hash prefixes after a local match][local]. Real-time mode: [hash prefixes][realtime] | Update API: [hash prefixes][update]. Lookup API: [full URLs][overview] |
| At first start | Ready | Bundled list until an update arrives | [Full list download first][db] | [First request within a minute of start][freq] |
| Lookup latency | In memory | In memory | [No guarantee][v4] | [No guarantee][overview] |
| Recurring cost | None | Hosting, plus maintainer time | [Free][usage] | [List updates free. Hash searches $50 per 1,000][price]. Lookups free to 100,000 a month, then $0.50 per 1,000 |
| Warning text | Dandy's own | Dandy's own | [Qualified wording and "Advisory provided by Google"][usage]. Not allowed on other sources' warnings | [Attribution and a notice that protection is not guaranteed][terms] |
| Mistaken warnings | Provider reports, then a new release | Provider reports, then a new list | Pages acknowledge errors. No appeal route found on them | [Short cache times][cache] so corrections spread. No appeal route found |
| Downloads | No | No | Not offered on these pages | Not offered on these pages |

Prices come from a page whose table did not extract cleanly. Confirm them before budgeting.

## Documented facts that matter most

- **Chrome's keys are not an option.** Chromium's [API keys page][keys] says many Google APIs used by Chrome are "specific to Google and not intended for use in derived products". It allows distributing software with your own keys but not sharing the keys themselves with others.
- **Safe Browsing v4 is [deprecated][v4].** New work should target v5. The pages read give no shutdown date.
- **Google lists cannot be repackaged as Dandy updates.** Web Risk results ["must not be redistributed"][overview]. Safe Browsing warnings also need information [refreshed within 30 minutes][sbterms].
- **Web Risk file checks are undocumented.** The [quota page][quota] names an `EvaluateDigest` method. It is missing from the [REST][rest] and [RPC][rpc] references, so its purpose, access and price are unknown.

## What earlier testing showed

On Chromium 158, with an owner-supplied key, the v4 list worked after its database loaded and missed a first visit before that. The separate download service returned HTTP 403 `PERMISSION_DENIED`. That does not establish why, or whether independent browsers can be authorized. On Chromium 160 the [Beta 18 candidate](BETA_18_SITE_CHECKS.md) tested three public v5 website lists through a local relay and the project’s Cloudflare Worker. The separate empty download access probe still returned 403. No live file verdict was tested.

The Google Safe Browsing key stays on the relay. Enabling [signed list updates](PRIVACY_AND_DATA.md#automatic-phishing-list-updates) refreshes the local phishing host list only. It does not activate either Google service or check the contents of downloads.

## Unanswered

1. Can an independent Chromium browser be authorized for download reputation at all?
2. May a public, free, open-source browser ship its own Safe Browsing key to every user, and does accepting donations change that?
3. What does Web Risk `EvaluateDigest` do, and who can use it?
4. Does Web Risk allow a key in a distributed desktop app, and how would quota and cost be protected from extraction of that key?

## Draft question, not sent

> We maintain Dandy, a free, open-source macOS browser built from Chromium. It is not affiliated with Google or Chrome. We want to warn people about malicious downloads and are using no Google service for this today.
>
> 1. Is there a supported way for an independent Chromium-based browser to request download or file reputation, such as the service Chromium calls at `sb-ssl.google.com`, or Web Risk `EvaluateDigest`? If so, what agreement, quota and price apply?
> 2. If not, is there a Google product you would direct us to?
> 3. For URL warnings, does the Safe Browsing API's noncommercial condition cover a free browser distributed to the public, with our own API key included in the app?

[usage]: https://developers.google.com/safe-browsing/reference/Appropriate.Usage
[sb]: https://developers.google.com/safe-browsing/
[sbterms]: https://developers.google.com/safe-browsing/terms
[local]: https://developers.google.com/safe-browsing/reference/Local.List.Mode
[realtime]: https://developers.google.com/safe-browsing/reference/Real.Time.Mode
[db]: https://developers.google.com/safe-browsing/reference/Local.Database
[v4]: https://developers.google.com/safe-browsing/v4
[overview]: https://docs.cloud.google.com/web-risk/docs/overview
[update]: https://docs.cloud.google.com/web-risk/docs/update-api
[freq]: https://docs.cloud.google.com/web-risk/docs/request-frequency
[cache]: https://docs.cloud.google.com/web-risk/docs/caching
[quota]: https://docs.cloud.google.com/web-risk/quotas
[price]: https://cloud.google.com/web-risk/pricing
[terms]: https://cloud.google.com/terms/service-terms
[rest]: https://docs.cloud.google.com/web-risk/docs/reference/rest
[rpc]: https://docs.cloud.google.com/web-risk/docs/reference/rpc
[keys]: https://www.chromium.org/developers/how-tos/api-keys/
