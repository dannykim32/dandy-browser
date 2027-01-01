// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/start_page.h"

#include "build/build_config.h"

#include <string>
#include <string_view>
#include <utility>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/grit/chrome_unscaled_resources.h"
#include "content/public/browser/web_ui_data_source.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"

#if BUILDFLAG(IS_WIN)
#include "base/strings/escape.h"
#include "base/strings/utf_string_conversions.h"
#include "personal/package_identity_win.h"
#endif

namespace personal {
namespace {
#if BUILDFLAG(IS_WIN)
constexpr std::string_view kHtml = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>New tab</title><link rel="stylesheet" href="personal-start.css"></head>
<body><main id="home" tabindex="-1">
<h1 class="visually-hidden">New tab</h1>
<div class="mark" aria-hidden="true">
<img src="dandy.svg" alt="">
<span>Dandy</span></div>
<ul>
  <li><span>Open a new tab</span><kbd>Ctrl + T</kbd></li>
  <li><span>Edit the current address</span><kbd>Ctrl + L</kbd></li>
  <li><span>Show downloads</span><kbd>Ctrl + J</kbd></li>
  <li><span>Find a command</span><kbd>Ctrl + T then &gt;</kbd></li>
</ul>
<a href="#spaces">Take the tour · Spaces and split view <span aria-hidden="true">→</span></a>
</main>
<article aria-label="Dandy tour">
<header><strong>Dandy</strong><a href="#home">Back to New Tab</a></header>
<section id="spaces" tabindex="-1">
<small>Windows preview</small>
<h2>Keep two pages in view.</h2>
<p>Open two pages. Drag one tab onto the other in the sidebar to see them side by side.</p>
<p>A Space is a set of tabs. Use the <b>+</b> at the bottom of the sidebar to create one for another project.</p>
<p><b>Ctrl + N</b> opens a second window with the same tabs. Pick a different page in each window.</p>
<details><summary>Find a command or send feedback</summary>
<p>Press <kbd>Ctrl + T</kbd> and type <kbd>&gt;</kbd> followed by a command like <b>Space color</b> or <b>Report a problem</b>. GitHub reports are public.</p></details>
<p>Try this beta with non-sensitive pages. Assistant connections are available on Mac only.</p>
<!--default-choice-->
<nav><a href="#home">Finish tour ✓</a></nav>
</section></article></body></html>)HTML";
#else
constexpr std::string_view kHtml = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>New tab</title><link rel="stylesheet" href="personal-start.css"></head>
<body><main id="home" tabindex="-1">
<h1 class="visually-hidden">New tab</h1>
<div class="mark" aria-hidden="true">
<img src="dandy.svg" alt="">
<span>Dandy</span></div>
<ul>
  <li><span>Open a new tab</span><kbd>⌘ T</kbd></li>
  <li><span>Find tabs in this Space</span><kbd>⇧ ⌘ A</kbd></li>
  <li><span>Edit the current address</span><kbd>⌘ L</kbd></li>
  <li><span>Find a command</span><kbd>⌘ T &nbsp;then&nbsp; &gt;</kbd></li>
</ul>
<a href="#spaces">Take the tour · Tabs, privacy and assistants <span aria-hidden="true">→</span></a>
<a href="chrome://settings/modelAccess">Use Dandy with Codex or Claude Code <span aria-hidden="true">→</span></a>
</main>
<article aria-label="Dandy tour">
<header><strong>Dandy</strong><a href="#home">Back to New Tab</a></header>
<section id="spaces" tabindex="-1">
<small>1 / 3 &nbsp; · &nbsp; Spaces</small>
<h2>Keep two pages in view.</h2>
<p>Give each project a Space. Press <kbd>⌘ D</kbd> to pin a page you’ll need again.</p>
<p class="try"><b>Try it</b> Open two pages. Press <kbd>⇧ ⌘ A</kbd> to find the other tab, then <kbd>⌥ Return</kbd> to open it alongside this one.</p>
<p>To undo the split, right-click either tab and choose <b>Show tabs separately</b>.</p>
<details><summary>Too many tabs with similar titles?</summary>
<p>In <a href="chrome://settings/appearance">Appearance</a>, turn on smart tab names for this Space. Dandy can shorten two documentation titles to “SELECT · PostgreSQL” and “UPDATE · PostgreSQL” on your Mac. Hover to see the original.</p></details>
<details><summary>Want your GitHub reviews in the sidebar?</summary>
<p id="github">Sign into GitHub in this Space. Choose <b>Space options (···) → Add GitHub PR folder…</b> to see your pull requests and review requests separately. Dandy checks GitHub periodically using this profile’s sign-in.</p></details>
<details><summary>Need a second window?</summary>
<p>In <b>··· → Windows</b>, open this Space again to share a tab list, or choose a different Space. Each window can show a different page.</p>
<p>Right-click a background tab and choose <b>Open in second window</b> to pick the page yourself. <b>Return to one window</b> keeps your tabs.</p>
<p>Press <kbd>⌃ ⌘ N</kbd> for a separate set of tabs or <kbd>⌥ ⌘ N</kbd> for a quick lookup. Both share this profile’s sign-ins and history. Neither adds a Space.</p>
<p>In a lookup, press <kbd>⌘ O</kbd> to open the address in a Space. Only the address moves. Use <kbd>⇧ ⌘ N</kbd> for Incognito.</p></details>
<details><summary>Coming from Chrome, Firefox or Arc?</summary>
<p>Try public pages first. This beta lacks live download checks and some streaming services won’t play.</p>
<p>In Space options (···), preview a Chrome or Arc import before saving. For Firefox, export bookmarks as HTML and import that file in the <a href="chrome://bookmarks/">bookmark manager</a>.</p>
<p>Spaces that share a profile share sign-ins. Choose separate profiles to keep accounts apart.</p></details>
<nav><a href="#privacy">Choose site protection →</a></nav>
</section>
<section id="privacy" tabindex="-1">
<small>2 / 3 &nbsp; · &nbsp; Privacy</small>
<h2>Spot suspicious links.</h2>
<p>Dandy checks sites on your Mac using a built-in phishing list. Each list expires 30 days after collection.</p>
<div class="choice">
<h3>Two options, both off by default</h3>
<dl>
<dt>Automatic list updates</dt>
<dd>Get a fresh, signed phishing list between releases.</dd>
<dt>Google Safe Browsing</dt>
<dd>Add malware and phishing warnings. Dandy asks Google to confirm possible matches. Restart to turn this on.</dd>
</dl>
<a href="chrome://settings/efficiency">Open Privacy and resources <span aria-hidden="true">→</span></a>
</div>
<details><summary>What leaves my Mac?</summary>
<p>For list updates, the server sees your IP address and the time. The request excludes your browsing history.</p>
<p>Dandy downloads Google lists for phishing, malware and unwanted software. For a possible match, Dandy’s relay sees your IP address and sends Google a short fingerprint that can sometimes identify the site. These checks exclude full addresses, passwords and files.</p>
<p>These choices apply across profiles, including Incognito. Google checks respect each profile’s Safe Browsing setting. Neither option scans downloaded files.</p></details>
<details><summary>Want notices about reported breaches?</summary>
<p>Choose <b>Space options (···) → Site breach notices…</b> to compare public reports with sites you visited in the last 90 days. Dandy checks locally. A match doesn’t mean your account was affected.</p></details>
<details><summary>How do privacy defaults compare?</summary>
<p>We checked whether an embedded site got a cookie or a separate ping when we clicked a link. The link worked in all four browsers.</p>
<table><caption>What the embedded site received in our tests</caption>
<thead><tr><th scope="col">Browser</th><th scope="col">Cookie</th><th scope="col">Click ping</th></tr></thead>
<tbody>
<tr><th scope="row">Dandy</th><td>No</td><td>No</td></tr>
<tr><th scope="row">Chrome</th><td>Yes</td><td>Yes</td></tr>
<tr><th scope="row">Firefox</th><td>No</td><td>No</td></tr>
<tr><th scope="row">Brave</th><td>No</td><td>No</td></tr>
</tbody></table>
<p><b>How we tested</b></p>
<p>On a Mac, a local site set a cookie. We embedded it on another site to check whether it received that unpartitioned cookie. Then we clicked a link with a separate audit request, called a ping.</p>
<p>We tested fresh headless profiles of Dandy Beta 12, Chrome 159 and Brave 1.101.68 after component startup. We repeated the checks separately with Firefox 162 and Dandy Beta 12.</p>
<p>Brave also stopped two sample tracker connections that Dandy allowed. These tests cover specific defaults. Sites can still record clicks in other ways.</p></details>
<nav><a href="#spaces">← Spaces</a><a href="#assistants">Try assistant tabs →</a></nav>
</section>
<section id="assistants" tabindex="-1">
<small>3 / 3 &nbsp; · &nbsp; Assistant tabs</small>
<h2>Research in the background.</h2>
<p>Ask Codex or Claude Code to compare pages in separate tabs while you keep working.</p>
<p class="try"><b>Try it</b> In <a href="chrome://settings/modelAccess">Model access</a>, choose “Read current page” and connect. Open a public article and ask “What are the three main points on this page?”</p>
<p>For background tasks, choose “Browse in assistant tabs”. Your assistant can act on sites where this profile is signed in. Your model provider can receive page content. Revoke access in Model access.</p>
<details><summary>How much page content does an assistant need?</summary>
<figure><figcaption>Browser tokens per chat · median</figcaption>
<div>Dandy <b>4,157</b></div><div>agent-browser on Chrome <b>21,360</b></div></figure>

<p>Dandy can return just the relevant controls and text. Claude Code completed 12 of 12 tasks with each connector across three chats. We counted browser requests and replies, excluding the rest of the conversation. Results vary by task.</p>
<p>We tested Dandy Beta 12 with connector 0.7.1 and agent-browser 0.45.1 on Chrome. Both left the four requested result tabs open in each chat.</p></details>
<div class="choice">
<h3>Open links in Dandy?</h3>
<p>Choose Dandy to open links from email and other apps. You can change this later.</p>
<a href="chrome://settings/defaultBrowser">Make Dandy my default <span aria-hidden="true">→</span></a>
</div>
<nav><a href="#privacy">← Privacy</a><a href="#home">Finish tour ✓</a></nav>
</section>
</article>
<article aria-label="Release highlights">
<header><strong>Dandy</strong><a href="#home">Back to New Tab</a></header>
<section id="whats-new" tabindex="-1">
<small>Beta 19</small>
<h2>What’s new in Dandy</h2>
<dl class="highlights">
<dt>More ways to spot risky sites</dt>
<dd>Update the phishing list automatically or add Google Safe Browsing warnings. Both are off by default.
<a href="#privacy">See what each option shares</a></dd>
<dt>A steadier GitHub sidebar</dt>
<dd>If GitHub returns partial results, Dandy keeps your list and retries. Once GitHub confirms a pull request is closed or merged, it disappears.
<a href="#github">Set up the PR folder</a></dd>
<dt>Direct links from your assistant</dt>
<dd>Ask Codex or Claude Code for a link to a specific X post or GitHub issue on a page you’ve shared. Dandy skips links it doesn’t recognize.
<a href="#assistants">Explore assistant tabs</a></dd>
</dl>
<nav><a href="#spaces">Take the Dandy tour →</a></nav>
</section>
</article></body></html>)HTML";
#endif

constexpr std::string_view kCss = R"CSS(:root {
  color-scheme: dark;
  --paper: #142a26; --ink: #eefff9; --muted: #bce5d8;
  font-family: -apple-system, BlinkMacSystemFont, system-ui, sans-serif;
}
* { box-sizing: border-box; }
body { margin: 0; min-height: 100vh; display: grid; place-items: center;
  background: var(--paper); color: var(--ink); }
main { width: min(380px, 100%); padding: 20px 16px max(20px, 10vh); }
.visually-hidden { position: absolute; width: 1px; height: 1px;
  overflow: hidden; clip-path: inset(50%); }
.mark { margin: 0 0 32px; display: flex; align-items: center; justify-content: center;
  font: 500 clamp(36px, 13vw, 58px)/1.15 ui-serif, Georgia, serif;
  letter-spacing: -.055em; }
img { width: 1.04em; height: 1.04em; margin-right: .28em; }
ul { list-style: none; margin: 0; padding: 0; }
li { display: flex; align-items: center; justify-content: space-between;
  gap: 12px; padding: 12px 0; color: var(--muted); font-size: 14px; line-height: 1.4; }
li + li { border-top: 1px solid color-mix(in srgb, currentColor 16%, transparent); }
a { display: block; margin-top: 22px; font-size: 14px; line-height: 1.5;
  color: var(--ink); text-underline-offset: 4px; text-decoration-color: #78b6a6; }
a:hover, a:focus-visible { text-decoration-color: currentColor; }
a:focus-visible { outline: 2px solid var(--muted); outline-offset: 5px; }
kbd { color: var(--ink); font: 500 13px/1.4 system-ui, sans-serif; white-space: nowrap; }
main a + a { margin-top: 12px; }
article, section, body:has(article :target) main { display: none; }
article:has(:target), section:target, section:has(:target) { display: block; }
.highlights dt { margin-top: 20px; }
.highlights a { display: block; width: fit-content; margin-top: 5px; }
article { width: min(100%, 560px); padding: 24px clamp(18px, 5vw, 36px);
  font-size: 16px; line-height: 1.5; color: var(--muted); }
header, nav, figure div { display: flex; justify-content: space-between;
  align-items: baseline; gap: 8px; flex-wrap: wrap; }
article a { display: inline; margin: 0; }
header strong { font: 500 26px ui-serif, Georgia, serif; letter-spacing: -.04em; }
header { padding-bottom: 16px; border-bottom: 1px solid #395650; }
section { scroll-margin-top: 96px; padding-top: clamp(20px, 5vh, 42px); }
section:focus, main:focus { outline: none; }
small, b, summary, nav a:last-child { font-weight: 600; color: #9ae6c2; }
h2 { margin: 10px 0 16px; color: var(--ink); font: 500 clamp(29px, 5vw, 42px)/1.09
  ui-serif, Georgia, serif; letter-spacing: -.035em; text-wrap: balance; }
p { margin: 12px 0; }
.try { padding-left: 16px; margin: 22px 0; border-left: 2px solid #85cdad; color: var(--ink); }
.try b { margin-right: 5px; }
.choice { margin: 20px 0 14px; padding: 0 0 0 16px; border-left: 2px solid #85cdad; }
.choice h3 { margin: 0; font-size: 14px; color: #9ae6c2; }
dl { margin: 12px 0; }
dt { color: var(--ink); font-weight: 600; }
dd { margin: 3px 0 12px; font-size: 15px; }
details, table, figure { font-size: 14px; }
summary { cursor: pointer; padding: 6px 0; }
summary:focus-visible { outline: 2px solid var(--muted); outline-offset: 3px; }
nav { margin-top: 22px; padding-top: 16px; border-top: 1px solid #395650; }
nav a { padding-block: 6px; }
nav a:last-child { margin-left: auto; }
table { width: 100%; border-collapse: collapse; margin: 18px 0 8px; }
caption, figcaption { text-align: left; margin-bottom: 6px; }
th, td { font-weight: 400; text-align: right; padding: 5px 0; }
th:first-child { text-align: left; }
tbody tr { border-top: 1px solid #395650; color: var(--ink); }
tbody tr:first-child, tbody tr:first-child th { color: #9ae6c2; font-weight: 600; }
figure { margin: 18px 0 8px; }
figure div { position: relative; margin-bottom: 9px; color: var(--ink); padding: 4px 0 10px; font-variant-numeric: tabular-nums; }
figure div::after { content: ""; position: absolute; bottom: 0; height: 5px; width: 100%; background: #78958e; }
figure div:first-of-type::after { width: 19.46%; background: #9ae6c2; }
@media (max-width: 440px), (max-height: 700px) {
  article { padding-block: 16px; }
  section { padding-top: 18px; }
  nav, .try { margin-top: 14px; }
}
)CSS";

std::string StartPageHtml() {
  std::string page(kHtml);
#if BUILDFLAG(IS_WIN)
  const auto id = PackageAppId();
  if (!id.empty()) {
    constexpr std::string_view slot = "<!--default-choice-->";
    const auto escaped = base::EscapeQueryParamValue(base::WideToUTF8(id), false);
    page.replace(page.find(slot), slot.size(),
                 R"HTML(<div class="choice">
<h3>Open links in Dandy?</h3>
<p>In Windows Settings, choose <b>Set default</b> to open links from email and other apps in Dandy.</p>
<a href="ms-settings:defaultapps?registeredAUMID=)HTML" +
                     escaped + R"HTML(">Make Dandy my default <span aria-hidden="true">→</span></a>
</div>)HTML");
  }
#endif
  return page;
}

std::string_view ResourcePath(const std::string& path) {
  // WebUI may include the fragment on a direct load or a restored tour tab.
  return std::string_view(path).substr(0, path.find_first_of("?#"));
}
}  // namespace

void ConfigureStartPage(Profile* profile, content::WebUIDataSource* source) {
  if (!profile->IsRegularProfile())
    return;
  source->AddResourcePath("dandy.svg", IDR_PRODUCT_LOGO_SVG);
  source->SetRequestFilter(
      base::BindRepeating([](const std::string& path) {
        const auto resource = ResourcePath(path);
        return resource.empty() || resource == "index.html" ||
               resource == "new_tab_page.html" ||
               resource == "personal-start.css";
      }),
      base::BindRepeating(
          [](const std::string& path,
             content::WebUIDataSource::GotDataCallback callback) {
            std::string body(
                ResourcePath(path) == "personal-start.css" ? std::string(kCss)
                                                           : StartPageHtml());
            std::move(callback).Run(
                base::MakeRefCounted<base::RefCountedString>(std::move(body)));
          }));
  // The start page is static. Keep Chromium's existing owner/routing and
  // tighten its policy rather than adding script, remote content or messages.
  using Directive = network::mojom::CSPDirectiveName;
  source->OverrideContentSecurityPolicy(Directive::ScriptSrc,
                                        "script-src 'none';");
  source->OverrideContentSecurityPolicy(Directive::StyleSrc,
                                        "style-src 'self';");
  source->OverrideContentSecurityPolicy(Directive::ImgSrc, "img-src 'self';");
  source->OverrideContentSecurityPolicy(Directive::ConnectSrc,
                                        "connect-src 'none';");
  source->OverrideContentSecurityPolicy(Directive::ChildSrc,
                                        "child-src 'none';");
  source->OverrideContentSecurityPolicy(Directive::FrameSrc,
                                        "frame-src 'none';");
  source->OverrideContentSecurityPolicy(Directive::ObjectSrc,
                                        "object-src 'none';");
}
}  // namespace personal
