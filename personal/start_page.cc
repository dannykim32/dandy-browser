// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/start_page.h"

#include <string>
#include <string_view>
#include <utility>

#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/web_ui_data_source.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"

namespace personal {
namespace {
constexpr std::string_view kHtml = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>New tab</title><link rel="stylesheet" href="personal-start.css"></head>
<body><main>
<h1 class="visually-hidden">New tab</h1>
<div class="mark" aria-hidden="true">
<svg viewBox="0 0 120 96" aria-hidden="true" fill="none" stroke="currentColor"
     stroke-width="1.7" stroke-linecap="round">
  <defs>
    <path id="seed" d="M0 0v-23m-5-4q5 8 10 0m-5 4v-7"/>
  </defs>
  <path d="M39 91Q55 66 43 48" stroke-width="2.5"/>
  <circle cx="43" cy="48" r="21" fill="#ffca42" stroke="none"/>
  <g transform="translate(43 48)">
    <use href="#seed"/><use href="#seed" transform="rotate(24)"/>
    <use href="#seed" transform="rotate(96)"/><use href="#seed" transform="rotate(120)"/>
    <use href="#seed" transform="rotate(144)"/><use href="#seed" transform="rotate(168)"/>
    <use href="#seed" transform="rotate(192)"/><use href="#seed" transform="rotate(216)"/>
    <use href="#seed" transform="rotate(240)"/><use href="#seed" transform="rotate(264)"/>
    <use href="#seed" transform="rotate(288)"/><use href="#seed" transform="rotate(312)"/>
    <use href="#seed" transform="rotate(336)"/>
    <circle r="4" fill="currentColor"/>
  </g>
  <use href="#seed" transform="translate(64 34) rotate(52) scale(.85)"/>
  <use href="#seed" transform="translate(82 42) rotate(77) scale(.7)"/>
  <use href="#seed" transform="translate(92 20) rotate(32) scale(.58)"/>
</svg>
<span>Dandy</span></div>
<ul>
  <li><span>Open the command bar</span><kbd>⌘ T</kbd></li>
  <li><span>Search or enter an address</span><kbd>⌘ L</kbd></li>
  <li><span>Find an open tab</span><kbd>⇧ ⌘ A</kbd></li>
</ul>
</main></body></html>)HTML";

constexpr std::string_view kCss = R"CSS(:root {
  color-scheme: dark;
  --paper: #142a26; --ink: #eefff9; --muted: #bce5d8;
  font-family: -apple-system, BlinkMacSystemFont, system-ui, sans-serif;
}
* { box-sizing: border-box; }
body { margin: 0; min-height: 100vh; display: grid; place-items: center;
  background: var(--paper); color: var(--ink); }
main { width: min(330px, 100%); padding: 20px 16px max(20px, 10vh); }
.visually-hidden { position: absolute; width: 1px; height: 1px;
  overflow: hidden; clip-path: inset(50%); }
.mark { margin: 0 0 32px; display: flex; align-items: center; justify-content: center;
  font: 500 clamp(36px, 13vw, 58px)/1.15 ui-serif, Georgia, serif;
  letter-spacing: -.055em; }
svg { width: 1.65em; margin-right: -.04em; }
ul { list-style: none; margin: 0; padding: 0; }
li { display: flex; align-items: center; justify-content: space-between;
  gap: 12px; padding: 12px 0; color: var(--muted); font-size: 14px; line-height: 1.4; }
li + li { border-top: 1px solid color-mix(in srgb, currentColor 16%, transparent); }
kbd { color: var(--ink); font: 500 13px/1.4 system-ui, sans-serif; white-space: nowrap; }
)CSS";

std::string_view ResourcePath(const std::string& path) {
  return std::string_view(path).substr(0, path.find('?'));
}
}  // namespace

void ConfigureStartPage(Profile* profile, content::WebUIDataSource* source) {
  if (!profile->IsRegularProfile())
    return;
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
                ResourcePath(path) == "personal-start.css" ? kCss : kHtml);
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
