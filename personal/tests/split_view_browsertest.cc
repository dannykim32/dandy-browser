// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/split_view.h"

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "base/threading/thread_restrictions.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_resize_area.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view_mini_toolbar.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/tabs/public/split_tab_data.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "personal/identity.h"
#include "personal/organization_prefs.h"
#include "personal/organization_row.h"
#include "personal/workspace.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/accessibility/ax_action_data.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/base_window.h"
#include "ui/events/event.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/label.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace personal {
namespace {
class SplitViewBrowserTest : public InProcessBrowserTest {
 public:
  SplitViewBrowserTest() { UseSoftwareCompositing(); }

 protected:
  void ClickPaletteAction(std::u16string_view label) {
    auto* view = BrowserView::GetBrowserViewForBrowser(browser());
    ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_NEW_TAB));
    views::View* action = nullptr;
    for (const auto& widget : views::Widget::GetAllOwnedWidgets(
             view->GetWidget()->GetNativeView())) {
      if (auto* commands =
              NamedAction(widget->GetContentsView(), u"Show commands")) {
        views::test::ButtonTestApi(views::Button::AsButton(commands))
            .NotifyDefaultMouseClick();
        break;
      }
    }
    for (const auto& widget :
         views::Widget::GetAllOwnedWidgets(view->GetWidget()->GetNativeView()))
      if ((action = NamedAction(widget->GetContentsView(), label)))
        break;
    ASSERT_TRUE(action);
    views::test::ButtonTestApi(views::Button::AsButton(action))
        .NotifyDefaultMouseClick();
  }

 private:
  views::View* NamedAction(views::View* root, std::u16string_view label) {
    if (!root->GetVisible())
      return nullptr;
    if (root->GetViewAccessibility().GetCachedName() == label)
      return root;
    for (const auto& child : root->children())
      if (auto* found = NamedAction(child, label))
        return found;
    return nullptr;
  }
};

views::View* SplitRow(views::View* view) {
  if (view->GetViewAccessibility().GetCachedName() == u"Split tabs")
    return view;
  for (const auto& child : view->children())
    if (auto* found = SplitRow(child))
      return found;
  return nullptr;
}

views::Button* CloseButton(views::View* view, std::u16string_view title) {
  if (view->GetViewAccessibility().GetCachedName() ==
      u"Close " + std::u16string(title))
    return views::AsViewClass<views::Button>(view);
  for (const auto& child : view->children())
    if (auto* found = CloseButton(child, title))
      return found;
  return nullptr;
}

IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       DeferredContextSplitKeepsAcceptedPagesAndPair) {
  auto* tabs = browser()->GetTabStripModel();
  const auto first_id = TabIdentity::GetId(tabs->GetActiveWebContents());
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  const auto second_id = TabIdentity::GetId(tabs->GetActiveWebContents());
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  const auto third_id = TabIdentity::GetId(tabs->GetActiveWebContents());
  const auto index_of = [&](const std::string& id) {
    for (int i = 0; i < tabs->count(); ++i)
      if (TabIdentity::ExistingId(tabs->GetWebContentsAt(i)) == id)
        return i;
    return TabStripModel::kNoTab;
  };
  tabs->ActivateTabAt(index_of(second_id));

  bool called = false;
  bool accepted = true;
  QueueSplitAction(browser(), first_id, SplitAction::kBesideCurrent,
                   base::BindOnce(
                       [](bool* called, bool* accepted, bool result) {
                         *called = true;
                         *accepted = result;
                       },
                       &called, &accepted));
  tabs->ActivateTabAt(2);
  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(called);
  EXPECT_FALSE(accepted);
  EXPECT_FALSE(tabs->GetSplitForTab(0));
  EXPECT_FALSE(tabs->GetSplitForTab(1));
  EXPECT_FALSE(tabs->GetSplitForTab(2));

  tabs->ActivateTabAt(1);
  called = false;
  QueueSplitAction(browser(), first_id, SplitAction::kBesideCurrent,
                   base::BindOnce(
                       [](bool* called, bool* accepted, bool result) {
                         *called = true;
                         *accepted = result;
                       },
                       &called, &accepted));
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(called);
  ASSERT_TRUE(accepted);
  ASSERT_EQ(SplitTabIds(browser(), index_of(first_id)).size(), 2u);
  EXPECT_NE(index_of(second_id), TabStripModel::kNoTab);

  const auto old_split = tabs->GetSplitForTab(index_of(first_id));
  ASSERT_TRUE(old_split);
  called = false;
  accepted = true;
  QueueSplitAction(browser(), first_id, SplitAction::kSeparate,
                   base::BindOnce(
                       [](bool* called, bool* accepted, bool result) {
                         *called = true;
                         *accepted = result;
                       },
                       &called, &accepted));
  tabs->RemoveSplit(*old_split);
  tabs->ActivateTabAt(index_of(third_id));
  ASSERT_TRUE(RunSplitAction(browser(), first_id, SplitAction::kBesideCurrent));
  const auto new_split = tabs->GetSplitForTab(index_of(first_id));
  ASSERT_TRUE(new_split);
  EXPECT_NE(*old_split, *new_split);
  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(called);
  EXPECT_FALSE(accepted);
  EXPECT_EQ(tabs->GetSplitForTab(index_of(first_id)), new_split);
  EXPECT_EQ(tabs->GetSplitForTab(index_of(third_id)), new_split);
}

IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       DeferredContextSplitRefusesReopenedTargetWithSameId) {
  auto* tabs = browser()->GetTabStripModel();
  const auto original_id = TabIdentity::GetId(tabs->GetActiveWebContents());
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto* active = tabs->GetActiveWebContents();
  const auto active_id = TabIdentity::GetId(active);

  bool called = false;
  bool accepted = true;
  QueueSplitAction(browser(), original_id, SplitAction::kBesideCurrent,
                   base::BindOnce(
                       [](bool* called, bool* accepted, bool result) {
                         *called = true;
                         *accepted = result;
                       },
                       &called, &accepted));
  // Saved pages may close and reopen with their durable UUID before the menu
  // loop's deferred task runs. This is a different WebContents, even though
  // the ID and the empty split token are unchanged.
  tabs->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  auto& replacement = chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  TabIdentity::Restore(&replacement, {{kTabIdKey, original_id}});
  ASSERT_EQ(TabIdentity::ExistingId(&replacement), original_id);
  tabs->ActivateTabAt(0);
  ASSERT_EQ(tabs->GetActiveWebContents(), active);
  ASSERT_EQ(TabIdentity::ExistingId(active), active_id);

  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(called);
  EXPECT_FALSE(accepted);
  EXPECT_FALSE(tabs->GetSplitForTab(0));
  EXPECT_FALSE(tabs->GetSplitForTab(1));
}

IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       DeferredContextSplitRefusesReopenedActiveWithSameId) {
  auto* tabs = browser()->GetTabStripModel();
  const auto target_id = TabIdentity::GetId(tabs->GetActiveWebContents());
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  const auto active_id = TabIdentity::GetId(tabs->GetActiveWebContents());

  bool called = false;
  bool accepted = true;
  QueueSplitAction(browser(), target_id, SplitAction::kBesideCurrent,
                   base::BindOnce(
                       [](bool* called, bool* accepted, bool result) {
                         *called = true;
                         *accepted = result;
                       },
                       &called, &accepted));
  tabs->CloseWebContentsAt(1, TabCloseTypes::CLOSE_USER_GESTURE);
  auto& replacement = chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  TabIdentity::Restore(&replacement, {{kTabIdKey, active_id}});
  ASSERT_EQ(TabIdentity::ExistingId(&replacement), active_id);

  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(called);
  EXPECT_FALSE(accepted);
  EXPECT_FALSE(tabs->GetSplitForTab(0));
  EXPECT_FALSE(tabs->GetSplitForTab(1));
}

IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       DeferredPaletteSplitRefusesReopenedActiveWithSameId) {
  auto* tabs = browser()->GetTabStripModel();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  const auto active_id = TabIdentity::GetId(tabs->GetActiveWebContents());
  QueueSplitViewChange(browser(), SplitViewChange::kAddPane);
  tabs->CloseWebContentsAt(1, TabCloseTypes::CLOSE_USER_GESTURE);
  auto& replacement = chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  TabIdentity::Restore(&replacement, {{kTabIdKey, active_id}});
  ASSERT_EQ(TabIdentity::ExistingId(&replacement), active_id);

  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(tabs->count(), 2);
  EXPECT_FALSE(tabs->GetSplitForTab(0));
  EXPECT_FALSE(tabs->GetSplitForTab(1));
}

IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       AccessibleDividerRefusesPendingAndInvalidGeometry) {
  auto* tabs = browser()->GetTabStripModel();
  auto* first = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      first, GURL("data:text/html,<title>Geometry left</title>left")));
  const auto first_id = TabIdentity::GetId(first);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(content::NavigateToURL(
      tabs->GetActiveWebContents(),
      GURL("data:text/html,<title>Geometry right</title>right")));
  ASSERT_TRUE(RunSplitAction(browser(), first_id, SplitAction::kBesideCurrent));
  ASSERT_TRUE(tabs->GetSplitForTab(0));
  const auto split = *tabs->GetSplitForTab(0);
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  browser()->GetWindow()->SetBounds(gfx::Rect(0, 0, 1200, 900));
  view->DeprecatedLayoutImmediately();
  base::RunLoop().RunUntilIdle();
  auto* multi = view->multi_contents_view();
  auto* area = multi->resize_area_for_testing();
  views::View* handle = area->children()[0];
  ASSERT_TRUE(handle->IsDrawn());
  const double before = multi->GetSplitRatio();
  ui::AXActionData action;
  action.action = ax::mojom::Action::kIncrement;
  multi->InvalidateLayout();
  EXPECT_FALSE(handle->HandleAccessibleAction(action));
  EXPECT_EQ(before, multi->GetSplitRatio());
  // Exercise a fully laid-out pane smaller than the native keyboard step,
  // independently of the pending-layout refusal above.
  multi->set_min_contents_size_for_testing(25);
  for (const bool increment : {true, false}) {
    tabs->UpdateSplitRatio(split, increment ? 0.99 : 0.01);
    view->DeprecatedLayoutImmediately();
    base::RunLoop().RunUntilIdle();
    ASSERT_FALSE(multi->needs_layout());
    ASSERT_LT(multi->contents_container_views()[increment ? 1 : 0]->width(),
              50);
    const double retained = multi->GetSplitRatio();
    action.action = increment ? ax::mojom::Action::kIncrement
                              : ax::mojom::Action::kDecrement;
    EXPECT_FALSE(handle->HandleAccessibleAction(action));
    EXPECT_EQ(retained, multi->GetSplitRatio());
  }
  const double retained = multi->GetSplitRatio();
  multi->contents_container_views()[0]->SetSize(gfx::Size(0, 600));
  multi->contents_container_views()[1]->SetSize(gfx::Size(0, 600));
  EXPECT_FALSE(handle->HandleAccessibleAction(action));
  EXPECT_EQ(retained, multi->GetSplitRatio());
}

IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       AccessibleDividerResizesNativePairAndKeepsDrafts) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* multi = view->multi_contents_view();
  auto* area = multi->resize_area_for_testing();
  ASSERT_EQ(area->children().size(), 1u);
  views::View* handle = area->children()[0];
  ui::AXActionData action;
  action.action = ax::mojom::Action::kIncrement;
  EXPECT_FALSE(handle->HandleAccessibleAction(action));
  auto* tabs = browser()->GetTabStripModel();
  auto* first = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      first, GURL("data:text/html,<textarea id=note>Left draft</textarea>")));
  const auto first_id = TabIdentity::GetId(first);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto* second = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      second, GURL("data:text/html,<textarea id=note>Right draft</textarea>")));
  const auto second_id = TabIdentity::GetId(second);
  ASSERT_TRUE(RunSplitAction(browser(), first_id, SplitAction::kBesideCurrent));
  ASSERT_TRUE(tabs->GetSplitForTab(0));
  const auto split = *tabs->GetSplitForTab(0);
  browser()->GetWindow()->SetBounds(gfx::Rect(0, 0, 1200, 900));
  for (const auto layout : {split_tabs::SplitTabLayout::kSideBySide,
                            split_tabs::SplitTabLayout::kStacked}) {
    tabs->UpdateSplitLayout(split, layout);
    view->DeprecatedLayoutImmediately();
    base::RunLoop().RunUntilIdle();
    ASSERT_TRUE(handle->IsDrawn());
    auto* focused = view->GetFocusManager()->GetFocusedView();
    const double before = multi->GetSplitRatio();
    action.action = ax::mojom::Action::kIncrement;
    ASSERT_TRUE(handle->HandleAccessibleAction(action));
    view->DeprecatedLayoutImmediately();
    EXPECT_GT(multi->GetSplitRatio(), before);
    EXPECT_EQ(multi->GetSplitRatio(),
              tabs->GetSplitData(split)->visual_data()->split_ratio());
    action.action = ax::mojom::Action::kDecrement;
    ASSERT_TRUE(handle->HandleAccessibleAction(action));
    view->DeprecatedLayoutImmediately();
    EXPECT_NEAR(multi->GetSplitRatio(), before, 0.005);
    EXPECT_EQ(focused, view->GetFocusManager()->GetFocusedView());
  }
  const double retained = multi->GetSplitRatio();
  action.action = ax::mojom::Action::kIncrement;
  handle->SetEnabled(false);
  EXPECT_FALSE(handle->HandleAccessibleAction(action));
  handle->SetEnabled(true);
  area->SetVisible(false);
  EXPECT_FALSE(handle->HandleAccessibleAction(action));
  area->SetVisible(true);
  EXPECT_EQ(retained, multi->GetSplitRatio());
  const auto mouse = [](ui::EventType type, float coordinate) {
    return ui::MouseEvent(type, gfx::PointF(coordinate, coordinate),
                          gfx::PointF(coordinate, coordinate),
                          base::TimeTicks::Now(), ui::EF_LEFT_MOUSE_BUTTON,
                          ui::EF_LEFT_MOUSE_BUTTON);
  };
  ASSERT_TRUE(area->OnMousePressed(mouse(ui::EventType::kMousePressed, 1)));
  ASSERT_TRUE(area->OnMouseDragged(mouse(ui::EventType::kMouseDragged, 31)));
  ASSERT_TRUE(area->is_resizing());
  const double during_drag = multi->GetSplitRatio();
  EXPECT_FALSE(handle->HandleAccessibleAction(action));
  EXPECT_EQ(during_drag, multi->GetSplitRatio());
  area->OnMouseCaptureLost();
  EXPECT_EQ(2, tabs->count());
  EXPECT_EQ(split, tabs->GetSplitForTab(0));
  EXPECT_EQ(split, tabs->GetSplitForTab(1));
  EXPECT_EQ(first_id, TabIdentity::GetId(first));
  EXPECT_EQ(second_id, TabIdentity::GetId(second));
  EXPECT_EQ("Left draft",
            content::EvalJs(first, "document.getElementById('note').value"));
  EXPECT_EQ("Right draft",
            content::EvalJs(second, "document.getElementById('note').value"));
}

IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       PairHasOneSidebarRowAndTwoUrlLabels) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* tabs = browser()->GetTabStripModel();
  auto* first = tabs->GetActiveWebContents();
  const GURL first_url = embedded_test_server()->GetURL("/title1.html");
  const GURL second_url = embedded_test_server()->GetURL("/title2.html");
  ASSERT_TRUE(content::NavigateToURL(first, first_url));
  const auto first_id = TabIdentity::GetId(first);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_EQ(2, tabs->count());
  auto* second = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(second, second_url));
  const auto second_title = second->GetTitle();
  const auto second_id = TabIdentity::GetId(second);
  const auto space_id = SpaceIdentity::GetId(browser());
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  tabs->ActivateTabAt(0);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  tabs->ActivateTabAt(1);
  base::RunLoop().RunUntilIdle();
  OrganizationModel organization;
  std::string error;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(), space_id,
                               &organization, &error))
      << error;
  ASSERT_TRUE(organization.Find(first_id));
  ASSERT_TRUE(organization.Find(second_id));
  ASSERT_TRUE(organization.Find(first_id)->saved);
  ASSERT_FALSE(organization.Find(second_id)->saved);
  const auto saved_before_split = organization.snapshot();
  ASSERT_TRUE(RunSplitAction(browser(), first_id, SplitAction::kBesideCurrent));
  base::RunLoop().RunUntilIdle();
  view->DeprecatedLayoutImmediately();
  auto* multi = view->multi_contents_view();
  ASSERT_TRUE(multi->IsInSplitView());
  for (const auto& container : multi->contents_container_views()) {
    ASSERT_TRUE(container->GetVisible());
    auto* label = container->mini_toolbar()->domain_label_for_testing();
    EXPECT_TRUE(label->GetVisible());
    EXPECT_TRUE(label->GetText().find(u"/title1.html") !=
                    std::u16string::npos ||
                label->GetText().find(u"/title2.html") != std::u16string::npos);
  }
  auto* pair = SplitRow(view);
  ASSERT_TRUE(pair) << "A split pair must share one sidebar row";
  ASSERT_EQ(2u, pair->children().size());
  auto* left = views::AsViewClass<OrganizationRow>(pair->children()[0]);
  auto* right = views::AsViewClass<OrganizationRow>(pair->children()[1]);
  ASSERT_TRUE(left);
  ASSERT_TRUE(right);
  EXPECT_EQ(left->GetBoundsInScreen().y(), right->GetBoundsInScreen().y());
  EXPECT_NEAR(left->width(), right->width(), 1);
  EXPECT_GT(left->width(), 0);
  EXPECT_LE(left->GetBoundsInScreen().right(), right->GetBoundsInScreen().x());
  auto* left_button = views::AsViewClass<views::Button>(left->button());
  ASSERT_TRUE(left_button);
  views::test::ButtonTestApi(left_button).NotifyDefaultMouseClick();
  EXPECT_EQ(first, tabs->GetActiveWebContents());
  // Focusing either half must preserve both URL labels, including navigation.
  ASSERT_TRUE(content::NavigateToURL(
      first, embedded_test_server()->GetURL("/title3.html")));
  base::RunLoop().RunUntilIdle();
  view->DeprecatedLayoutImmediately();
  bool navigated_label = false;
  for (const auto& container : multi->contents_container_views()) {
    auto* label = container->mini_toolbar()->domain_label_for_testing();
    EXPECT_TRUE(label->GetVisible());
    EXPECT_LE(label->width(), 240);
    navigated_label |=
        label->GetText().find(u"/title3.html") != std::u16string::npos;
  }
  EXPECT_TRUE(navigated_label);
  // A combined row is presentation only, even across saved/temporary locations.
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(), space_id,
                               &organization, &error))
      << error;
  EXPECT_EQ(saved_before_split, organization.snapshot());
  ASSERT_TRUE(RunSplitAction(browser(), first_id, SplitAction::kSeparate));
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(SplitRow(view));
  EXPECT_EQ(2, tabs->count());
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(), space_id,
                               &organization, &error))
      << error;
  EXPECT_EQ(saved_before_split, organization.snapshot());
  ASSERT_TRUE(
      RunSplitAction(browser(), second_id, SplitAction::kBesideCurrent));
  base::RunLoop().RunUntilIdle();
  pair = SplitRow(view);
  ASSERT_TRUE(pair);
  auto* close = CloseButton(pair, second_title);
  ASSERT_TRUE(close);
  views::test::ButtonTestApi(close).NotifyDefaultMouseClick();
  ASSERT_EQ(1, tabs->count());
  EXPECT_EQ(first, tabs->GetActiveWebContents());
  EXPECT_FALSE(tabs->GetSplitForTab(0));
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(SplitRow(view));
}

IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       PairSeparateAndCloseUseNativeOwners) {
  auto* model = browser()->GetTabStripModel();
  auto* first = model->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      first, GURL("data:text/html,<title>Left</title>left")));
  // The user-facing New Tab command opens our command bar. This fixture
  // needs a second real tab before it can exercise the split owner.
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_EQ(2, model->count());
  auto* second = model->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      second, GURL("data:text/html,<title>Right</title>right")));
  const auto first_id = TabIdentity::GetId(first);
  const auto second_id = TabIdentity::GetId(second);
  EXPECT_FALSE(
      RunSplitAction(browser(), "not-a-tab", SplitAction::kBesideCurrent));
  EXPECT_FALSE(
      RunSplitAction(browser(), second_id, SplitAction::kBesideCurrent));
  {
    auto hold = WorkspaceController::Get().PreventSwitchingDuringDrag();
    EXPECT_FALSE(
        RunSplitAction(browser(), first_id, SplitAction::kBesideCurrent));
  }
  ASSERT_TRUE(RunSplitAction(browser(), first_id, SplitAction::kBesideCurrent));
  ASSERT_TRUE(model->GetSplitForTab(0));
  EXPECT_EQ(model->GetSplitForTab(0), model->GetSplitForTab(1));
  const auto split = *model->GetSplitForTab(0);
  EXPECT_EQ(2u, model->GetSplitData(split)->ListTabs().size());
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* multi = view->multi_contents_view();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return multi->GetInactiveContentsView() &&
           multi->GetInactiveContentsView()->GetVisible();
  }));
  EXPECT_EQ(browser()->GetProfile(), first->GetBrowserContext());
  EXPECT_EQ(browser()->GetProfile(), second->GetBrowserContext());
  EXPECT_FALSE(
      RunSplitAction(browser(), first_id, SplitAction::kStackWithCurrent));
  ASSERT_TRUE(RunSplitAction(browser(), second_id, SplitAction::kSeparate));
  EXPECT_FALSE(model->GetSplitForTab(0));
  EXPECT_FALSE(model->GetSplitForTab(1));
  EXPECT_EQ(2, model->count());
  ASSERT_TRUE(
      RunSplitAction(browser(), first_id, SplitAction::kStackWithCurrent));
  EXPECT_EQ(split_tabs::SplitTabLayout::kStacked,
            model->GetSplitData(*model->GetSplitForTab(0))
                ->visual_data()
                ->split_layout());
  ASSERT_TRUE(chrome::ExecuteCommand(browser(), IDC_CLOSE_TAB));
  ASSERT_EQ(1, model->count());
  EXPECT_FALSE(model->GetSplitForTab(0));
}

IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       DeferredPaletteAddDoesNotRetargetAnotherTab) {
  auto* tabs = browser()->GetTabStripModel();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  tabs->ActivateTabAt(0);
  base::RunLoop().RunUntilIdle();
  ASSERT_NO_FATAL_FAILURE(ClickPaletteAction(u"Add Split View"));
  // A native/extension caller can activate another tab before the queued
  // command runs. The palette's accepted target must not silently change.
  tabs->ActivateTabAt(1);
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(tabs->count(), 2);
  EXPECT_FALSE(tabs->GetSplitForTab(0));
  EXPECT_FALSE(tabs->GetSplitForTab(1));
}
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       DeferredPaletteRemoveDoesNotRetargetAnotherPair) {
  auto* tabs = browser()->GetTabStripModel();
  for (int i = 0; i < 3; ++i)
    chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  std::vector<std::string> ids;
  for (int i = 0; i < 4; ++i)
    ids.push_back(TabIdentity::GetId(tabs->GetWebContentsAt(i)));
  tabs->ActivateTabAt(0);
  ASSERT_TRUE(SplitTabs(browser(), ids[0], ids[1]));
  const auto first = tabs->GetSplitForTab(0);
  tabs->ActivateTabAt(2);
  ASSERT_TRUE(SplitTabs(browser(), ids[2], ids[3]));
  const auto second = tabs->GetSplitForTab(2);
  ASSERT_TRUE(first && second && first != second);
  tabs->ActivateTabAt(0);
  base::RunLoop().RunUntilIdle();
  ASSERT_NO_FATAL_FAILURE(ClickPaletteAction(u"Remove Split View"));
  tabs->ActivateTabAt(2);
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(tabs->GetSplitForTab(0), first);
  EXPECT_EQ(tabs->GetSplitForTab(2), second);
  EXPECT_EQ(tabs->count(), 4);
}
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       DeferredPaletteRemoveRefusesAReplacedPair) {
  auto* tabs = browser()->GetTabStripModel();
  for (int i = 0; i < 2; ++i)
    chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  const auto first_id = TabIdentity::GetId(tabs->GetWebContentsAt(0));
  const auto second_id = TabIdentity::GetId(tabs->GetWebContentsAt(1));
  const auto third_id = TabIdentity::GetId(tabs->GetWebContentsAt(2));
  tabs->ActivateTabAt(0);
  ASSERT_TRUE(SplitTabs(browser(), first_id, second_id));
  tabs->ActivateTabAt(0);
  base::RunLoop().RunUntilIdle();
  ASSERT_NO_FATAL_FAILURE(ClickPaletteAction(u"Remove Split View"));
  tabs->RemoveSplit(*tabs->GetSplitForTab(0));
  ASSERT_TRUE(SplitTabs(browser(), first_id, third_id));
  // Native pairing moves members. Find the original UUID after that move.
  int original_index = TabStripModel::kNoTab;
  for (int i = 0; i < tabs->count(); ++i)
    if (TabIdentity::ExistingId(tabs->GetWebContentsAt(i)) == first_id)
      original_index = i;
  ASSERT_NE(original_index, TabStripModel::kNoTab);
  tabs->ActivateTabAt(original_index);
  const auto replacement = tabs->GetSplitForTab(original_index);
  ASSERT_TRUE(replacement);
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(tabs->GetSplitForTab(original_index), replacement);
}

IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       DeferredPaletteChangesRunInUnchangedContext) {
  auto* tabs = browser()->GetTabStripModel();
  base::RunLoop().RunUntilIdle();
  ASSERT_NO_FATAL_FAILURE(ClickPaletteAction(u"Add Split View"));
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(tabs->count(), 2);
  ASSERT_TRUE(tabs->GetSplitForTab(0));
  ASSERT_NO_FATAL_FAILURE(ClickPaletteAction(u"Remove Split View"));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(tabs->count(), 2);
  EXPECT_FALSE(tabs->GetSplitForTab(0));
  EXPECT_FALSE(tabs->GetSplitForTab(1));
}
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       DeferredPaletteChangesRespectAcquiredLayoutHold) {
  auto* tabs = browser()->GetTabStripModel();
  base::RunLoop().RunUntilIdle();
  ASSERT_NO_FATAL_FAILURE(ClickPaletteAction(u"Add Split View"));
  {
    auto hold = WorkspaceController::Get().PreventSwitchingDuringDrag();
    base::RunLoop().RunUntilIdle();
    EXPECT_EQ(tabs->count(), 1);
    EXPECT_FALSE(tabs->GetSplitForTab(0));
  }
}

class SplitRestoreBrowserTest : public SplitViewBrowserTest {
 public:
  SplitRestoreBrowserTest() { set_open_about_blank_on_browser_launch(false); }
};

IN_PROC_BROWSER_TEST_F(SplitRestoreBrowserTest,
                       PRE_RestoresNativePairAndRatio) {
  SessionStartupPref::SetStartupPref(
      browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  auto* model = browser()->GetTabStripModel();
  auto* first = model->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      first, GURL("data:text/html,<title>Restore left</title>left")));
  const auto id = TabIdentity::GetId(first);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_EQ(2, model->count());
  ASSERT_TRUE(content::NavigateToURL(
      model->GetActiveWebContents(),
      GURL("data:text/html,<title>Restore right</title>right")));
  ASSERT_TRUE(RunSplitAction(browser(), id, SplitAction::kBesideCurrent));
  ASSERT_TRUE(model->GetSplitForTab(0));
  model->UpdateSplitRatio(*model->GetSplitForTab(0), 0.62);
  base::ScopedAllowBlockingForTesting allow_file_fixture;
  ASSERT_TRUE(base::WriteFile(
      browser()->GetProfile()->GetPath().AppendASCII("expected-split-tab"),
      id));
}

IN_PROC_BROWSER_TEST_F(SplitRestoreBrowserTest, RestoresNativePairAndRatio) {
  auto* profile = browser()->GetProfile();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !SessionRestore::IsRestoring(profile); }));
  auto* model = browser()->GetTabStripModel();
  ASSERT_EQ(2, model->count());
  ASSERT_TRUE(model->GetSplitForTab(0));
  EXPECT_EQ(model->GetSplitForTab(0), model->GetSplitForTab(1));
  EXPECT_NEAR(0.62,
              model->GetSplitData(*model->GetSplitForTab(0))
                  ->visual_data()
                  ->split_ratio(),
              0.001);
  std::string expected;
  base::ScopedAllowBlockingForTesting allow_file_fixture;
  ASSERT_TRUE(base::ReadFileToString(
      profile->GetPath().AppendASCII("expected-split-tab"), &expected));
  EXPECT_TRUE(TabIdentity::GetId(model->GetWebContentsAt(0)) == expected ||
              TabIdentity::GetId(model->GetWebContentsAt(1)) == expected);
}
}  // namespace
}  // namespace personal
