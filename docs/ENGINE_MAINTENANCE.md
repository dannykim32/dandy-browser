# Chromium maintenance review · January 1, 2027

Mac Beta 19 and Windows Store 1.0.1.0 use Chromium 160.0.8195.44. Neither includes the patch below. Use the betas for non-sensitive browsing. See [release status](RELEASE_STATUS.md) for distribution details.

## Why update a build ahead of Stable?

The [December 16 early Stable build](https://chromereleases.googleblog.com/2026/12/early-stable-update-for-desktop_0238121502.html) preceded the [December 17 Stable security advisory](https://chromereleases.googleblog.com/2026/12/stable-channel-update-for-desktop_01147941507.html). The milestone number alone cannot establish coverage. We compared the advisory's issue references with the [branch history after .44](https://chromium.googlesource.com/chromium/src/+log/160.0.8195.44..refs/branch-heads/8195) and found related changes landed later. The automated Stable version check does not perform this review.

## Candidate patch

[0074](../patches/0074-chromium-160-maintenance.patch) carries upstream M160 maintenance changes and dependencies against the pinned revision. Keep the Chromium license and existing attribution. The app continues to identify its real Chromium base. The patch does not establish parity with all later builds or Google services.

For the next engine roll, check the upstream commits against the new base and retire superseded patches. Recheck the latest advisories before uploading either platform. Rebuild from clean pinned sources and repeat browser, packaging and in-place update checks. If a regression requires restoring older application code, keep the current engine fixes in the replacement. Do not distribute a lab recovery package.

### Chromium source in application order

- [b13ac87462f6](https://chromium.googlesource.com/chromium/src/+/b13ac87462f66fc7bd00f5ec467fe752eaa065d8)
- [26a7c7809208](https://chromium.googlesource.com/chromium/src/+/26a7c780920850e2338c8a88620ae90ad98b7f79)
- [a5c89757c6f7](https://chromium.googlesource.com/chromium/src/+/a5c89757c6f7ed512d381eb2db7266d5590c1e40)
- [92e203308ea1](https://chromium.googlesource.com/chromium/src/+/92e203308ea1bcab6f76f18b345c68538a17458c)
- [69f373f93e97](https://chromium.googlesource.com/chromium/src/+/69f373f93e97a92bde13249e8fc808a567419980)
- [70b9de06d86b](https://chromium.googlesource.com/chromium/src/+/70b9de06d86b66f1041bbae01a4f956bd9ffca0f)
- [e79c9ed7995e](https://chromium.googlesource.com/chromium/src/+/e79c9ed7995e2227c956f10d5f4c26977f0b5924)
- [074a16dce98a](https://chromium.googlesource.com/chromium/src/+/074a16dce98a56e9128795e07286c0a949c35cc5)
- [7cd60a5ad2ce](https://chromium.googlesource.com/chromium/src/+/7cd60a5ad2ce599652aa908048c7487a924245e5)
- [b9cbf08b8d7c](https://chromium.googlesource.com/chromium/src/+/b9cbf08b8d7cde438e649a1bf476b5a9443b1e5c)
- [767f8a88a318](https://chromium.googlesource.com/chromium/src/+/767f8a88a3187a987dde9c3801e52c418f232cd7)
- [c8a9fa12ea77](https://chromium.googlesource.com/chromium/src/+/c8a9fa12ea774e7b510b874400421a92b991c299)
- [5087e3bafa8e](https://chromium.googlesource.com/chromium/src/+/5087e3bafa8e948262ea7298006be4f332950f22)
- [794a1b72a9eb](https://chromium.googlesource.com/chromium/src/+/794a1b72a9eb81d15bfb8b28135dcaf617536e97)
- [7303766e8736](https://chromium.googlesource.com/chromium/src/+/7303766e873631e0c95d005d299da70842a9245e)
