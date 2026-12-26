// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_notices.h"

#include <atomic>
#include <string>

#include "base/functional/bind.h"
#include "base/i18n/time_formatting.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/history/core/browser/history_service.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/url_loader_interceptor.h"
#include "personal/sidebar.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/models/menu_model.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/dialog_delegate.h"

namespace personal::notices {
namespace {
std::string Entry(std::string host, base::Time added) {
  return R"({"Domain":")" + host + R"(","AddedDate":")" +
         base::TimeFormatAsIso8601(added).substr(0, 19) +
         R"(Z","IsVerified":true,
      "IsFabricated":false,"IsSensitive":false,"IsRetired":false,
      "IsSpamList":false,"IsMalware":false,"IsStealerLog":false})";
}

views::Button* NoticeButton(views::View* view) {
  if (!view->GetVisible()) {
    return nullptr;
  }
  if (view->GetViewAccessibility().GetCachedName() == u"Site security notice") {
    return views::Button::AsButton(view);
  }
  for (auto child : view->children()) {
    if (auto* button = NoticeButton(child)) {
      return button;
    }
  }
  return nullptr;
}

views::DialogDelegate* FindDialog(BrowserView* view,
                                  std::u16string_view title) {
  for (auto widget :
       views::Widget::GetAllOwnedWidgets(view->GetWidget()->GetNativeView())) {
    if (!widget->IsClosed() && widget->widget_delegate() &&
        widget->widget_delegate()->GetWindowTitle().starts_with(title)) {
      return widget->widget_delegate()->AsDialogDelegate();
    }
  }
  return nullptr;
}

class SiteNoticesTest : public InProcessBrowserTest {
 public:
  SiteNoticesTest() { UseSoftwareCompositing(); }
};

IN_PROC_BROWSER_TEST_F(SiteNoticesTest, ReportProblemRequiresConfirmation) {
  auto* root = BrowserView::GetBrowserViewForBrowser(browser());
  auto* menu = SpaceOptionsForTesting(browser());
  ASSERT_TRUE(menu);
  size_t index = 0;
  while (index < menu->GetItemCount() &&
         menu->GetLabelAt(index) != u"Report a problem…")
    ++index;
  ASSERT_LT(index, menu->GetItemCount());
  ASSERT_TRUE(menu->IsEnabledAt(index));
  auto* tabs = browser()->GetTabStripModel();
  const int before = tabs->count();
  menu->ActivatedAt(index);
  const auto* title = u"Report a problem";
  ASSERT_TRUE(base::test::RunUntil([&] { return FindDialog(root, title); }));
  EXPECT_EQ(before, tabs->count());
  FindDialog(root, title)->CancelDialog();
  ASSERT_TRUE(base::test::RunUntil([&] { return !FindDialog(root, title); }));
  EXPECT_EQ(before, tabs->count());
}

IN_PROC_BROWSER_TEST_F(SiteNoticesTest, OnlyFreshVerifiedDomains) {
  const auto now = base::Time::Now();
  const auto recent = now - base::Days(1);
  auto parse = [&](std::string item) {
    return ParseReports("[" + item + "]", now);
  };
  EXPECT_EQ(1u, parse(Entry("example.com", recent)).size());
  EXPECT_TRUE(ParseReports("error", now).empty());
  EXPECT_TRUE(parse("{}").empty());
  EXPECT_TRUE(parse(Entry("example.com", now - base::Days(15))).empty());
  EXPECT_TRUE(parse(Entry("example.com", now + base::Days(1))).empty());
  for (auto host :
       {"", "com", "co.uk", "example.com/path", "127.0.0.1", "github.io",
        "private.example.com", "site.github.io", "evil@site.com"}) {
    EXPECT_TRUE(parse(Entry(host, recent)).empty()) << host;
  }
  for (std::string flag :
       {"IsVerified", "IsSensitive", "IsSpamList", "IsStealerLog", "IsRetired",
        "IsMalware", "IsFabricated"}) {
    auto item = Entry("example.com", recent);
    auto pos = item.find(flag) + flag.size() + 2;
    item.replace(pos, flag == "IsVerified" ? 4 : 5,
                 flag == "IsVerified" ? "false" : "true");
    EXPECT_TRUE(parse(item).empty()) << flag;
  }
}

IN_PROC_BROWSER_TEST_F(SiteNoticesTest, ConsentLocalHistoryAndDismissal) {
  Profile* profile = browser()->GetProfile();
  auto* service = HistoryServiceFactory::GetForProfile(
      profile, ServiceAccessType::EXPLICIT_ACCESS);
  ASSERT_TRUE(service);
  const auto now = base::Time::Now();
  service->AddPage(GURL("https://sub.example.org/private?q=secret"),
                   now - base::Days(89), history::SOURCE_BROWSED);
  service->AddPage(GURL("https://example.net/"), now - base::Days(91),
                   history::SOURCE_BROWSED);
  service->AddPage(GURL("https://example.com/"), now - base::Days(4),
                   history::SOURCE_FIREFOX_IMPORTED);
  const auto body = "[" + Entry("example.net", now - base::Days(4)) + "," +
                    Entry("example.com", now - base::Days(3)) + "," +
                    Entry("example.org", now - base::Days(2)) + "]";
  std::atomic<int> count{0};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& r = params->url_request;
        if (r.url.host() != "haveibeenpwned.com") {
          return false;
        }
        ++count;
        EXPECT_EQ(GURL("https://haveibeenpwned.com/api/v3/breaches"), r.url);
        EXPECT_EQ("GET", r.method);
        EXPECT_FALSE(r.request_body);
        EXPECT_TRUE(r.referrer.is_empty());
        EXPECT_TRUE(r.skip_service_worker);
        EXPECT_EQ(network::mojom::CredentialsMode::kOmit, r.credentials_mode);
        EXPECT_EQ(network::mojom::RedirectMode::kError, r.redirect_mode);
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: application/json\n\n", body,
            params->client.get());
        return true;
      }));
  auto* incognito = profile->GetPrimaryOTRProfile(true);
  EXPECT_FALSE(Enabled(profile));
  SetEnabled(incognito, true);
  EXPECT_FALSE(Enabled(incognito));
  EXPECT_FALSE(Pending(incognito));
  EXPECT_EQ(0, count.load());
  bool notified = false;
  auto sub = Observe(profile, base::BindLambdaForTesting([&] {
                       notified = Pending(profile).has_value();
                     }));
  auto* root = BrowserView::GetBrowserViewForBrowser(browser());
  EXPECT_FALSE(NoticeButton(root));
  auto* menu = SpaceOptionsForTesting(browser());
  ASSERT_TRUE(menu);
  size_t index = 0;
  while (index < menu->GetItemCount() &&
         menu->GetLabelAt(index) != u"Site breach notices…") {
    ++index;
  }
  ASSERT_LT(index, menu->GetItemCount());
  ASSERT_TRUE(menu->IsEnabledAt(index));
  menu->ActivatedAt(index);
  const auto* title = u"Turn on site breach notices?";
  ASSERT_TRUE(base::test::RunUntil([&] { return FindDialog(root, title); }));
  EXPECT_EQ(0, count.load());
  EXPECT_FALSE(Enabled(profile));
  FindDialog(root, title)->AcceptDialog();
  ASSERT_TRUE(Enabled(profile));
  SetEnabled(profile, true);
  ASSERT_TRUE(base::test::RunUntil([&] { return notified; }));
  ASSERT_TRUE(Pending(profile));
  EXPECT_EQ("example.org", Pending(profile)->domain);
  EXPECT_FALSE(Pending(incognito));
  EXPECT_EQ(1, count.load());
  auto* notice = NoticeButton(root);
  ASSERT_TRUE(notice);
  views::test::ButtonTestApi(notice).NotifyDefaultMouseClick();
  const auto* report = u"New breach report for example.org";
  ASSERT_TRUE(base::test::RunUntil([&] { return FindDialog(root, report); }));
  FindDialog(root, report)->CancelDialog();
  EXPECT_FALSE(NoticeButton(root));
  EXPECT_FALSE(Pending(profile));
  EXPECT_FALSE(notified);
  EXPECT_GE(profile->GetPrefs()->GetTime("dandy.site_notices_seen"), now);
  SetEnabled(profile, false);
  EXPECT_FALSE(profile->GetPrefs()->HasPrefPath("dandy.site_notices_seen"));
  SetEnabled(profile, true);
  ASSERT_TRUE(base::test::RunUntil([&] { return notified; }));
  ASSERT_TRUE(NoticeButton(root));
  views::test::ButtonTestApi(NoticeButton(root)).NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil([&] { return FindDialog(root, report); }));
  service->DeleteURLs({GURL("https://sub.example.org/private?q=secret")});
  ASSERT_TRUE(base::test::RunUntil([&] { return !notified; }));
  EXPECT_FALSE(Pending(profile));
  ASSERT_TRUE(base::test::RunUntil([&] { return !FindDialog(root, report); }));
  SetEnabled(profile, false);
}
}  // namespace
}  // namespace personal::notices
