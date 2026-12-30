# Dandy Google site checks for Beta 18

This is the server for the [optional Beta 18 Google Safe Browsing v5 checks](../../docs/BETA_18_SITE_CHECKS.md). It contains no key, credentials, browser profile or browsing history. The project already operates **dandy-site-checks.dannykim32.workers.dev** on Cloudflare. Browser users do not need to deploy anything. These instructions cover initial setup for a new operator. The browser requires an exact origin, explicit consent and restart.

## Before deployment

Use personal accounts. This setup assumes a free, noncommercial browser. The [Safe Browsing terms](https://developers.google.com/safe-browsing/terms) and [usage requirements](https://developers.google.com/safe-browsing/reference/Appropriate.Usage) cover attribution, freshness, and false positives and negatives. Reassess eligibility before revenue-generating use. Confirm that you accept operating the relay and its privacy implications.

1. In a dedicated personal [Google Cloud project](https://console.cloud.google.com/projectcreate), enable the [Safe Browsing API](https://console.cloud.google.com/apis/library/safebrowsing.googleapis.com). Review quotas and usage alerts for the expected beta volume. Do not enable an unrelated API, purchase a plan or increase billing just to run this test.
2. In [Credentials](https://console.cloud.google.com/apis/credentials), create a new key and immediately restrict its API access to **Safe Browsing API** only. This server calls Google, so browser referrer restrictions are inappropriate. If using static egress, also restrict the source IP. Keep this key away from the browser, repository, shell history, messages and screenshots. Leave the development key untouched.
3. Use a personal [Cloudflare Workers account](https://dash.cloudflare.com/) with a workers.dev subdomain. Verify that the Worker name and rate-limit namespace ID in wrangler.toml are unused in that account. Choose unused values if needed. Keep the Worker on a dedicated origin with no redirects, cookies or other routes.

## Deploy from the extracted folder

Use Node.js 24 with npm. The tests and packaging check do not publish anything.

```sh
node --test worker.test.mjs
npx --yes wrangler@4.177.0 deploy --dry-run
```

After approving deployment to the intended account, sign in and verify the account locally. Stop if this would replace an existing Worker.

```sh
npx --yes wrangler@4.177.0 login
npx --yes wrangler@4.177.0 whoami
npx --yes wrangler@4.177.0 deploy
npx --yes wrangler@4.177.0 secret put SAFE_BROWSING_KEY
```

Enter the key only into the interactive secret prompt yourself. The first deployment returns 503 for valid requests until the secret is configured. [Setting the secret deploys a new version](https://developers.cloudflare.com/workers/configuration/secrets/). Check in the dashboard that invocation logs, traces and request body capture are off. Do not enable request sampling or share the account output.

**Send back only the HTTPS origin**, for example `https://dandy-site-checks.example.workers.dev`. No path or trailing slash. A normal visit to the home page returns 404 by design. The browser team can verify both API routes and test the pinned build from the origin alone.

## Operational limits

The Worker has no user login. Assume anyone can call it. Its two POST routes accept only a small subset of the v5 protocol, apply a [per-IP rate limit](https://developers.cloudflare.com/workers/runtime-apis/bindings/rate-limit/) of 60 requests per minute per location and return only successful response bodies. The rate limit is not a global quota or billing cap. Keep separate Google quotas and monitor aggregate usage, throttling and network errors. Revoke or rotate the key immediately if exposed. Removing the Worker or the secret stops the relay, so Dandy will fall back to its independent local checks. Existing short-lived cached results may still be used.

The relay sees client IP addresses and short prefixes on possible matches. A prefix can sometimes be matched to a site. It does not receive raw page addresses, cookies, page text or downloads from Dandy. The Worker constructs an independent Google request with the project key and the protocol data. The hosting provider and Google can process network metadata under their policies. No persistent application storage is used. Confirm the operating arrangement, attribution and disclosures before promotion.

The lists route accepts the three desktop lists for malware, social engineering and unwanted software. It forwards each client's versions without maintaining a shared database. The current response limit is 5 MiB. The initial live download was about 4.04 MiB. Recheck size as the lists grow. Larger responses fail rather than being truncated. The matches route accepts only four-byte prefixes. Both routes reject redirects and do not return Google error pages. Live file verdicts are a separate service.
