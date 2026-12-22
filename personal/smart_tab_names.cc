// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/smart_tab_names.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/document_user_data.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

namespace personal {
namespace {
// The offline comparison replays this exact expression. No forms, body text,
// child frames, network requests, or page modifications. Return only a label.
constexpr char16_t kLocalName[] =
    uR"JS((() => {
  const clean = s => s.slice(0, 512).replace(/[\u202a-\u202e\u2066-\u2069]/gu, '')
    .replace(/\s+/gu, ' ').trim();
  const title = clean(document.title);
  const generic = /^(?:home|welcome|menu|untitled|loading[.…]*|dashboard|search(?: results)?|overview|documents?|new tab|issues|pull requests|main content|skip to content|navigation|sign in|log in|settings|error|access denied)$/iu;
  const useful = s => s.length >= 2 && !generic.test(s) && !/^https?:\/\//iu.test(s);
  if (!title || /^\(\d+\)\s/.test(title)) return '';
  const heading = () => {
    const main = document.querySelector('main,[role=main]') || document;
    let remaining = 8;
    for (const node of main.querySelectorAll('h1,[role=heading][aria-level="1"]')) {
      if (!remaining--) break;
      if (node.querySelector('input,textarea,select,[contenteditable],[role=textbox]') ||
          node.closest('nav,aside,footer,form,dialog,[hidden],[inert],[aria-hidden=true],[contenteditable],[role=dialog],[role=navigation]') ||
          node.isContentEditable || !node.checkVisibility({visibilityProperty:true,opacityProperty:true}) ||
          node.offsetHeight < 5 || node.offsetWidth < 5) continue;
      const text = clean(node.innerText || '').replace(/\s*¶$/u, '');
      if (useful(text) && text.length <= 150) return text;
    }
    return '';
  };
  let subject = heading();
  const pr = location.hostname === 'github.com' &&
      location.pathname.match(/^\/[^/]+\/[^/]+\/(?:pull|issues)\/(\d+)(?:\/|$)/);
  // List pages often have a heading shared by every repository.
  const list = location.hostname === 'github.com' &&
      title.match(/^(Issues|Pull requests|Releases|Actions|Discussions) · ([^/ ]+)\/([^ ]+) · GitHub$/i);
  if (list) {
    subject = list[3] + ' · ' + list[1];
  } else if (pr) {
    const topic = (subject || title.split(' · ')[0])
        .replace(/\s+#\d+$/, '').replace(/^(?:fix|feat|chore|docs|build|refactor|test)(?:\([^)]+\))?!?:\s*/i, '');
    if (useful(topic)) subject = '#' + pr[1] + ' ' + topic;
  } else {
    const segments = title.split(/\s+(?:[|–—·-]|::)\s+/u);
    // Documentation indexes sometimes put product, section and version
    // before the actual command or chapter, with no heading in the page.
    const docs = title.match(/^(.{2,32}): (?:Documentation|Reference|Manual): (?:v?[\d.]+: )?(.+)$/iu);
    if (!subject && docs) {
      const topic = docs[2].replace(/^(?:Chapter )?[\d.]+\s+/iu, '');
      if (useful(topic)) subject = topic + ' · ' + docs[1];
    }
    const short = segments.filter(useful);
    if (!subject && short.length === 1 && segments.length > 1) subject = short[0];
    // A short title can still hide the specific record behind a generic name.
    const record = /(?:^|\s)(?:#\d+|[A-Z]{1,10}-?\d{2,})\b/u.test(subject);
    if (!subject || (!record && title.length <= 28 && !generic.test(title) &&
        !title.toLowerCase().startsWith(subject.toLowerCase() + ' | '))) return '';
    if (/^search (?:for |.* in )/iu.test(subject) && !generic.test(title)) return '';
    // Keep distinguishing qualifiers when the heading is just a shared prefix.
    if (title.startsWith(subject + ': ') || title.startsWith(subject + ' / ')) return '';
    const ids = title.match(/(?:#\d+|\b[A-Z]{1,10}-?\d{2,})\b/gu) || [];
    if (ids.some(id => !subject.includes(id))) return '';
    if (subject.length > 28 && segments.length > 1 &&
        useful(segments[0]) && segments[0].length <= 24 &&
        subject.startsWith(segments[0] + ' — ') && !ids.length)
      subject = segments[0];
  }
  // A trailing ticket or record number is often the only difference
  // between tabs whose first line is otherwise identical.
  const trailing = subject.match(/^(.{14,})\s+(#\d+|[A-Z]{1,10}-?\d{2,})$/u);
  if (trailing && !pr) subject = trailing[2] + ' · ' + trailing[1];
  if (!useful(subject) || subject === title || subject.length > 160) return '';
  return subject;
})())JS";

class PageName final : public content::DocumentUserData<PageName> {
 public:
  GURL url;
  std::u16string original;
  std::u16string label;
  bool use_original = false;

 private:
  explicit PageName(content::RenderFrameHost* frame)
      : DocumentUserData(frame) {}
  friend class content::DocumentUserData<PageName>;
  DOCUMENT_USER_DATA_KEY_DECL();
};
DOCUMENT_USER_DATA_KEY_IMPL(PageName);

bool Eligible(content::WebContents* tab) {
  return tab && !tab->IsBeingDestroyed() && !tab->IsCrashed() &&
         !tab->GetBrowserContext()->IsOffTheRecord() &&
         tab->GetLastCommittedURL().SchemeIsHTTPOrHTTPS() &&
         tab->GetVisibleURL() == tab->GetLastCommittedURL() &&
         tab->GetContentsMimeType() == "text/html" &&
         tab->GetPrimaryMainFrame()->IsRenderFrameLive() &&
         !tab->GetPrimaryMainFrame()->IsErrorDocument();
}
}  // namespace

SmartTabNames::SmartTabNames(base::RepeatingClosure changed)
    : changed_(std::move(changed)) {}
SmartTabNames::~SmartTabNames() = default;

void SmartTabNames::Track(content::WebContents* active) {
  if (active == web_contents()) {
    return;
  }
  timer_.Stop();
  weak_factory_.InvalidateWeakPtrs();
  Observe(active);
  if (active) {
    Schedule();
  }
}

bool SmartTabNames::UsingOriginal(content::WebContents* tab) const {
  if (!Eligible(tab))
    return false;
  auto* name = PageName::GetForCurrentDocument(tab->GetPrimaryMainFrame());
  return name && name->use_original && name->url == tab->GetLastCommittedURL();
}

void SmartTabNames::SetUseOriginal(content::WebContents* tab, bool original) {
  if (original ? LabelFor(tab).empty() : !UsingOriginal(tab))
    return;
  auto* name = PageName::GetForCurrentDocument(tab->GetPrimaryMainFrame());
  name->use_original = original;
  changed_.Run();
}

std::u16string SmartTabNames::LabelFor(content::WebContents* tab) const {
  if (!web_contents() || !Eligible(tab)) {
    return {};
  }
  auto* name = PageName::GetForCurrentDocument(tab->GetPrimaryMainFrame());
  if (!name || name->use_original || name->url != tab->GetLastCommittedURL() ||
      name->original != tab->GetTitle()) {
    return {};
  }
  return name->label;
}

void SmartTabNames::WebContentsDestroyed() {
  Track(nullptr);
}
void SmartTabNames::DidFinishNavigation(content::NavigationHandle* nav) {
  if (nav->IsInPrimaryMainFrame() && nav->HasCommitted()) {
    Schedule();
    changed_.Run();
  }
}
void SmartTabNames::DocumentOnLoadCompletedInPrimaryMainFrame() {
  Schedule();
}
void SmartTabNames::TitleWasSet(content::NavigationEntry*) {
  Schedule();
}
void SmartTabNames::Schedule() {
  weak_factory_.InvalidateWeakPtrs();
  timer_.Start(FROM_HERE, base::Milliseconds(350), this,
               &SmartTabNames::Sample);
}
void SmartTabNames::Sample() {
  auto* tab = web_contents();
  if (!Eligible(tab)) {
    return;
  }
  auto* frame = tab->GetPrimaryMainFrame();
  frame->ExecuteJavaScriptInIsolatedWorld(
      kLocalName,
      base::BindOnce(
          [](base::WeakPtr<SmartTabNames> self, content::WeakDocumentPtr doc,
             GURL url, std::u16string title, base::Value result) {
            if (!self || !result.is_string() ||
                result.GetString().size() > 640) {
              return;
            }
            auto* tab = self->web_contents();
            if (!Eligible(tab) ||
                tab->GetPrimaryMainFrame() != doc.AsRenderFrameHostIfValid() ||
                tab->GetLastCommittedURL() != url || tab->GetTitle() != title) {
              return;
            }
            auto* name = PageName::GetOrCreateForCurrentDocument(
                tab->GetPrimaryMainFrame());
            const auto previous = self->LabelFor(tab);
            if (name->url != url)
              name->use_original = false;
            name->url = std::move(url);
            name->original = std::move(title);
            name->label = base::UTF8ToUTF16(result.GetString());
            if (previous != self->LabelFor(tab)) {
              self->changed_.Run();
            }
          },
          weak_factory_.GetWeakPtr(), frame->GetWeakDocumentPtr(),
          tab->GetLastCommittedURL(), tab->GetTitle()),
      ISOLATED_WORLD_ID_CHROME_INTERNAL);
}
}  // namespace personal
