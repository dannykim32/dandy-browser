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
<body><main><h1>New tab</h1>
<p>Search or enter an address in the sidebar.</p>
<div class="shortcuts"><span><kbd>⌘ L</kbd> Address</span>
<span><kbd>⇧⌘ A</kbd> Find an open tab</span></div>
</main></body></html>)HTML";

constexpr std::string_view kCss = R"CSS(:root {
  color-scheme: light dark;
  --paper: #fcfbfe; --ink: #51485f; --muted: #6a6179;
  --tint: #e9e5f7; --key: #eeebf5;
  font-family: -apple-system, BlinkMacSystemFont, system-ui, sans-serif;
}
* { box-sizing: border-box; }
body { margin: 0; min-height: 100vh; display: grid; place-items: center;
  background: radial-gradient(ellipse at 50% 42%, var(--tint), transparent 66%), var(--paper);
  color: var(--ink); }
main { text-align: center; padding: 32px; transform: translateY(-5vh); }
h1 { margin: 0 0 12px; font-size: 26px; line-height: 1.25; font-weight: 500; letter-spacing: -.5px; }
p { margin: 0; max-width: 30em; color: var(--muted); font-size: 14px; line-height: 1.6; }
.shortcuts { display: flex; justify-content: center; gap: 18px; flex-wrap: wrap;
  margin-top: 22px; color: var(--muted); font-size: 12px; }
kbd { display: inline-block; margin-right: 5px; padding: 5px 9px; border-radius: 6px;
  background: var(--key); color: var(--muted); font-family: inherit;
  font-size: 12px; line-height: 1.4; }
@media (prefers-color-scheme: dark) {
  :root { --paper: #211f28; --ink: #e8e1f1; --muted: #b2a9bf;
    --tint: #302b3e; --key: #36303f; }
}
)CSS";

std::string_view ResourcePath(const std::string& path) {
  return std::string_view(path).substr(0, path.find('?'));
}
}  // namespace

void ConfigureStartPage(Profile* profile, content::WebUIDataSource* source) {
  if (!profile->IsRegularProfile())
    return;
  const bool personal = profile->GetPath().BaseName().value() == "Default";
  source->SetRequestFilter(
      base::BindRepeating([](const std::string& path) {
        const auto resource = ResourcePath(path);
        return resource.empty() || resource == "index.html" ||
               resource == "new_tab_page.html" ||
               resource == "personal-start.css";
      }),
      base::BindRepeating(
          [](bool personal, const std::string& path,
             content::WebUIDataSource::GotDataCallback callback) {
            std::string body(
                ResourcePath(path) == "personal-start.css" ? kCss : kHtml);
            if (!personal && ResourcePath(path) == "personal-start.css") {
              body +=
                  R"CSS(:root { --paper: #fbfdfb; --ink: #365344; --muted: #4d6b59;
                --tint: #e0f0e5; --key: #e6efe9; }
                @media (prefers-color-scheme: dark) { :root { --paper: #1c2923;
                --ink: #deeee4; --muted: #acc4b6; --tint: #273c31; --key: #30483a; } })CSS";
            }
            std::move(callback).Run(
                base::MakeRefCounted<base::RefCountedString>(std::move(body)));
          },
          personal));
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
