// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "base/functional/callback_helpers.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/url_loader_interceptor.h"
#include "personal/organization_row.h"
#include "personal/smart_tab_names.h"
#include "personal/workspace.h"
#include "ui/events/event.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/view_utils.h"

namespace personal {
namespace {
views::View* FindRow(views::View* view, std::u16string_view label) {
  if (auto* row = views::AsViewClass<OrganizationRow>(view);
      row && views::AsViewClass<views::LabelButton>(row->button())->GetText() ==
                 label) {
    return row->button();
  }
  for (const auto& child : view->children()) {
    if (auto* found = FindRow(child, label)) {
      return found;
    }
  }
  return nullptr;
}

class SmartTabNamesBrowserTest : public InProcessBrowserTest {
 public:
  SmartTabNamesBrowserTest() { UseSoftwareCompositing(); }

 protected:
  views::View* Row(std::u16string_view name) {
    return FindRow(BrowserView::GetBrowserViewForBrowser(browser()), name);
  }
  WorkspaceController& Spaces() { return WorkspaceController::Get(); }
  bool Enabled() { return Spaces().SpaceForBrowser(browser()).smart_tab_names; }
};

IN_PROC_BROWSER_TEST_F(SmartTabNamesBrowserTest, PRE_PersistsSetting) {
  EXPECT_FALSE(Enabled());
  Spaces().SetSmartTabNames(browser(), true);
  EXPECT_TRUE(Enabled());
  Spaces().Rename(browser(), "Projects");
  EXPECT_TRUE(Enabled());
}

IN_PROC_BROWSER_TEST_F(SmartTabNamesBrowserTest, PersistsSetting) {
  EXPECT_TRUE(Enabled());
  Spaces().SetSmartTabNames(browser(), false);
  EXPECT_FALSE(Enabled());
}

IN_PROC_BROWSER_TEST_F(SmartTabNamesBrowserTest, LivePageAndHistory) {
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [](content::URLLoaderInterceptor::RequestParams* params) {
        if (params->url_request.url.host() != "titles.test") {
          return false;
        }
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
            "<title>Dashboard</title><nav><h1>Navigation</h1></nav><main>"
            "<h1 hidden>Hidden label</h1><h1 contenteditable>Draft</h1>"
            "<h1><input>Editor</h1><h1 id='name'>Q4 invoices</h1></main>",
            params->client.get());
        return true;
      }));
  auto* tab = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(tab, GURL("https://titles.test/start")));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return Row(u"Dashboard") != nullptr; }));
  EXPECT_FALSE(Enabled());
  Spaces().SetSmartTabNames(browser(), true);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return Row(u"Q4 invoices") != nullptr; }));
  EXPECT_TRUE(Row(u"Q4 invoices")->GetTooltipText().starts_with(u"Dashboard"));
  EXPECT_EQ(u"Q4 invoices",
            Row(u"Q4 invoices")->GetViewAccessibility().GetCachedName());
  EXPECT_EQ(u"Dashboard", tab->GetTitle());
  EXPECT_TRUE(Row(u"Q4 invoices")->GetTooltipText().contains(u"Smart name"));
  EXPECT_TRUE(Row(u"Q4 invoices")
                  ->GetViewAccessibility()
                  .GetCachedDescription()
                  .contains(u"Original title: Dashboard"));
  SmartTabNames names(base::DoNothing());
  names.Track(tab);
  EXPECT_EQ(names.LabelFor(tab), u"Q4 invoices");
  names.SetUseOriginal(tab, true);
  EXPECT_TRUE(names.UsingOriginal(tab));
  EXPECT_TRUE(names.LabelFor(tab).empty());
  names.SetUseOriginal(tab, false);
  EXPECT_EQ(names.LabelFor(tab), u"Q4 invoices");
  names.SetUseOriginal(tab, true);
  ASSERT_TRUE(content::ExecJs(tab, R"JS(
    const h = document.getElementById('name');
    history.pushState({}, '', '/old');
    h.textContent = 'Stale results';
    history.pushState({}, '', '/reports');
    h.textContent = 'Delivery reports';
  )JS"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return Row(u"Delivery reports") != nullptr; }));
  EXPECT_EQ(u"Delivery reports",
            Row(u"Delivery reports")->GetViewAccessibility().GetCachedName());
  EXPECT_FALSE(Row(u"Stale results"));
  EXPECT_FALSE(names.UsingOriginal(tab));
  ASSERT_TRUE(content::ExecJs(tab, "document.title = '(3) Inbox'"));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return Row(u"(3) Inbox") != nullptr; }));
  ASSERT_TRUE(content::ExecJs(tab, "document.title = 'Overview'"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return Row(u"Delivery reports") != nullptr; }));
  Spaces().SetSmartTabNames(browser(), false);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return Row(u"Overview") != nullptr; }));
  EXPECT_FALSE(Row(u"Delivery reports"));
}
IN_PROC_BROWSER_TEST_F(SmartTabNamesBrowserTest, ExplicitNameWins) {
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [](content::URLLoaderInterceptor::RequestParams* params) {
        if (params->url_request.url.host() != "tickets.test") {
          return false;
        }
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
            "<title>Issues</title><main><h1>Fix checkout flow "
            "UX-101</h1></main>",
            params->client.get());
        return true;
      }));
  Spaces().SetSmartTabNames(browser(), true);
  auto* tab = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(tab, GURL("https://tickets.test/a")));
  constexpr char16_t label[] = u"UX-101 · Fix checkout flow";
  ASSERT_TRUE(base::test::RunUntil([&] { return Row(label) != nullptr; }));
  auto* button = Row(label);
  auto* row = views::AsViewClass<OrganizationRow>(button->parent());
  ASSERT_TRUE(row);
  ASSERT_TRUE(button->OnMousePressed(ui::MouseEvent(
      ui::EventType::kMousePressed, gfx::PointF(), gfx::PointF(),
      base::TimeTicks::Now(), ui::EF_LEFT_MOUSE_BUTTON | ui::EF_IS_DOUBLE_CLICK,
      ui::EF_LEFT_MOUSE_BUTTON)));
  auto* editor = views::AsViewClass<views::Textfield>(row->children().back());
  ASSERT_TRUE(editor);
  EXPECT_EQ(editor->GetText(), u"Issues");
  editor->SetText(u"Saved by me");
  ASSERT_TRUE(row->HandleKeyEvent(
      editor,
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE)));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return Row(u"Saved by me") != nullptr; }));
  EXPECT_FALSE(Row(label));
  EXPECT_FALSE(Row(u"Saved by me")->GetTooltipText().contains(u"Smart name"));
  EXPECT_EQ(tab->GetTitle(), u"Issues");
}

}  // namespace
}  // namespace personal
