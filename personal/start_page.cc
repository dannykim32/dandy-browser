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
#include "chrome/grit/chrome_unscaled_resources.h"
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
<img src="dandy.svg" alt="">
<span>Dandy</span></div>
<ul>
  <li><span>Open a tab or find a page</span><kbd>⌘ T</kbd></li>
  <li><span>Edit the current address</span><kbd>⌘ L</kbd></li>
  <li><span>Find a command</span><kbd>⌘ T &nbsp;then&nbsp; &gt;</kbd></li>
</ul>
<a href="chrome://settings/modelAccess">Use Dandy with Codex or Claude Code <span aria-hidden="true">→</span></a>
</main></body></html>)HTML";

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
)CSS";

std::string_view ResourcePath(const std::string& path) {
  return std::string_view(path).substr(0, path.find('?'));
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
