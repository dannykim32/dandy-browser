// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "base/test/run_until.h"
#include "base/uuid.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_live_tab_context.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/history/core/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/core/tab_restore_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/common/extension.h"
#include "extensions/test/test_extension_dir.h"
#include "net/test/embedded_test_server/controllable_http_response.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/base_window.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"

namespace personal {
namespace {
views::View* Named(views::View* root, std::u16string_view name) {
  if (!root->GetVisible())
    return nullptr;
  if (root->GetViewAccessibility().GetCachedName() == name)
    return root;
  for (const auto& child : root->children())
    if (auto* result = Named(child, name))
      return result;
  return nullptr;
}
class TemporaryClearBrowserTest : public InProcessBrowserTest {
 public:
  TemporaryClearBrowserTest() { UseSoftwareCompositing(); }

 protected:
  void ToggleClear(BrowserWindowInterface* browser, bool undo) {
    auto* view = BrowserView::GetBrowserViewForBrowser(browser);
    ASSERT_TRUE(base::test::RunUntil([&] {
      return Named(view, undo ? u"Undo clear of Temporary tabs"
                              : u"Clear Temporary tabs");
    }));
    ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
        ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN)));
  }
  GURL ExtensionPage() {
    directory_.WriteManifest(
        R"({"manifest_version":3,"name":"Clear callback QA",
      "version":"1.0","permissions":["storage"]})");
    directory_.WriteFile(FILE_PATH_LITERAL("page.html"),
                         "<!doctype html><title>Callback QA</title><p>QA</p>");
    extensions::ChromeTestExtensionLoader loader(browser()->GetProfile());
    auto extension = loader.LoadExtension(directory_.UnpackedPath());
    return extension ? extension->GetResourceURL("page.html") : GURL();
  }
  void StartAudio(content::WebContents* contents) {
    // Keep this acceptance run silent while exercising an actual audio graph.
    contents->SetAudioMuted(true);
    ASSERT_EQ("running", content::EvalJs(contents, R"(
      (async () => {
        window.qaAudio = new AudioContext();
        window.qaOscillator = qaAudio.createOscillator();
        qaOscillator.connect(qaAudio.destination);
        qaOscillator.start();
        await qaAudio.resume();
        return qaAudio.state;
      })()
    )"));
  }
  extensions::TestExtensionDir directory_;
};

IN_PROC_BROWSER_TEST_F(TemporaryClearBrowserTest,
                       PendingPageWithoutHistoryIsNotTreatedAsNewTab) {
  net::test_server::ControllableHttpResponse slow(embedded_test_server(),
                                                  "/pending-clear");
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* strip = browser()->GetTabStripModel();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  strip->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  ASSERT_EQ(1, strip->count());
  auto* original = strip->GetActiveWebContents();
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      prefs::kSavingBrowserHistoryDisabled, true);
  const GURL destination = embedded_test_server()->GetURL("/pending-clear");
  original->GetController().LoadURL(destination, content::Referrer(),
                                    ui::PAGE_TRANSITION_TYPED, {});
  slow.WaitForRequest();
  ASSERT_EQ(destination, original->GetVisibleURL());
  ToggleClear(browser(), false);
  EXPECT_EQ(1, strip->count());
  EXPECT_EQ(original, strip->GetActiveWebContents());
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  EXPECT_FALSE(Named(view, u"Undo clear of Temporary tabs"));
  EXPECT_TRUE(
      Named(view, u"One temporary tab could not be saved for recovery."));
  slow.Send(net::HTTP_OK, "text/html", "<title>Pending Clear QA</title>");
  slow.Done();
  ASSERT_TRUE(content::WaitForLoadStop(original));
  EXPECT_EQ(destination, original->GetLastCommittedURL());
}

IN_PROC_BROWSER_TEST_F(TemporaryClearBrowserTest,
                       ClickClearKeepsProtectedPageAndUndoRestoresSibling) {
  auto* strip = browser()->GetTabStripModel();
  auto* original = strip->GetActiveWebContents();
  ASSERT_TRUE(
      content::NavigateToURL(original, GURL("data:text/html,ordinary")));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto* protected_page = strip->GetActiveWebContents();
  ASSERT_TRUE(
      content::NavigateToURL(protected_page, GURL("data:text/html,protected")));
  ASSERT_TRUE(content::ExecJs(protected_page, "window.onpagehide = () => {};"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return protected_page->NeedToFireBeforeUnloadOrUnloadEvents(); }));
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* clear = Named(view, u"Clear Temporary tabs");
  ASSERT_TRUE(clear);
  views::test::ButtonTestApi(views::Button::AsButton(clear))
      .NotifyDefaultMouseClick();
  ASSERT_EQ(strip->count(), 1);
  EXPECT_EQ(strip->GetActiveWebContents(), protected_page);
  EXPECT_TRUE(Named(view, u"Some pages need to be closed individually."));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return Named(view, u"Undo clear of Temporary tabs"); }));
  auto* undo = Named(view, u"Undo clear of Temporary tabs");
  views::test::ButtonTestApi(views::Button::AsButton(undo))
      .NotifyDefaultMouseClick();
  ASSERT_EQ(strip->count(), 2);
  EXPECT_EQ(strip->GetWebContentsAt(0), original);
  EXPECT_EQ(strip->GetActiveWebContents(), protected_page);
}

IN_PROC_BROWSER_TEST_F(TemporaryClearBrowserTest,
                       RefusedClearPreservesOldNativeHistoryAtCapacity) {
  net::test_server::ControllableHttpResponse slow(embedded_test_server(),
                                                  "/pending-after-first");
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* strip = browser()->GetTabStripModel();
  auto* history =
      TabRestoreServiceFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(history);
  history->ClearEntries();
  auto* context = BrowserLiveTabContext::From(browser());
  ASSERT_TRUE(context);
  for (int i = 0; i < 25; ++i) {
    ASSERT_TRUE(content::NavigateToURL(
        strip->GetActiveWebContents(),
        GURL("data:text/html,<title>Old recovery " + std::to_string(i) +
             "</title>")));
    ASSERT_TRUE(history->CreateHistoricalTab(context->GetLiveTabAt(0), 0));
    chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
    strip->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
    ASSERT_EQ(strip->count(), 1);
  }
  ASSERT_EQ(history->entries().size(), 25u);
  const auto oldest_id = history->entries().back()->id;
  ASSERT_TRUE(content::NavigateToURL(
      strip->GetActiveWebContents(),
      GURL("data:text/html,<title>Clear first</title>")));
  auto* first = strip->GetActiveWebContents();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto* pending = strip->GetActiveWebContents();
  const GURL destination =
      embedded_test_server()->GetURL("/pending-after-first");
  pending->GetController().LoadURL(destination, content::Referrer(),
                                   ui::PAGE_TRANSITION_TYPED, {});
  slow.WaitForRequest();
  ASSERT_EQ(pending->GetVisibleURL(), destination);

  ToggleClear(browser(), false);
  EXPECT_EQ(strip->count(), 2);
  EXPECT_EQ(strip->GetWebContentsAt(0), first);
  EXPECT_EQ(strip->GetWebContentsAt(1), pending);
  EXPECT_TRUE(Named(BrowserView::GetBrowserViewForBrowser(browser()),
                    u"One temporary tab could not be saved for recovery."));
  EXPECT_EQ(history->entries().size(), 25u);
  EXPECT_EQ(history->entries().back()->id, oldest_id);
  slow.Send(net::HTTP_OK, "text/html", "<title>Finished pending</title>");
  slow.Done();
  ASSERT_TRUE(content::WaitForLoadStop(pending));
}

IN_PROC_BROWSER_TEST_F(TemporaryClearBrowserTest,
                       ExtensionCallbacksSurviveClearAndUndo) {
  const GURL url = ExtensionPage();
  ASSERT_TRUE(url.is_valid());
  auto* strip = browser()->GetTabStripModel();
  auto* original = strip->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(original, url));
  ToggleClear(browser(), false);
  ASSERT_EQ(1, strip->count());
  ASSERT_NE(original, strip->GetActiveWebContents());
  EXPECT_EQ(true, content::EvalJs(original, R"(
    (async () => {
      await chrome.runtime.getPlatformInfo();
      await chrome.tabs.getCurrent();
      await chrome.storage.local.set({clear_qa: 'retained'});
      return (await chrome.storage.local.get('clear_qa')).clear_qa === 'retained';
    })()
  )"));
  ToggleClear(browser(), true);
  ASSERT_EQ(1, strip->count());
  EXPECT_EQ(original, strip->GetActiveWebContents());
  EXPECT_EQ("retained",
            content::EvalJs(
                original,
                "chrome.storage.local.get('clear_qa').then(v => v.clear_qa)"));
  EXPECT_EQ(
      true,
      content::EvalJs(
          original,
          "chrome.tabs.getCurrent().then(tab => Number.isInteger(tab.id))"));
}

IN_PROC_BROWSER_TEST_F(TemporaryClearBrowserTest,
                       AudioGraphSurvivesClearAndUndo) {
  embedded_test_server()->ServeFilesFromSourceDirectory(
      "personal/tests/fixtures");
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* strip = browser()->GetTabStripModel();
  auto* original = strip->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      original, embedded_test_server()->GetURL("/model_page.html")));
  StartAudio(original);
  ToggleClear(browser(), false);
  ASSERT_NE(original, strip->GetActiveWebContents());
  EXPECT_EQ(true, content::EvalJs(original, R"(
    (async () => {
      const before = qaAudio.currentTime;
      await new Promise(resolve => setTimeout(resolve, 120));
      return qaAudio.state === 'running' && qaAudio.currentTime > before;
    })()
  )"));
  ToggleClear(browser(), true);
  EXPECT_EQ(original, strip->GetActiveWebContents());
  EXPECT_EQ("running", content::EvalJs(original, "qaAudio.state"));
  EXPECT_EQ(
      true,
      content::EvalJs(
          original, "qaAudio.close().then(() => qaAudio.state === 'closed')"));
}

IN_PROC_BROWSER_TEST_F(TemporaryClearBrowserTest,
                       ClosingOwnerReleasesHeldExtensionAndAudioTabs) {
  const GURL extension_url = ExtensionPage();
  ASSERT_TRUE(extension_url.is_valid());
  embedded_test_server()->ServeFilesFromSourceDirectory(
      "personal/tests/fixtures");
  ASSERT_TRUE(embedded_test_server()->Start());
  BrowserWindowCreateParams params(browser()->GetProfile(), true);
  params.personal_space_id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  auto* extra = CreateBrowserWindow(std::move(params));
  ASSERT_TRUE(extra);
  ASSERT_TRUE(AddTabAtIndexToBrowser(extra, 0, extension_url,
                                     ui::PAGE_TRANSITION_AUTO_TOPLEVEL));
  auto* strip = extra->GetTabStripModel();
  auto extension_contents = strip->GetActiveWebContents()->GetWeakPtr();
  ASSERT_TRUE(AddTabAtIndexToBrowser(
      extra, 1, embedded_test_server()->GetURL("/model_page.html"),
      ui::PAGE_TRANSITION_AUTO_TOPLEVEL));
  auto audio_contents = strip->GetActiveWebContents()->GetWeakPtr();
  StartAudio(audio_contents.get());
  extra->GetWindow()->Show();
  ToggleClear(extra, false);
  ASSERT_EQ(1, strip->count());
  ASSERT_TRUE(extension_contents);
  ASSERT_TRUE(audio_contents);
  EXPECT_TRUE(content::ExecJs(extension_contents.get(), R"(
    setInterval(() => chrome.storage.local.set({callback_qa: Date.now()}), 20);
  )"));
  auto closed = extra->GetWeakPtr();
  CloseBrowserSynchronously(extra);
  EXPECT_FALSE(closed);
  EXPECT_FALSE(extension_contents);
  EXPECT_FALSE(audio_contents);
  content::RunAllTasksUntilIdle();
}
}  // namespace
}  // namespace personal
