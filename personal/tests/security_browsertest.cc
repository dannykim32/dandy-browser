// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/security_interstitials/content/security_interstitial_tab_helper.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/site_instance.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace personal {
namespace {
class BrowserSecurityTest : public InProcessBrowserTest {
 public:
  BrowserSecurityTest() { UseSoftwareCompositing(); }
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*.test", "127.0.0.1");
  }
};

IN_PROC_BROWSER_TEST_F(BrowserSecurityTest, CrossSiteFramesRemainIsolated) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  const auto first =
      embedded_test_server()->GetURL("first.test", "/title1.html");
  const auto second =
      embedded_test_server()->GetURL("second.test", "/title2.html");
  ASSERT_TRUE(content::NavigateToURL(contents, first));
  ASSERT_TRUE(content::ExecJs(contents, R"(
    const frame = document.createElement('iframe');
    frame.id = 'isolated'; document.body.append(frame);
  )"));
  ASSERT_TRUE(content::NavigateIframeToURL(contents, "isolated", second));
  auto* main = contents->GetPrimaryMainFrame();
  auto* child = content::ChildFrameAt(main, 0);
  ASSERT_TRUE(child);
  EXPECT_NE(main->GetSiteInstance(), child->GetSiteInstance());
  EXPECT_NE(main->GetProcess(), child->GetProcess());
  EXPECT_EQ("SecurityError", content::EvalJs(contents, R"(
    try { document.querySelector('iframe').contentWindow.document.title; }
    catch (error) { error.name; }
  )"));
}

IN_PROC_BROWSER_TEST_F(BrowserSecurityTest, ExpiredCertificateRemainsBlocked) {
  net::EmbeddedTestServer server(net::EmbeddedTestServer::TYPE_HTTPS);
  server.SetSSLConfig(net::EmbeddedTestServer::CERT_EXPIRED);
  server.ServeFilesFromSourceDirectory("chrome/test/data");
  ASSERT_TRUE(server.Start());
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  const auto url = server.GetURL("/title1.html");
  EXPECT_FALSE(content::NavigateToURL(contents, url));
  auto* interstitial =
      security_interstitials::SecurityInterstitialTabHelper::FromWebContents(
          contents);
  ASSERT_TRUE(interstitial);
  EXPECT_TRUE(interstitial->IsDisplayingInterstitial());
  EXPECT_NE(u"Title Of Awesomeness", contents->GetTitle());
  // Never bypass the warning. A normal subsequent navigation must recover.
  ASSERT_TRUE(content::NavigateToURL(contents, GURL("about:blank")));
  EXPECT_FALSE(interstitial->IsDisplayingInterstitial());
}
}  // namespace
}  // namespace personal
