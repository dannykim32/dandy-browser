// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "base/functional/callback_helpers.h"
#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "chrome/grit/theme_resources.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "personal/identity.h"
#include "personal/organization_prefs.h"
#include "personal/shell_style.h"
#include "personal/split_view.h"
#include "personal/tab_shortcut_dispatch.h"
#include "personal/workspace.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/models/image_model.h"
#include "ui/views/focus/focus_manager.h"

namespace personal {
namespace {
constexpr int kSplitModifiers = ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN;
class ArcShortcutBrowserTest : public InProcessBrowserTest {
 public:
  ArcShortcutBrowserTest() { UseSoftwareCompositing(); }

 protected:
  void SetUpOnMainThread() override {
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(content::NavigateToURL(
        browser()->GetTabStripModel()->GetActiveWebContents(),
        embedded_test_server()->GetURL("/title2.html")));
    base::RunLoop().RunUntilIdle();
  }
  BrowserView* View() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }
  bool Key(ui::KeyboardCode key, int flags) {
    return View()->GetFocusManager()->ProcessAccelerator(
        ui::Accelerator(key, flags));
  }
};

IN_PROC_BROWSER_TEST_F(ArcShortcutBrowserTest, InternalPagesShowProductBadge) {
  auto* location = View()->GetLocationBarView();
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  const auto icon = [&] { return location->GetLocationIcon(base::DoNothing()); };
  const auto product = ui::ImageModel::FromResourceId(IDR_PRODUCT_LOGO_16);
  ASSERT_TRUE(product.IsImage());
  ASSERT_EQ(product.Size(), gfx::Size(16, 16));
  const auto site = icon();
  ASSERT_FALSE(site.IsEmpty());
  EXPECT_NE(site, product);
  for (const char* url : {"chrome://settings/", "chrome://version/"}) {
    ASSERT_TRUE(content::NavigateToURL(contents, GURL(url)));
    EXPECT_EQ(icon(), product);
  }
  ASSERT_TRUE(content::NavigateToURL(
      contents, embedded_test_server()->GetURL("/title2.html")));
  EXPECT_EQ(icon(), site);
}

IN_PROC_BROWSER_TEST_F(ArcShortcutBrowserTest,
                       SplitFocusCloseAndHiddenSidebar) {
  auto* tabs = browser()->GetTabStripModel();
  const auto original = TabIdentity::GetId(tabs->GetActiveWebContents());
  ASSERT_TRUE(content::ExecJs(tabs->GetActiveWebContents(),
                              "document.body.dataset.draft='retained'"));
  ASSERT_TRUE(Key(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR));
  ASSERT_TRUE(Key(ui::VKEY_OEM_PLUS, kSplitModifiers));
  ASSERT_EQ(tabs->count(), 2);
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  const auto members = SplitTabIds(browser(), tabs->active_index());
  ASSERT_EQ(members.size(), 2u);
  ASSERT_TRUE(Key(ui::VKEY_1, kSplitModifiers));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), members[0]);
  ASSERT_TRUE(Key(ui::VKEY_2, kSplitModifiers));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), members[1]);
  ASSERT_TRUE(Key(ui::VKEY_OEM_4, kSplitModifiers));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), members[0]);
  ASSERT_TRUE(Key(ui::VKEY_OEM_6, kSplitModifiers));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), members[1]);
  ASSERT_TRUE(Key(ui::VKEY_S, ui::EF_PLATFORM_ACCELERATOR));
  EXPECT_TRUE(View()->GetProperty(kShellCollapsedKey));
  ASSERT_TRUE(Key(ui::VKEY_1, kSplitModifiers));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), original);
  EXPECT_EQ(content::EvalJs(tabs->GetActiveWebContents(),
                            "document.body.dataset.draft"),
            "retained");
  ASSERT_TRUE(Key(ui::VKEY_2, kSplitModifiers));
  ASSERT_TRUE(Key(ui::VKEY_OEM_MINUS, kSplitModifiers));
  ASSERT_EQ(tabs->count(), 1);
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), original);
  EXPECT_FALSE(tabs->GetSplitForTab(0));
  // Close-pane is never a destructive alias for closing an ordinary page.
  Key(ui::VKEY_OEM_MINUS, kSplitModifiers);
  EXPECT_EQ(tabs->count(), 1);
  ASSERT_TRUE(Key(ui::VKEY_S, ui::EF_PLATFORM_ACCELERATOR));
  EXPECT_FALSE(View()->GetProperty(kShellCollapsedKey));
  OrganizationModel saved;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &saved,
                               nullptr));
  EXPECT_TRUE(saved.Find(original)->saved);
  // Closing the saved half retains its dormant pin and the other live pane.
  ASSERT_TRUE(Key(ui::VKEY_OEM_PLUS, kSplitModifiers));
  ASSERT_TRUE(Key(ui::VKEY_1, kSplitModifiers));
  ASSERT_TRUE(Key(ui::VKEY_OEM_MINUS, kSplitModifiers));
  ASSERT_EQ(tabs->count(), 1);
  EXPECT_NE(TabIdentity::GetId(tabs->GetActiveWebContents()), original);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(Key(ui::VKEY_1, ui::EF_PLATFORM_ACCELERATOR));
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), original);
  EXPECT_EQ(tabs->count(), 2);
}

IN_PROC_BROWSER_TEST_F(ArcShortcutBrowserTest,
                       NumbersCountSplitRowsAndRetainPaneFocus) {
  auto* tabs = browser()->GetTabStripModel();
  ASSERT_TRUE(Key(ui::VKEY_OEM_PLUS, kSplitModifiers));
  const auto members = SplitTabIds(browser(), tabs->active_index());
  ASSERT_EQ(members.size(), 2u);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  const auto outside = TabIdentity::GetId(tabs->GetActiveWebContents());
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(Key(ui::VKEY_1, ui::EF_PLATFORM_ACCELERATOR));
  EXPECT_NE(TabIdentity::GetId(tabs->GetActiveWebContents()), outside);
  ASSERT_TRUE(Key(ui::VKEY_1, kSplitModifiers));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), members[0]);
  ASSERT_TRUE(Key(ui::VKEY_2, ui::EF_PLATFORM_ACCELERATOR));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), outside);
  ASSERT_TRUE(Key(ui::VKEY_3, ui::EF_PLATFORM_ACCELERATOR));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), outside);
  ASSERT_TRUE(Key(ui::VKEY_1, ui::EF_PLATFORM_ACCELERATOR));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), members[0]);
  ASSERT_TRUE(Key(ui::VKEY_9, ui::EF_PLATFORM_ACCELERATOR));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), outside);
}

IN_PROC_BROWSER_TEST_F(ArcShortcutBrowserTest,
                       FocusingActivePaneLeavesTheOmnibox) {
  auto* tabs = browser()->GetTabStripModel();
  ASSERT_TRUE(Key(ui::VKEY_OEM_PLUS, kSplitModifiers));
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  for (auto key : {ui::VKEY_1, ui::VKEY_2}) {
    ASSERT_TRUE(Key(key, kSplitModifiers));
    chrome::FocusLocationBar(browser());
    auto* omnibox = View()->GetLocationBarView()->omnibox_view();
    ASSERT_TRUE(omnibox->HasFocus());
    ASSERT_TRUE(Key(key, kSplitModifiers));
    EXPECT_FALSE(omnibox->HasFocus());
    auto* page = tabs->GetActiveWebContents()->GetRenderWidgetHostView();
    ASSERT_TRUE(page);
    EXPECT_TRUE(page->HasFocus());
  }
}

IN_PROC_BROWSER_TEST_F(ArcShortcutBrowserTest,
                       NativeCommandsUseTheRegisteredOwner) {
  auto* tabs = browser()->GetTabStripModel();
  chrome::ExecuteCommand(browser(), IDC_TOGGLE_VERTICAL_TABS_COLLAPSE);
  EXPECT_TRUE(View()->GetProperty(kShellCollapsedKey));
  chrome::ExecuteCommand(browser(), IDC_TOGGLE_VERTICAL_TABS_COLLAPSE);
  EXPECT_FALSE(View()->GetProperty(kShellCollapsedKey));
  chrome::ExecuteCommand(browser(), IDC_NEW_SPLIT_TAB);
  ASSERT_EQ(tabs->count(), 2);
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  EXPECT_EQ(tabs->GetActiveWebContents()->GetLastCommittedURL(),
            GURL("chrome://newtab/"));
  EXPECT_TRUE(tabs->GetSplitForTab(0));
  chrome::ExecuteCommand(browser(), IDC_NEW_SPLIT_TAB);
  EXPECT_EQ(tabs->count(), 2);
  auto* incognito = CreateIncognitoBrowser();
  EXPECT_FALSE(
      RunTabShortcutIfRegistered(incognito, TabShortcutAction::kToggleSidebar));
  EXPECT_FALSE(
      RunTabShortcutIfRegistered(incognito, TabShortcutAction::kAddSplit));
}

IN_PROC_BROWSER_TEST_F(ArcShortcutBrowserTest,
                       PinShortcutTogglesWithoutClosingOrResettingPage) {
  auto* tabs = browser()->GetTabStripModel();
  const auto id = TabIdentity::GetId(tabs->GetActiveWebContents());
  ASSERT_TRUE(Key(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR));
  const auto next = embedded_test_server()->GetURL("/title3.html");
  ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(), next));
  ASSERT_TRUE(Key(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR));
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  ASSERT_TRUE(model.Find(id));
  EXPECT_FALSE(model.Find(id)->saved);
  EXPECT_TRUE(model.Find(id)->saved_url.empty());
  EXPECT_EQ(tabs->count(), 1);
  EXPECT_EQ(tabs->GetActiveWebContents()->GetLastCommittedURL(), next);
  ASSERT_TRUE(Key(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR));
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  EXPECT_TRUE(model.Find(id)->saved);
  EXPECT_EQ(model.Find(id)->saved_url, next.spec());
}

IN_PROC_BROWSER_TEST_F(ArcShortcutBrowserTest,
                       LayoutHoldConsumesNativeActionsWithoutMutation) {
  auto* tabs = browser()->GetTabStripModel();
  {
    auto hold = WorkspaceController::Get().PreventSwitchingDuringDrag();
    EXPECT_FALSE(Key(ui::VKEY_S, ui::EF_PLATFORM_ACCELERATOR));
    EXPECT_FALSE(Key(ui::VKEY_OEM_PLUS, kSplitModifiers));
    chrome::ExecuteCommand(browser(), IDC_TOGGLE_VERTICAL_TABS_COLLAPSE);
    chrome::ExecuteCommand(browser(), IDC_NEW_SPLIT_TAB);
    EXPECT_EQ(tabs->count(), 1);
    EXPECT_FALSE(View()->GetProperty(kShellCollapsedKey));
  }
  ASSERT_TRUE(Key(ui::VKEY_OEM_PLUS, kSplitModifiers));
  EXPECT_EQ(tabs->count(), 2);
}
}  // namespace
}  // namespace personal
