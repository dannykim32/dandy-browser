# Source and binary notices

Dandy's original code is covered by the Mozilla Public License version 2.0 (MPL-2.0), reproduced in LICENSE. Copyright 2026 Personal Chromium Authors. This covers the local browser overlay, Dandy's original contributions to the integration patches, the local assistant connector, and the project's build and test tooling. Chromium code, patch context from upstream files and third-party assets retain their original notices. Chromium's license is in licenses/CHROMIUM.txt. The GitHub mark in personal/github_mark.h has the MIT notice below.

Recipients of an MPL build can obtain its covered source at https://github.com/dannykim32/dandy-browser using the source_commit recorded in Dandy.app/Contents/Resources/personal-build.json, or from the matching source archive supplied with that distribution. The Chromium revision and patch series identify the upstream files used to build it. Earlier copies distributed under BSD-3-Clause, including the signed beta built from 04192a181e92, retain that license for Dandy's original code.

The browser also contains third-party components under their own licenses. The root license does not replace those terms. Preserve Chromium's generated credits and notices in distributed binaries and verify chrome://credits in the final artifact. The pinned source and complete integration patch series are recorded in chromium.lock.json and patches/.

This repository is a patch-and-overlay build project. It does not contain a complete Chromium source mirror or grant access to proprietary Google services, codecs or CDMs. Their integration and distribution requirements are separate release decisions. See docs/PUBLIC_RELEASE.md and docs/DISTRIBUTION.md for the unfinished public-release gates.

## GitHub mark

The GitHub mark is from Primer Octicons, source commit `68ec2de8d0ddfcbb7497da01d0b7d98eb5593020` (`icons/mark-github-24.svg`), https://github.com/primer/octicons. It is used to identify GitHub pull requests.

MIT License

Copyright (c) 2026 GitHub Inc.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## Phishing list data

The development build includes an intersection of the [PhishDestroy active domains](https://github.com/phishdestroy/destroylist) and [Phishing.Database](https://github.com/Phishing-Database/Phishing.Database) lists. The respective [PhishDestroy license](licenses/PhishDestroy.txt) and [Phishing.Database license](licenses/Phishing.Database.txt) apply to that data. The local warning page includes both notices. The signed file format in `docs/SITE_PROTECTION.md` carries them with the data.
