// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "base/command_line.h"
#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/interactive_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "personal/command_bar.h"
#include "personal/identity.h"
#include "personal/shell_style.h"
#include "personal/workspace.h"
#include "ui/accessibility/ax_action_data.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/base_window.h"
#include "ui/events/event.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/resize_area.h"
#include "ui/views/controls/resize_area_delegate.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace personal {
namespace {
ui::MouseEvent Mouse(ui::EventType type, float x, float y) {
  return ui::MouseEvent(
      type, gfx::PointF(x, y), gfx::PointF(x, y), base::TimeTicks::Now(),
      type == ui::EventType::kMouseReleased ? ui::EF_NONE
                                            : ui::EF_LEFT_MOUSE_BUTTON,
      ui::EF_LEFT_MOUSE_BUTTON);
}
class ResizeDelegate : public views::ResizeAreaDelegate {
 public:
  void OnResize(int amount, bool done) override {
    last_amount = amount;
    finished = done;
  }
  int last_amount = 0;
  bool finished = false;
};
class SidebarResizeBrowserTest : public InProcessBrowserTest {
 public:
  SidebarResizeBrowserTest() { UseSoftwareCompositing(); }

 protected:
  BrowserView* View() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }
  VerticalTabStripRegionView* Region() {
    return View()->vertical_tab_strip_region_view_for_testing();
  }
  void Layout() {
    View()->InvalidateLayout();
    View()->DeprecatedLayoutImmediately();
    base::RunLoop().RunUntilIdle();
  }
  void Widen(int delta, bool done) {
    Region()->OnResize(delta, done);
    Layout();
  }
  void WideWindow() {
    browser()->GetWindow()->SetBounds(gfx::Rect(0, 0, 1200, 800));
    Layout();
  }
};

views::LabelButton* FindSidebarButton(views::View* root,
                                       std::u16string_view name) {
  if (!root->GetVisible())
    return nullptr;
  if (auto* button = views::AsViewClass<views::LabelButton>(root);
      button && button->GetViewAccessibility().GetCachedName() == name)
    return button;
  for (const auto& child : root->children()) {
    if (auto* found = FindSidebarButton(child, name))
      return found;
  }
  return nullptr;
}

class ImportWelcomeBrowserTest : public SidebarResizeBrowserTest {
 public:
  void SetUpCommandLine(base::CommandLine* command) override {
    SidebarResizeBrowserTest::SetUpCommandLine(command);
    // The browser test launcher suppresses first run. Force it even on
    // restart to verify that the existing Space catalog takes precedence.
    command->AppendSwitch("force-first-run");
  }
};

// Simulate an upgrade from a version with Spaces but no tips preference.
IN_PROC_BROWSER_TEST_F(ImportWelcomeBrowserTest, PRE_PRE_UpgradeHighlights) {
  WideWindow();
  ASSERT_TRUE(FindSidebarButton(Region(), u"Dismiss beta notice"));
  EXPECT_FALSE(FindSidebarButton(Region(), u"Take the Dandy tour"));
  EXPECT_FALSE(FindSidebarButton(Region(), u"Set up Codex or Claude Code"));
  EXPECT_FALSE(FindSidebarButton(Region(), u"What’s new in Beta 19"));
  g_browser_process->local_state()->ClearPref("personal.whats_new_seen");
}

IN_PROC_BROWSER_TEST_F(ImportWelcomeBrowserTest, PRE_UpgradeHighlights) {
  WideWindow();
  EXPECT_FALSE(FindSidebarButton(Region(), u"Dismiss beta notice"));
  auto* state = g_browser_process->local_state();
  EXPECT_FALSE(state->GetBoolean("personal.show_occasional_tips"));
  EXPECT_FALSE(FindSidebarButton(Region(), u"Dismiss What’s new"));
  state->SetBoolean("personal.show_occasional_tips", true);
  Layout();
  auto* open = FindSidebarButton(Region(), u"What’s new in Beta 19");
  auto* dismiss = FindSidebarButton(Region(), u"Dismiss What’s new");
  ASSERT_TRUE(open);
  ASSERT_TRUE(dismiss);
  EXPECT_GE(open->width(), open->GetPreferredSize().width());
  EXPECT_GE(dismiss->width(), 32);
  ui::AXActionData press;
  press.action = ax::mojom::Action::kDoDefault;
  content::TestNavigationObserver navigation(
      GURL("chrome://new-tab-page/#whats-new"));
  navigation.StartWatchingNewWebContents();
  ASSERT_TRUE(open->HandleAccessibleAction(press));
  navigation.Wait();
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  EXPECT_EQ(true, content::EvalJs(contents, R"JS(
    !!document.querySelector('#whats-new:target')?.offsetHeight &&
        document.scripts.length === 0 &&
        document.querySelectorAll('#whats-new dt').length === 3 &&
        [...document.querySelectorAll('#whats-new a')].every(
            a => a.hash && document.querySelector(a.hash)) &&
        !document.querySelector('main').offsetHeight
  )JS"));
  EXPECT_FALSE(FindSidebarButton(Region(), u"Dismiss What’s new"));
  EXPECT_EQ(true, content::EvalJs(contents, R"JS(
    (async () => {
      const changed = new Promise(resolve =>
          addEventListener('hashchange', resolve, {once: true}));
      document.querySelector('#whats-new a[href="#github"]').click();
      await changed;
      const step = document.querySelector('#github:target');
      return !!step?.offsetHeight && step.closest('details').open &&
          !document.querySelector('#whats-new').offsetHeight;
    })()
  )JS"));
}

IN_PROC_BROWSER_TEST_F(ImportWelcomeBrowserTest, UpgradeHighlights) {
  WideWindow();
  EXPECT_TRUE(g_browser_process->local_state()->GetBoolean(
      "personal.show_occasional_tips"));
  EXPECT_FALSE(FindSidebarButton(Region(), u"What’s new in Beta 19"));
  EXPECT_FALSE(FindSidebarButton(Region(), u"Dismiss What’s new"));
}

IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest, PRE_DismissHighlights) {
  WideWindow();
  g_browser_process->local_state()->SetInteger("personal.whats_new_seen", 17);
}

IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest, DismissHighlights) {
  WideWindow();
  auto& workspace = WorkspaceController::Get();
  ASSERT_TRUE(workspace.OpenMirror(browser()));
  auto* mirror = workspace.MirrorPeer(browser());
  ASSERT_TRUE(mirror);
  auto* peer = BrowserView::GetBrowserViewForBrowser(mirror)
                   ->vertical_tab_strip_region_view_for_testing();
  auto* state = g_browser_process->local_state();
  EXPECT_FALSE(FindSidebarButton(peer, u"Dismiss What’s new"));
  EXPECT_FALSE(FindSidebarButton(Region(), u"Dismiss What’s new"));
  EXPECT_EQ(17, state->GetInteger("personal.whats_new_seen"));
  state->SetBoolean("personal.show_occasional_tips", true);
  Layout();
  ASSERT_TRUE(FindSidebarButton(peer, u"Dismiss What’s new"));
  auto* dismiss = FindSidebarButton(Region(), u"Dismiss What’s new");
  ASSERT_TRUE(dismiss);
  auto* tabs = browser()->GetTabStripModel();
  const int count = tabs->count();
  ui::AXActionData press;
  press.action = ax::mojom::Action::kDoDefault;
  ASSERT_TRUE(dismiss->HandleAccessibleAction(press));
  Layout();
  EXPECT_FALSE(FindSidebarButton(peer, u"Dismiss What’s new"));
  EXPECT_EQ(tabs->count(), count);
  EXPECT_EQ(19, state->GetInteger("personal.whats_new_seen"));
  state->SetBoolean("personal.show_occasional_tips", false);
  state->SetBoolean("personal.show_occasional_tips", true);
  EXPECT_FALSE(FindSidebarButton(peer, u"Dismiss What’s new"));
  EXPECT_FALSE(FindSidebarButton(Region(), u"What’s new in Beta 19"));
  EXPECT_TRUE(FindSidebarButton(Region(), u"＋ New tab"));
}

class QuietStartBrowserTest : public ImportWelcomeBrowserTest {
 public:
  QuietStartBrowserTest() { set_open_about_blank_on_browser_launch(false); }
  void SetUpDefaultCommandLine(base::CommandLine* command) override {
    ImportWelcomeBrowserTest::SetUpDefaultCommandLine(command);
    // Let Chromium run its actual first-run eligibility checks.
    command->RemoveSwitch("no-first-run");
  }
};

IN_PROC_BROWSER_TEST_F(QuietStartBrowserTest, FirstTabReadyForTyping) {
  auto* tabs = browser()->GetTabStripModel();
  ASSERT_EQ(1, tabs->count());
  auto* contents = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return ui_test_utils::IsViewFocused(browser(), VIEW_ID_OMNIBOX); }));
  EXPECT_EQ(true, content::EvalJs(contents, R"JS(
    !!document.querySelector('main a[href="chrome://settings/appearance"]')
        ?.offsetHeight && !document.querySelector('article').offsetHeight
  )JS"));
  EXPECT_FALSE(browser()->GetProfile()->GetPrefs()->GetBoolean(
      "search.suggest_enabled"));
  EXPECT_FALSE(g_browser_process->local_state()->GetBoolean(
      "personal.show_occasional_tips"));
  EXPECT_FALSE(FindSidebarButton(Region(), u"Import from Arc"));
  EXPECT_TRUE(FindSidebarButton(Region(), u"Space options"));
}

IN_PROC_BROWSER_TEST_F(ImportWelcomeBrowserTest, PRE_BetaNoticeAppearsOnce) {
  WideWindow();
  const auto spaces = WorkspaceController::Get().Spaces();
  ASSERT_EQ(1u, spaces.size());
  for (int width : {kSidebarWidth, kSidebarMaxWidth}) {
    if (width != Region()->width())
      Widen(width - Region()->width(), true);
    auto* dismiss = FindSidebarButton(Region(), u"Dismiss beta notice");
    ASSERT_TRUE(dismiss);
    EXPECT_GE(dismiss->height(), 32);
    EXPECT_TRUE(
        Region()->GetBoundsInScreen().Contains(dismiss->GetBoundsInScreen()));
  }
  ui::AXActionData press;
  press.action = ax::mojom::Action::kDoDefault;
  ASSERT_TRUE(FindSidebarButton(Region(), u"Dismiss beta notice")
                  ->HandleAccessibleAction(press));
  Layout();
  EXPECT_FALSE(FindSidebarButton(Region(), u"Dismiss beta notice"));
  EXPECT_TRUE(FindSidebarButton(Region(), u"Space options"));
  EXPECT_EQ(spaces.size(), WorkspaceController::Get().Spaces().size());
}

IN_PROC_BROWSER_TEST_F(ImportWelcomeBrowserTest, BetaNoticeAppearsOnce) {
  WideWindow();
  EXPECT_FALSE(FindSidebarButton(Region(), u"What’s new in Beta 19"));
  EXPECT_FALSE(FindSidebarButton(Region(), u"Import from Chrome"));
  EXPECT_FALSE(FindSidebarButton(Region(), u"Dismiss beta notice"));
  EXPECT_TRUE(FindSidebarButton(Region(), u"Space options"));
  EXPECT_EQ(1u, WorkspaceController::Get().Spaces().size());
}

IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest,
                       StandaloneActionsStayCenteredAsSidebarWidens) {
  WideWindow();
  ui::AXActionData activate;
  activate.action = ax::mojom::Action::kDoDefault;
  auto* add = FindSidebarButton(Region(), u"New space");
  ASSERT_TRUE(add);
  ASSERT_TRUE(add->HandleAccessibleAction(activate));
  Layout();
  for (int width : {kSidebarWidth, kSidebarMaxWidth}) {
    if (width != Region()->width())
      Widen(width - Region()->width(), true);
    ASSERT_EQ(width, Region()->width());
    for (auto name : {u"Create space", u"Cancel", u"＋ New tab",
                      u"Clear Temporary tabs", u"Space options"}) {
      SCOPED_TRACE(testing::Message() << name << " at " << width);
      auto* button = FindSidebarButton(Region(), name);
      ASSERT_TRUE(button);
      views::Label* label = nullptr;
      for (const auto& child : button->children()) {
        if (auto* text = views::AsViewClass<views::Label>(child))
          label = text;
      }
      ASSERT_TRUE(label);
      EXPECT_FALSE(label->bounds().IsEmpty());
      EXPECT_GE(label->font_list().GetFontSize(), 13);
      EXPECT_NEAR(label->bounds().CenterPoint().x(), button->width() / 2, 1);
      EXPECT_NEAR(label->bounds().CenterPoint().y(), button->height() / 2, 1);
      EXPECT_GE(label->width(), label->GetPreferredSize().width());
    }
    auto* downloads = FindSidebarButton(Region(), u"Downloads");
    auto* new_tab = FindSidebarButton(Region(), u"＋ New tab");
    ASSERT_TRUE(downloads);
    ASSERT_TRUE(new_tab);
    EXPECT_EQ(gfx::ALIGN_CENTER, downloads->GetHorizontalAlignment());
    EXPECT_TRUE(downloads->GetText().empty());
    EXPECT_FALSE(downloads->GetImage(views::Button::STATE_NORMAL).isNull());
    EXPECT_EQ(gfx::Size(34, 34), downloads->size());
    const auto corner = downloads->GetBoundsInScreen();
    const auto plus = add->GetBoundsInScreen();
    const auto tab = new_tab->GetBoundsInScreen();
    EXPECT_EQ(plus.CenterPoint().y(), corner.CenterPoint().y());
    EXPECT_LE(plus.right() + 8, corner.x());
    EXPECT_LT(tab.bottom(), corner.y());
    EXPECT_NEAR(tab.CenterPoint().x(),
                new_tab->parent()->GetBoundsInScreen().CenterPoint().x(), 1);
    EXPECT_EQ(tab.right() - 2, corner.right());
    auto* folder = FindSidebarButton(Region(), u"New folder in Pinned");
    ASSERT_TRUE(folder);
    EXPECT_EQ(gfx::ALIGN_CENTER, folder->GetHorizontalAlignment());
  }
}

IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest,
                       RelayoutKeepsPageBoundsStable) {
  WideWindow();
  auto* page = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      page, GURL("data:text/html,<input type=password>")));
  Layout();

  // Even a transient one-pixel change can dismiss an extension's in-field
  // menu. Comparing only the final bounds misses the intermediate resize.
  class BoundsObserver : public views::ViewObserver {
   public:
    void OnViewBoundsChanged(views::View*) override { ++changes; }
    int changes = 0;
  } observer;
  auto* web_view = View()->contents_web_view_for_testing();
  web_view->AddObserver(&observer);
  Layout();
  Layout();
  EXPECT_EQ(0, observer.changes);
  Widen(40, true);
  EXPECT_GT(observer.changes, 0);
  web_view->RemoveObserver(&observer);
}

IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest,
                       NativeHandleWidensWithoutReloadingThePage) {
  WideWindow();
  EXPECT_EQ(Region()->width(), kSidebarWidth);
  ASSERT_TRUE(Region()->resize_area_for_testing()->GetVisible());
  EXPECT_EQ(Region()
                ->resize_area_for_testing()
                ->GetViewAccessibility()
                .GetCachedName(),
            u"Resize sidebar");
  auto* page = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      page, GURL("data:text/html,<input id=note value=draft>")));
  const auto id = TabIdentity::GetId(page);
  Widen(80, false);
  EXPECT_EQ(Region()->width(), kSidebarWidth + 80);
  auto* state = tabs::VerticalTabStripStateController::From(browser());
  EXPECT_TRUE(state->IsResizing());
  Widen(80, true);
  EXPECT_FALSE(state->IsResizing());
  EXPECT_EQ(state->GetUncollapsedWidth(), kSidebarWidth + 80);
  EXPECT_EQ(browser()->GetTabStripModel()->count(), 1);
  EXPECT_EQ(TabIdentity::ExistingId(page), id);
  EXPECT_EQ(content::EvalJs(page, "document.getElementById('note').value"),
            "draft");
  EXPECT_FALSE(View()->GetProperty(kShellCollapsedKey));
}
IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest,
                       MouseCaptureLossRollsBackAndReleasesTheHold) {
  WideWindow();
  auto* handle = Region()->resize_area_for_testing();
  ASSERT_TRUE(
      handle->OnMousePressed(Mouse(ui::EventType::kMousePressed, 2, 20)));
  ASSERT_TRUE(
      handle->OnMouseDragged(Mouse(ui::EventType::kMouseDragged, 22, 20)));
  Layout();
  ASSERT_EQ(Region()->width(), kSidebarWidth + 20);
  ASSERT_FALSE(CanChangeTabLayout(browser()));
  handle->OnMouseCaptureLost();
  Layout();
  EXPECT_EQ(Region()->width(), kSidebarWidth);
  EXPECT_FALSE(
      tabs::VerticalTabStripStateController::From(browser())->IsResizing());
  EXPECT_TRUE(CanChangeTabLayout(browser()));
}
IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest,
                       CancellationKeepsWidthWhenTheWindowConstrainsIt) {
  WideWindow();
  Widen(10000, true);
  ASSERT_EQ(Region()->width(), kSidebarMaxWidth);
  auto* state = tabs::VerticalTabStripStateController::From(browser());
  browser()->GetWindow()->SetBounds(
      gfx::Rect(gfx::Point(), View()->GetMinimumSize()));
  Layout();
  ASSERT_EQ(Region()->width(), kSidebarWidth);
  ASSERT_EQ(state->GetUncollapsedWidth(), kSidebarMaxWidth);
  auto* handle = Region()->resize_area_for_testing();
  ASSERT_TRUE(
      handle->OnMousePressed(Mouse(ui::EventType::kMousePressed, 2, 20)));
  ASSERT_TRUE(
      handle->OnMouseDragged(Mouse(ui::EventType::kMouseDragged, 22, 20)));
  Layout();
  ASSERT_TRUE(state->IsResizing());
  handle->OnMouseCaptureLost();
  Layout();
  EXPECT_FALSE(state->IsResizing());
  EXPECT_EQ(Region()->width(), kSidebarWidth);
  EXPECT_EQ(state->GetUncollapsedWidth(), kSidebarMaxWidth);
  WideWindow();
  EXPECT_EQ(Region()->width(), kSidebarMaxWidth);
}

IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest,
                       MouseReleaseCommitsActualDrag) {
  WideWindow();
  auto* handle = Region()->resize_area_for_testing();
  ASSERT_TRUE(
      handle->OnMousePressed(Mouse(ui::EventType::kMousePressed, 2, 20)));
  ASSERT_TRUE(
      handle->OnMouseDragged(Mouse(ui::EventType::kMouseDragged, 22, 20)));
  Layout();
  ASSERT_EQ(Region()->width(), kSidebarWidth + 20);
  // The handle moved with the page edge; the pointer is now local x=2.
  handle->OnMouseReleased(Mouse(ui::EventType::kMouseReleased, 2, 20));
  Layout();
  EXPECT_EQ(Region()->width(), kSidebarWidth + 20);
  EXPECT_FALSE(
      tabs::VerticalTabStripStateController::From(browser())->IsResizing());
  EXPECT_TRUE(CanChangeTabLayout(browser()));
}
IN_PROC_BROWSER_TEST_F(
    SidebarResizeBrowserTest,
    NativeResizeCancellationUsesLocalCoordinatesForBothAxes) {
  WideWindow();
  for (auto axis : {views::ResizeArea::Axis::kHorizontal,
                    views::ResizeArea::Axis::kVertical}) {
    ResizeDelegate delegate;
    auto* area =
        View()->AddChildView(std::make_unique<views::ResizeArea>(&delegate));
    area->set_axis(axis);
    area->SetProperty(views::kViewIgnoredByLayoutKey, true);
    area->SetBounds(40, 60, 100, 100);
    EXPECT_TRUE(
        area->OnMousePressed(Mouse(ui::EventType::kMousePressed, 2, 4)));
    EXPECT_TRUE(area->OnMouseDragged(
        Mouse(ui::EventType::kMouseDragged,
              axis == views::ResizeArea::Axis::kHorizontal ? 22 : 2,
              axis == views::ResizeArea::Axis::kVertical ? 24 : 4)));
    EXPECT_EQ(delegate.last_amount, 20);
    EXPECT_FALSE(delegate.finished);
    area->OnMouseCaptureLost();
    EXPECT_EQ(delegate.last_amount, 0);
    EXPECT_TRUE(delegate.finished);
    EXPECT_FALSE(area->is_resizing());
    View()->RemoveChildViewT(area);
  }
}

IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest,
                       LiveResizeHoldsSpaceAndLayoutCommands) {
  WideWindow();
  const auto original = SpaceIdentity::GetId(browser());
  auto& workspace = WorkspaceController::Get();
  workspace.Create(browser(), "Research", false);
  std::string research;
  for (const auto& space : workspace.Spaces())
    if (space.id != original)
      research = space.id;
  ASSERT_FALSE(research.empty());
  workspace.Select(original);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return browser()->GetWindow()->IsVisible(); }));
  Widen(40, false);
  EXPECT_FALSE(CanChangeTabLayout(browser()));
  EXPECT_FALSE(CommandBar::Show(browser(), {}));
  workspace.Select(research);
  EXPECT_TRUE(browser()->GetWindow()->IsVisible());
  EXPECT_FALSE(View()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_S, ui::EF_PLATFORM_ACCELERATOR)));
  EXPECT_FALSE(View()->GetProperty(kShellCollapsedKey));
  Widen(40, true);
  EXPECT_TRUE(CanChangeTabLayout(browser()));
  workspace.Select(research);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !browser()->GetWindow()->IsVisible(); }));
}
IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest,
                       WidthClampsAndAdaptsWithoutLosingThePreference) {
  WideWindow();
  Widen(-10000, true);
  EXPECT_EQ(Region()->width(), kSidebarWidth);
  EXPECT_FALSE(View()->GetProperty(kShellCollapsedKey));
  Widen(10000, true);
  EXPECT_EQ(Region()->width(), kSidebarMaxWidth);
  auto* state = tabs::VerticalTabStripStateController::From(browser());
  EXPECT_EQ(state->GetUncollapsedWidth(), kSidebarMaxWidth);
  browser()->GetWindow()->SetBounds(
      gfx::Rect(gfx::Point(), View()->GetMinimumSize()));
  Layout();
  EXPECT_EQ(Region()->width(), kSidebarWidth);
  EXPECT_EQ(state->GetUncollapsedWidth(), kSidebarMaxWidth);
  WideWindow();
  EXPECT_EQ(Region()->width(), kSidebarMaxWidth);
}
IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest,
                       SharedProfileSpacesKeepTheirOwnNativeWidth) {
  WideWindow();
  Widen(84, true);
  ASSERT_EQ(Region()->width(), 360);
  const auto original = SpaceIdentity::GetId(browser());
  auto& workspace = WorkspaceController::Get();
  workspace.Create(browser(), "Research", false);
  BrowserWindowInterface* research = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* candidate) {
          if (candidate != browser() && candidate->GetWindow()->IsVisible())
            research = candidate;
          return true;
        });
    return research != nullptr;
  }));
  ASSERT_EQ(research->GetProfile(), browser()->GetProfile());
  auto* other = BrowserView::GetBrowserViewForBrowser(research);
  auto* region = other->vertical_tab_strip_region_view_for_testing();
  const int expected = region->width() + 20;
  region->OnResize(20, true);
  other->DeprecatedLayoutImmediately();
  ASSERT_EQ(region->width(), expected);
  workspace.Select(original);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return browser()->GetWindow()->IsVisible(); }));
  Layout();
  EXPECT_EQ(Region()->width(), 360);
  workspace.Select(SpaceIdentity::GetId(research));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return research->GetWindow()->IsVisible(); }));
  other->DeprecatedLayoutImmediately();
  EXPECT_EQ(region->width(), expected);
}

IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest,
                       CommandBarTracksWidthAndFitsSmallWindows) {
  WideWindow();
  Widen(84, true);
  auto bounds = View()->GetWidget()->GetWindowBoundsInScreen();
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  EXPECT_NEAR(bar->GetWidget()->GetWindowBoundsInScreen().CenterPoint().x(),
              bounds.x() + (bounds.width() + 360) / 2, 8);
  bar->GetWidget()->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));
  SetShellCollapsed(View(), true);
  Layout();
  bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  EXPECT_NEAR(bar->GetWidget()->GetWindowBoundsInScreen().CenterPoint().x(),
              bounds.x() + (bounds.width() + kCollapsedWidth) / 2, 8);
  bar->GetWidget()->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));
  SetShellCollapsed(View(), false);
  browser()->GetWindow()->SetBounds(
      gfx::Rect(gfx::Point(), View()->GetMinimumSize()));
  Layout();
  bounds = View()->GetWidget()->GetWindowBoundsInScreen();
  bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  const auto popup = bar->GetWidget()->GetWindowBoundsInScreen();
  EXPECT_GE(popup.x(), bounds.x());
  EXPECT_LE(popup.right(), bounds.right());
  bar->GetWidget()->Close();
}

IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest,
                       AccessibilityActionsResizeTheNativeSidebar) {
  WideWindow();
  auto* handle = Region()->resize_area_for_testing();
  ui::AXActionData action;
  action.action = ax::mojom::Action::kIncrement;
  EXPECT_TRUE(handle->HandleAccessibleAction(action));
  Layout();
  EXPECT_EQ(Region()->width(), kSidebarWidth + 50);
  ui::AXNodeData data;
  handle->GetViewAccessibility().GetAccessibleNodeData(&data);
  EXPECT_EQ(data.GetFloatAttribute(ax::mojom::FloatAttribute::kValueForRange),
            kSidebarWidth + 50);
  EXPECT_EQ(
      data.GetFloatAttribute(ax::mojom::FloatAttribute::kMinValueForRange),
      kSidebarWidth);
  EXPECT_EQ(
      data.GetFloatAttribute(ax::mojom::FloatAttribute::kMaxValueForRange),
      kSidebarMaxWidth);
  action.action = ax::mojom::Action::kDecrement;
  EXPECT_TRUE(handle->HandleAccessibleAction(action));
  Layout();
  EXPECT_EQ(Region()->width(), kSidebarWidth);
}
IN_PROC_BROWSER_TEST_F(SidebarResizeBrowserTest,
                       AccessibilityResizeRespectsTheExistingLayoutGuard) {
  WideWindow();
  auto* handle = Region()->resize_area_for_testing();
  ui::AXActionData action;
  action.action = ax::mojom::Action::kIncrement;
  {
    auto hold = WorkspaceController::Get().PreventSwitchingDuringDrag();
    EXPECT_FALSE(handle->HandleAccessibleAction(action));
    Layout();
    EXPECT_EQ(Region()->width(), kSidebarWidth);
  }
  SetShellCollapsed(View(), true);
  Layout();
  EXPECT_FALSE(handle->HandleAccessibleAction(action));
  SetShellCollapsed(View(), false);
  Layout();
  EXPECT_TRUE(handle->HandleAccessibleAction(action));
  Layout();
  EXPECT_EQ(Region()->width(), kSidebarWidth + 50);
}

class SidebarResizeRestoreBrowserTest : public SidebarResizeBrowserTest {
 public:
  SidebarResizeRestoreBrowserTest() {
    set_open_about_blank_on_browser_launch(false);
  }
};
IN_PROC_BROWSER_TEST_F(SidebarResizeRestoreBrowserTest,
                       PRE_RestoresNativeWindowWidth) {
  WideWindow();
  SessionStartupPref::SetStartupPref(
      browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  Widen(84, true);
  EXPECT_EQ(Region()->width(), 360);
}
IN_PROC_BROWSER_TEST_F(SidebarResizeRestoreBrowserTest,
                       RestoresNativeWindowWidth) {
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !SessionRestore::IsRestoring(browser()->GetProfile()); }));
  BrowserWindowInterface* owner = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetProfile()->IsRegularProfile() &&
            candidate->GetWindow()->IsVisible())
          owner = candidate;
        return true;
      });
  ASSERT_TRUE(owner);
  auto* view = BrowserView::GetBrowserViewForBrowser(owner);
  view->DeprecatedLayoutImmediately();
  EXPECT_EQ(
      tabs::VerticalTabStripStateController::From(owner)->GetUncollapsedWidth(),
      360);
  EXPECT_EQ(view->vertical_tab_strip_region_view_for_testing()->width(), 360);
}
}  // namespace
}  // namespace personal
