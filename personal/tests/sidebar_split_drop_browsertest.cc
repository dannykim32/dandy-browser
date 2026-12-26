// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "base/run_loop.h"
#include "base/test/run_until.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/tab_change_type.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "personal/identity.h"
#include "personal/organization_prefs.h"
#include "personal/organization_row.h"
#include "personal/split_view.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/drop_target_event.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/events/event.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/drag_controller.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace personal {
namespace {
views::View* Named(views::View* view, std::u16string_view name) {
  if (!view->GetVisible())
    return nullptr;
  if (view->GetViewAccessibility().GetCachedName() == name)
    return view;
  for (const auto& child : view->children())
    if (auto* found = Named(child, name))
      return found;
  return nullptr;
}

OrganizationRow* Row(views::View* view, std::u16string_view title) {
  if (auto* row = views::AsViewClass<OrganizationRow>(view)) {
    if (views::AsViewClass<views::LabelButton>(row->button())->GetText() ==
        title)
      return row;
  }
  for (const auto& child : view->children())
    if (auto* found = Row(child, title))
      return found;
  return nullptr;
}

class SidebarSplitDropBrowserTest : public InProcessBrowserTest {
 public:
  SidebarSplitDropBrowserTest() { UseSoftwareCompositing(); }

 protected:
  void SetUpOnMainThread() override {
    auto* tabs = browser()->GetTabStripModel();
    ASSERT_TRUE(content::NavigateToURL(
        tabs->GetActiveWebContents(),
        GURL("data:text/html,<title>Target</title>Target")));
    target_id_ = TabIdentity::GetId(tabs->GetActiveWebContents());
    chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
    ASSERT_TRUE(content::NavigateToURL(
        tabs->GetActiveWebContents(),
        GURL("data:text/html,<title>Source</title>Source")));
    source_id_ = TabIdentity::GetId(tabs->GetActiveWebContents());
    chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
    ASSERT_TRUE(content::NavigateToURL(
        tabs->GetActiveWebContents(),
        GURL("data:text/html,<title>Unrelated</title>Unrelated")));
    base::RunLoop().RunUntilIdle();
  }

  views::View* Root() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }

  void CheckCenterDrop(bool delayed_done);
  std::string source_id_, target_id_;
};

IN_PROC_BROWSER_TEST_F(SidebarSplitDropBrowserTest, IdleTabSignalsKeepRows) {
  auto* strip = browser()->GetTabStripModel();
  views::ViewTracker unchanged(Row(Root(), u"Target"));
  ASSERT_TRUE(unchanged.view());
  views::ViewTracker row(Row(Root(), u"Source"));
  ASSERT_TRUE(row.view());
  auto* tab = strip->GetTabAtIndex(1);
  strip->NotifyTabChanged(tab, TabChangeType::kResourceUsageOnly);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(row.view());

  auto* helper = TabUIHelper::From(tab);
  ASSERT_TRUE(helper);
  for (bool needs_attention : {true, false}) {
    helper->SetNeedsAttention(needs_attention);
    base::RunLoop().RunUntilIdle();
    ASSERT_TRUE(row.view());
  }
  ASSERT_TRUE(content::NavigateToURL(
      strip->GetWebContentsAt(1), GURL("data:text/html,<title>Updated</title>Updated")));
  ASSERT_TRUE(base::test::RunUntil([&] { return Row(Root(), u"Updated"); }));
  ASSERT_TRUE(unchanged.view());
  EXPECT_EQ(unchanged.view(), Row(Root(), u"Target"));
  EXPECT_FALSE(Row(Root(), u"Source"));
}

IN_PROC_BROWSER_TEST_F(SidebarSplitDropBrowserTest,
                       CenterPairsHoveredTabsAfterDragEnds) {
  CheckCenterDrop(false);
}

IN_PROC_BROWSER_TEST_F(SidebarSplitDropBrowserTest,
                       CenterWaitsForDelayedDragDone) {
  CheckCenterDrop(true);
}

void SidebarSplitDropBrowserTest::CheckCenterDrop(bool delayed_done) {
  auto* tabs = browser()->GetTabStripModel();
  OrganizationModel before;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &before,
                               nullptr));
  auto* source = Row(Root(), u"Source")->button();
  auto* destination = Row(Root(), u"Target");
  Root()->DeprecatedLayoutImmediately();
  ui::OSExchangeData data;
  source->drag_controller()->WriteDragDataForView(source, gfx::Point(10, 10),
                                                  &data);
  views::View* drop_target = source;
  while (drop_target && !drop_target->CanDrop(data))
    drop_target = drop_target->parent();
  ASSERT_TRUE(drop_target);
  auto point = destination->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToTarget(destination, drop_target, &point);
  ui::DropTargetEvent event(data, gfx::PointF(point), gfx::PointF(point),
                            ui::DragDropTypes::DRAG_MOVE);
  source->drag_controller()->OnWillStartDragForView(source);
  EXPECT_EQ(ui::DragDropTypes::DRAG_MOVE, drop_target->OnDragUpdated(event));
  auto drop = drop_target->GetDropCallback(event);
  ASSERT_TRUE(drop);
  auto operation = ui::mojom::DragOperation::kNone;
  std::move(drop).Run(event, operation, nullptr);
  EXPECT_EQ(ui::mojom::DragOperation::kMove, operation);
  EXPECT_FALSE(tabs->GetSplitForTab(0));
  if (delayed_done) {
    base::RunLoop().RunUntilIdle();
    EXPECT_FALSE(tabs->GetSplitForTab(0));
  }
  source->OnDragDone();
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(tabs->GetSplitForTab(0));
  EXPECT_EQ(tabs->GetSplitForTab(0), tabs->GetSplitForTab(1));
  EXPECT_FALSE(tabs->GetSplitForTab(2));
  EXPECT_EQ(target_id_, TabIdentity::GetId(tabs->GetActiveWebContents()));
  EXPECT_TRUE(Named(Root(), u"Split tabs"));
  OrganizationModel after;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &after,
                               nullptr));
  EXPECT_EQ(before.snapshot(), after.snapshot());
}

IN_PROC_BROWSER_TEST_F(SidebarSplitDropBrowserTest,
                       ClearAndUndoKeepTheSplitAndRestoreTheOtherPage) {
  auto* tabs = browser()->GetTabStripModel();
  auto* other = tabs->GetWebContentsAt(2);
  ASSERT_TRUE(SplitTabs(browser(), source_id_, target_id_));
  base::RunLoop().RunUntilIdle();
  auto pair = tabs->GetSplitForTab(0);
  ASSERT_TRUE(pair);
  auto* clear = Named(Root(), u"Clear Temporary tabs");
  ASSERT_TRUE(clear);
  views::test::ButtonTestApi(views::Button::AsButton(clear))
      .NotifyDefaultMouseClick();
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(2, tabs->count());
  EXPECT_EQ(pair, tabs->GetSplitForTab(0));
  EXPECT_EQ(pair, tabs->GetSplitForTab(1));
  ASSERT_TRUE(Named(Root(), u"Split and grouped tabs stay open."));
  auto* undo = Named(Root(), u"Undo clear of Temporary tabs");
  ASSERT_TRUE(undo);
  views::test::ButtonTestApi(views::Button::AsButton(undo))
      .NotifyDefaultMouseClick();
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(3, tabs->count());
  EXPECT_EQ(other, tabs->GetWebContentsAt(2));
  EXPECT_EQ(pair, tabs->GetSplitForTab(0));
  EXPECT_EQ(pair, tabs->GetSplitForTab(1));
  EXPECT_TRUE(Named(Root(), u"Split tabs"));
}

IN_PROC_BROWSER_TEST_F(SidebarSplitDropBrowserTest,
                       EdgeReordersAndStaleCenterDropDoesNothing) {
  auto* tabs = browser()->GetTabStripModel();
  Root()->DeprecatedLayoutImmediately();
  auto* source = Row(Root(), u"Source")->button();
  auto* destination = Row(Root(), u"Target");
  ui::OSExchangeData data;
  source->drag_controller()->WriteDragDataForView(source, gfx::Point(10, 10),
                                                  &data);
  views::View* target = source;
  while (target && !target->CanDrop(data))
    target = target->parent();
  ASSERT_TRUE(target);
  auto point = gfx::Point(destination->width() / 2, 1);
  views::View::ConvertPointToTarget(destination, target, &point);
  ui::DropTargetEvent edge(data, gfx::PointF(point), gfx::PointF(point),
                           ui::DragDropTypes::DRAG_MOVE);
  source->drag_controller()->OnWillStartDragForView(source);
  auto drop = target->GetDropCallback(edge);
  ASSERT_TRUE(drop);
  auto operation = ui::mojom::DragOperation::kNone;
  std::move(drop).Run(edge, operation, nullptr);
  EXPECT_EQ(ui::mojom::DragOperation::kMove, operation);
  source->OnDragDone();
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(tabs->GetSplitForTab(0));
  OrganizationModel saved;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &saved,
                               nullptr));
  EXPECT_EQ(source_id_, saved.Children("").front());

  // A queued drop must resolve both live IDs again, not use stale indices.
  Root()->DeprecatedLayoutImmediately();
  source = Row(Root(), u"Source")->button();
  destination = Row(Root(), u"Target");
  source->drag_controller()->OnWillStartDragForView(source);
  point = destination->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToTarget(destination, target, &point);
  ui::DropTargetEvent center(data, gfx::PointF(point), gfx::PointF(point),
                             ui::DragDropTypes::DRAG_MOVE);
  drop = target->GetDropCallback(center);
  ASSERT_TRUE(drop);
  std::move(drop).Run(center, operation, nullptr);
  tabs->CloseWebContentsAt(0, TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  source->OnDragDone();
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(2, tabs->count());
  EXPECT_FALSE(tabs->GetSplitForTab(0));
  EXPECT_FALSE(tabs->GetSplitForTab(1));
}

IN_PROC_BROWSER_TEST_F(SidebarSplitDropBrowserTest,
                       DragSplitHalfToTemporarySeparatesAndMovesOnlyThatTab) {
  auto* tabs = browser()->GetTabStripModel();
  auto* root = BrowserView::GetBrowserViewForBrowser(browser());
  tabs->ActivateTabAt(0);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(root->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  ASSERT_TRUE(SplitTabs(browser(), source_id_, target_id_));
  base::RunLoop().RunUntilIdle();
  root->DeprecatedLayoutImmediately();
  auto* source_row = Row(root, u"Source");
  ASSERT_TRUE(source_row);
  auto* source = source_row->button();
  ui::OSExchangeData data;
  source->drag_controller()->WriteDragDataForView(source, gfx::Point(10, 10),
                                                  &data);
  views::View* target = source;
  while (target && !target->CanDrop(data))
    target = target->parent();
  ASSERT_TRUE(target);
  auto* heading = Named(root, u"Temporary");
  ASSERT_TRUE(heading);
  auto point = heading->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToTarget(heading, target, &point);
  ui::DropTargetEvent event(data, gfx::PointF(point), gfx::PointF(point),
                            ui::DragDropTypes::DRAG_MOVE);
  source->drag_controller()->OnWillStartDragForView(source);
  EXPECT_EQ(ui::DragDropTypes::DRAG_MOVE, target->OnDragUpdated(event));
  auto drop = target->GetDropCallback(event);
  ASSERT_TRUE(drop);
  auto operation = ui::mojom::DragOperation::kNone;
  std::move(drop).Run(event, operation, nullptr);
  source->OnDragDone();
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(ui::mojom::DragOperation::kMove, operation);
  EXPECT_EQ(3, tabs->count());
  EXPECT_FALSE(tabs->GetSplitForTab(0));
  EXPECT_FALSE(tabs->GetSplitForTab(1));
  EXPECT_FALSE(Named(root, u"Split tabs"));
  OrganizationModel saved;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &saved,
                               nullptr));
  ASSERT_TRUE(saved.Find(source_id_));
  ASSERT_TRUE(saved.Find(target_id_));
  EXPECT_FALSE(saved.Find(source_id_)->saved);
  EXPECT_TRUE(saved.Find(source_id_)->parent.empty());
  EXPECT_TRUE(saved.Find(target_id_)->saved);

  // The explicit unsplit command followed by the same section drop also works.
  tabs->ActivateTabAt(1);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(root->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  ASSERT_TRUE(SplitTabs(browser(), source_id_, target_id_));
  ASSERT_TRUE(RunSplitAction(browser(), source_id_, SplitAction::kSeparate));
  base::RunLoop().RunUntilIdle();
  root->DeprecatedLayoutImmediately();
  source_row = Row(root, u"Source");
  ASSERT_TRUE(source_row);
  source = source_row->button();
  source->drag_controller()->OnWillStartDragForView(source);
  point = heading->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToTarget(heading, target, &point);
  ui::DropTargetEvent unsplit_event(data, gfx::PointF(point),
                                    gfx::PointF(point),
                                    ui::DragDropTypes::DRAG_MOVE);
  EXPECT_EQ(ui::DragDropTypes::DRAG_MOVE, target->OnDragUpdated(unsplit_event));
  drop = target->GetDropCallback(unsplit_event);
  ASSERT_TRUE(drop);
  std::move(drop).Run(unsplit_event, operation, nullptr);
  source->OnDragDone();
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &saved,
                               nullptr));
  EXPECT_FALSE(saved.Find(source_id_)->saved);
  EXPECT_TRUE(saved.Find(target_id_)->saved);
  EXPECT_EQ(3, tabs->count());
}

IN_PROC_BROWSER_TEST_F(SidebarSplitDropBrowserTest,
                       SelfFavoritesAndExistingPairAreNotSplitTargets) {
  EXPECT_FALSE(CanSplitTabs(browser(), source_id_, source_id_));
  auto* tabs = browser()->GetTabStripModel();
  tabs->SetTabPinned(0, true);
  EXPECT_FALSE(CanSplitTabs(browser(), source_id_, target_id_));
  tabs->SetTabPinned(0, false);
  ASSERT_TRUE(SplitTabs(browser(), source_id_, target_id_));
  EXPECT_FALSE(CanSplitTabs(browser(), source_id_, target_id_));
}

IN_PROC_BROWSER_TEST_F(SidebarSplitDropBrowserTest,
                       CommandBarAddsAndRemovesSplitWithoutClosingTabs) {
  auto* tabs = browser()->GetTabStripModel();
  const int original_count = tabs->count();
  auto run = [&](std::u16string query) {
    chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
    views::Textfield* field = nullptr;
    views::View* command_root = nullptr;
    EXPECT_TRUE(base::test::RunUntil([&] {
      for (auto widget : views::Widget::GetAllOwnedWidgets(
               Root()->GetWidget()->GetNativeView())) {
        field = views::AsViewClass<views::Textfield>(
            Named(widget->GetContentsView(), u"Search or enter a URL"));
        if (field) {
          command_root = widget->GetContentsView();
          return true;
        }
      }
      return false;
    }));
    ASSERT_TRUE(field);
    ASSERT_TRUE(command_root);
    EXPECT_FALSE(Named(command_root, u"Add Split View"));
    EXPECT_FALSE(Named(command_root, u"Remove Split View"));
    field->InsertOrReplaceText(u">");
    const bool removing = query == u">Remove Split View";
    EXPECT_EQ(!removing, Named(command_root, u"Add Split View") != nullptr);
    EXPECT_EQ(removing, Named(command_root, u"Remove Split View") != nullptr);
    // Real key dispatch into the shell-owned command bar, not a test callback.
    field->InsertOrReplaceText(query.substr(1));
    static_cast<views::View*>(field)->OnKeyPressed(
        ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE));
    base::RunLoop().RunUntilIdle();
  };
  run(u">Add Split View");
  ASSERT_EQ(original_count + 1, tabs->count());
  ASSERT_TRUE(tabs->GetSplitForTab(tabs->active_index()));
  run(u">Remove Split View");
  EXPECT_EQ(original_count + 1, tabs->count());
  EXPECT_FALSE(tabs->GetSplitForTab(tabs->active_index()));
}
}  // namespace
}  // namespace personal
