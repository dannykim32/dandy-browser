// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/test/run_until.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/interactive_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "extensions/test/test_extension_dir.h"
#include "personal/tests/browser_accessibility.h"
#include "personal/workspace.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/accessibility/accessibility_switches.h"

namespace personal {
namespace {
class StartPageBrowserTest : public InProcessBrowserTest {
 public:
  StartPageBrowserTest() { UseSoftwareCompositing(); }
  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    command_line->AppendSwitch(switches::kForceRendererAccessibility);
  }
};

IN_PROC_BROWSER_TEST_F(StartPageBrowserTest, TourIsLocalAndReversible) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("chrome://newtab/")));
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  EXPECT_EQ(true, content::EvalJs(contents, R"JS(
    (async () => {
      const follow = async link => {
        const changed = new Promise(resolve =>
            addEventListener('hashchange', resolve, {once: true}));
        link.click();
        await changed;
      };
      let current = document.querySelector('main');
      for (const id of ['spaces', 'privacy', 'assistants', 'privacy', 'spaces']) {
        await follow(current.querySelector('a[href="#' + id + '"]'));
        current = document.getElementById(id);
        if (id === 'privacy' && (!current.innerText.includes('off by default') ||
            !current.innerText.includes('Google Safe Browsing'))) return false;
        if (!current.offsetHeight || document.querySelector('main').offsetHeight ||
            document.querySelectorAll('section:target').length !== 1)
          return false;
        current.querySelector('summary').click();
        if (!current.querySelector('details').open) return false;
        current.querySelector('summary').click();
      }
      await follow(document.querySelector('header a'));
      return !!document.querySelector('main').offsetHeight &&
          !document.querySelector('article').offsetHeight &&
          !document.querySelector('script,iframe') &&
          performance.getEntriesByType('resource').every(
              entry => entry.name.startsWith('chrome://'));
    })()
  )JS"));
}

IN_PROC_BROWSER_TEST_F(StartPageBrowserTest, StaticPageAndSpaceWindowLabels) {
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("chrome://newtab/")));
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_FALSE(test::SnapshotPage(contents).nodes.empty());
  EXPECT_EQ(
      "New tab",
      content::EvalJs(contents, "document.querySelector('h1').textContent"));
  EXPECT_EQ(true, content::EvalJs(contents, R"JS(
    [...document.querySelectorAll('main li')].some(row =>
      row.textContent.includes('Find tabs in this Space') &&
      row.querySelector('kbd').textContent === '⇧ ⌘ A')
  )JS"));
  EXPECT_EQ(true, content::EvalJs(contents, R"JS(
    document.images.length === 1 &&
        document.querySelector('.mark img[src="dandy.svg"]').naturalWidth > 0
  )JS"));
  EXPECT_EQ(true, content::EvalJs(contents, R"JS(
    !document.querySelector('main a[href*="modelAccess"], main [autofocus]') &&
        !document.querySelector('main').innerText.match(/assistant|Codex|Claude/) &&
        document.querySelectorAll('article[aria-label="Dandy tour"] section').length === 3 &&
        !document.querySelector('article button, article form')
  )JS"));
  EXPECT_EQ(0, content::EvalJs(contents, "document.scripts.length"));
  EXPECT_EQ(0, content::EvalJs(
                   contents,
                   "document.querySelectorAll('iframe, input').length"));
  EXPECT_EQ(1, content::EvalJs(contents, "document.styleSheets.length"));
  // Chromium's Trusted Types requirement remains active on the static page.
  EXPECT_EQ("TypeError", content::EvalJs(contents, R"(
    try {
      const script = document.createElement('script');
      script.textContent = 'document.documentElement.dataset.executed="yes"';
      document.body.append(script);
      'executed';
    } catch (error) { error.name; }
  )"));
  EXPECT_EQ(
      "unset",
      content::EvalJs(contents,
                      "document.documentElement.dataset.executed || 'unset'"));
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  EXPECT_NE(std::u16string::npos,
            view->GetWindowTitle().find(u"Dandy"));
  EXPECT_NE(std::u16string::npos, view->GetWindowTitle().find(u"Personal"));
  WorkspaceController::Get().Rename(browser(), "Reading");
  EXPECT_NE(std::u16string::npos, view->GetWindowTitle().find(u"Reading"));
  EXPECT_NE(std::u16string::npos,
            view->GetAccessibleWindowTitle().find(u"Reading"));
}

IN_PROC_BROWSER_TEST_F(StartPageBrowserTest, CustomizeOpensAppearance) {
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL("chrome://newtab/")));
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  content::TestNavigationObserver observer(contents);
  ASSERT_TRUE(content::ExecJs(contents, R"JS(
    [...document.querySelectorAll('main a')].find(
        link => link.textContent.includes('Customize Dandy')).click();
  )JS"));
  observer.Wait();
  EXPECT_EQ(contents->GetLastCommittedURL(),
            GURL("chrome://settings/appearance"));
}

IN_PROC_BROWSER_TEST_F(StartPageBrowserTest, OptionalTourLinksOpenSettings) {
  for (const auto& [step, target] :
       {std::pair{"privacy", "efficiency"}, std::pair{"assistants", "modelAccess"}}) {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser(), GURL(std::string("chrome://new-tab-page/#") + step)));
    auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
    content::TestNavigationObserver observer(contents);
    ASSERT_TRUE(content::ExecJs(contents, content::JsReplace(
        "document.querySelector('#' + $1 + ' a[href^=\"chrome://settings/\"]').click()",
        step)));
    observer.Wait();
    EXPECT_EQ(contents->GetLastCommittedURL(),
              GURL(std::string("chrome://settings/") + target));
  }
}

IN_PROC_BROWSER_TEST_F(StartPageBrowserTest, UpstreamNewTabFocusesAddress) {
  auto* tabs = browser()->GetTabStripModel();
  const int before = tabs->count();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tabs->count() == before + 1 &&
           tabs->GetActiveWebContents()->GetVisibleURL().SchemeIs("chrome");
  }));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return ui_test_utils::IsViewFocused(browser(), VIEW_ID_OMNIBOX); }));
}

IN_PROC_BROWSER_TEST_F(StartPageBrowserTest, ExtensionKeepsNewTabOverride) {
  extensions::TestExtensionDir directory;
  directory.WriteManifest(
      R"({"manifest_version":3,"name":"New tab owner fixture",
    "version":"1.0","chrome_url_overrides":{"newtab":"newtab.html"}})");
  directory.WriteFile(
      FILE_PATH_LITERAL("newtab.html"),
      "<!doctype html><html><body><h1>Extension new tab</h1></body></html>");
  extensions::ChromeTestExtensionLoader loader(browser()->GetProfile());
  auto extension = loader.LoadExtension(directory.UnpackedPath());
  ASSERT_TRUE(extension);
  content::TestNavigationObserver navigation(
      GURL("chrome-extension://" + extension->id() + "/newtab.html"));
  navigation.StartWatchingNewWebContents();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  navigation.Wait();
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  // The navigation entry deliberately retains chrome://newtab as its virtual
  // URL. The actual main frame must belong to the overriding extension.
  const auto actual = contents->GetPrimaryMainFrame()->GetLastCommittedURL();
  EXPECT_TRUE(actual.SchemeIs("chrome-extension"));
  EXPECT_EQ(extension->id(), actual.host());
  EXPECT_EQ(
      "Extension new tab",
      content::EvalJs(contents, "document.querySelector('h1').textContent"));
}

IN_PROC_BROWSER_TEST_F(StartPageBrowserTest,
                       IncognitoKeepsUpstreamPageAndOwner) {
  const auto count = WorkspaceController::Get().Spaces().size();
  auto* incognito = CreateIncognitoBrowser();
  ASSERT_TRUE(incognito->GetProfile()->IsIncognitoProfile());
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(incognito, GURL("chrome://newtab/")));
  auto* contents = incognito->GetTabStripModel()->GetActiveWebContents();
  EXPECT_EQ(
      false,
      content::EvalJs(
          contents,
          "!!document.querySelector('link[href=\"personal-start.css\"]')"));
  EXPECT_EQ(count, WorkspaceController::Get().Spaces().size());
  CloseBrowserSynchronously(incognito);
}
}  // namespace
}  // namespace personal
