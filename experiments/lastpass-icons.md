# LastPass shows two controls for one visible sign-in field

On the [X login page](https://x.com/i/if/onboarding/web?mode=login), the username and password inputs share a container. During the username step, the password input is inert, transparent and ignores pointer events. It still occupies a rectangle over the username field. LastPass 4.159.0 creates two separately clickable controls. Depending on window size and timing, they appear on opposite sides of the field or overlap at its left edge.

## Reproduce without a real account

1. Use a disposable profile with LastPass installed and signed out. Serve [the empty form](lastpass-icons.html) on localhost. Never type into the form.
2. Focus the username field. One usable field should have one icon. Watch for a second, smaller icon beside it.
3. Select **Without its layout box** and focus the username field again. The only change is `display: none` on the inert input. There should now be one icon. Reload if the extension has not rescanned.

For LastPass maintainers, please check whether the icon renderer can skip inert inputs and re-evaluate them when they become interactive. Keep both icons when two visible fields accept input. The sample form has no submission endpoint, external dependencies or scripts.

## Browser comparison

Run with an unpacked copy of the extension code only. Do not pass a browser profile or vault. The probe serves a loopback page and launches a disposable, signed-out browser. Use the executable path for Chrome for Testing.

```sh
node experiments/lastpass-icons.mjs "$CHROMIUM_SRC" "$BINARY" "$UNPACKED_LASTPASS"
```

Each result counts distinct clickable LastPass icons near the field. A hidden control can still have a DOM node. Exit 0 means one icon on the username step and valid controls. Exit 2 reproduces the duplicate with valid controls. Other failures are inconclusive.

| Form | Expected | Dandy Beta 18 development build (Chromium 160.0.8195.44) | Chrome for Testing 145.0.7632.6 |
| --- | ---: | ---: | ---: |
| Username only | 1 | 1 | 1 |
| Username plus invisible inert password overlay | 1 | 2 | 2 |
| Same overlay with no layout box | 1 | 1 | 1 |
| Both inputs visible and interactive | 2 | 2 | 2 |

The real X page produced the same two-to-one change in both browsers in a disposable layout experiment. No credentials were entered. This comparison uses different Chromium versions and does not establish behavior in every browser. A separate signed-in LastPass check on Beta 17 confirmed the menu opened and filled the username. This is distinct from the [menu dismissal fixed in Beta 16](../docs/RELEASE_STATUS.md#beta-16).

The layout change is a diagnostic. Applying it inside Dandy would change a third-party login form. Neither the site's full sign-in flow nor password-manager behavior after that change has been qualified.
