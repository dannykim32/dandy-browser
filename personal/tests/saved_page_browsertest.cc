// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include <set>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/scoped_observation.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/run_until.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "net/test/embedded_test_server/controllable_http_response.h"
#include "personal/command_bar.h"
#include "personal/identity.h"
#include "personal/organization_prefs.h"
#include "personal/organization_row.h"
#include "personal/saved_pages.h"
#include "personal/workspace.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/drop_target_event.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/drag_controller.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace personal {
namespace {
views::View* Named(views::View* view, std::u16string_view name) {
  if (auto* row = views::AsViewClass<OrganizationRow>(view))
    if (views::AsViewClass<views::LabelButton>(row->button())->GetText() ==
        name)
      return row->button();
  for (const auto& child : view->children())
    if (auto* found = Named(child, name))
      return found;
  return nullptr;
}
views::View* NamedView(views::View* view, std::u16string_view name) {
  if (view->GetViewAccessibility().GetCachedName() == name)
    return view;
  for (const auto& child : view->children())
    if (auto* found = NamedView(child, name))
      return found;
  return nullptr;
}
views::Button* NamedButtonWithPrefix(views::View* view,
                                     std::u16string_view prefix) {
  if (auto* button = views::AsViewClass<views::Button>(view);
      button && base::StartsWith(
                    view->GetViewAccessibility().GetCachedName(), prefix))
    return button;
  for (const auto& child : view->children())
    if (auto* found = NamedButtonWithPrefix(child, prefix))
      return found;
  return nullptr;
}
struct MovedPin {
  raw_ptr<BrowserWindowInterface> owner = nullptr;
  std::string id;
  OrganizationModel intent;
};

class OnNextShow : public views::WidgetObserver {
 public:
  OnNextShow(views::Widget* widget, base::OnceClosure callback)
      : callback_(std::move(callback)) {
    observation_.Observe(widget);
  }
  void OnWidgetVisibilityChanged(views::Widget*, bool visible) override {
    if (!visible || !callback_)
      return;
    observation_.Reset();
    std::move(callback_).Run();
  }
  void OnWidgetDestroying(views::Widget*) override { observation_.Reset(); }

 private:
  base::OnceClosure callback_;
  base::ScopedObservation<views::Widget, views::WidgetObserver> observation_{
      this};
};

class SavedPageBrowserTest : public InProcessBrowserTest {
 public:
  SavedPageBrowserTest() { UseSoftwareCompositing(); }
  void CloseAuxiliaryBrowser(BrowserWindowInterface* browser) {
    CloseBrowserSynchronously(browser);
  }


 protected:
  views::View* Root() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }
  void PrepareMovedPin(BrowserWindowInterface* origin, MovedPin* pin) {
    auto* tabs = origin->GetTabStripModel();
    ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(),
                                       GURL("chrome://version/")));
    pin->id = TabIdentity::GetId(tabs->GetActiveWebContents());
    auto* view = BrowserView::GetBrowserViewForBrowser(origin);
    ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
        ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
    base::RunLoop().RunUntilIdle();
    const auto space = SpaceIdentity::GetId(origin);
    ASSERT_TRUE(ReadOrganization(origin->GetProfile()->GetPrefs(), space,
                                 &pin->intent, nullptr));
    ASSERT_TRUE(pin->intent.Find(pin->id));
    chrome::NewTab(origin, NewTabTypes::kNewTabCommand);
    tabs->ActivateTabAt(0);
    chrome::MoveActiveTabToNewWindow(origin);
    ASSERT_TRUE(base::test::RunUntil([&] {
      GlobalBrowserCollection::GetInstance()->ForEach(
          [&](BrowserWindowInterface* candidate) {
            if (candidate != origin &&
                candidate->GetProfile() == origin->GetProfile()) {
              for (int i = 0; i < candidate->GetTabStripModel()->count(); ++i)
                if (TabIdentity::ExistingId(
                        candidate->GetTabStripModel()->GetWebContentsAt(i)) ==
                    pin->id)
                  pin->owner = candidate;
            }
            return true;
          });
      return pin->owner != nullptr;
    }));
    chrome::NewTab(pin->owner, NewTabTypes::kNewTabCommand);
    ASSERT_EQ(pin->owner->GetTabStripModel()->count(), 2);
    WorkspaceController::Get().Select(space);
    base::RunLoop().RunUntilIdle();
    ASSERT_FALSE(pin->owner->GetWindow()->IsVisible());
  }
  void DropPinToTemporary(std::u16string_view title) {
    auto* source = Named(Root(), title);
    ASSERT_TRUE(source);
    auto* heading = NamedView(Root(), u"Temporary");
    ASSERT_TRUE(heading);
    Root()->DeprecatedLayoutImmediately();
    ASSERT_TRUE(source->drag_controller());
    ui::OSExchangeData data;
    source->drag_controller()->WriteDragDataForView(source, gfx::Point(10, 10),
                                                    &data);
    auto* target = source;
    while (target && !target->CanDrop(data))
      target = target->parent();
    ASSERT_TRUE(target);
    auto point = heading->parent()->GetLocalBounds().CenterPoint();
    views::View::ConvertPointToTarget(heading->parent(), target, &point);
    ui::DropTargetEvent event(data, gfx::PointF(point), gfx::PointF(point),
                              ui::DragDropTypes::DRAG_MOVE);
    source->drag_controller()->OnWillStartDragForView(source);
    auto drop = target->GetDropCallback(event);
    ASSERT_TRUE(drop);
    auto operation = ui::mojom::DragOperation::kNone;
    std::move(drop).Run(event, operation, nullptr);
    source->OnDragDone();
    base::RunLoop().RunUntilIdle();
  }
};

IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       CloseLeavesReopenableOriginalPage) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* tabs = browser()->GetTabStripModel();
  const auto original = embedded_test_server()->GetURL("/title2.html");
  ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(), original));
  const auto id = TabIdentity::GetId(tabs->GetActiveWebContents());
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  ASSERT_TRUE(model.Find(id)->saved);
  ASSERT_EQ(model.Find(id)->saved_url, original.spec());
  ASSERT_EQ(model.Find(id)->saved_title, "Title Of Awesomeness");
  ASSERT_TRUE(
      content::NavigateToURL(tabs->GetActiveWebContents(),
                             embedded_test_server()->GetURL("/title3.html")));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  tabs->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE |
                                  TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  base::RunLoop().RunUntilIdle();
  auto* pin = Named(Root(), u"Title Of Awesomeness");
  ASSERT_TRUE(pin)
      << "Closing a saved page must leave its original page in Pinned";
  views::test::ButtonTestApi(views::Button::AsButton(pin))
      .NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tabs->GetActiveWebContents()->GetLastCommittedURL() == original;
  }));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), id);
  EXPECT_EQ(tabs->count(), 2);
  // The old navigation session and the saved page can coexist; Chromium must
  // give the restored historical contents its own live identity on collision.
  chrome::RestoreTab(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return tabs->count() == 3; }));
  EXPECT_NE(TabIdentity::GetId(tabs->GetActiveWebContents()), id);
  std::set<std::string> ids;
  for (int i = 0; i < tabs->count(); ++i)
    EXPECT_TRUE(
        ids.insert(TabIdentity::GetId(tabs->GetWebContentsAt(i))).second);
}
IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       PinWhileLoadingKeepsTheVisibleDestination) {
  net::test_server::ControllableHttpResponse slow(embedded_test_server(),
                                                  "/title3.html?pending-pin");
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* tabs = browser()->GetTabStripModel();
  auto* contents = tabs->GetActiveWebContents();
  const auto previous = embedded_test_server()->GetURL("/title2.html");
  const auto destination =
      embedded_test_server()->GetURL("/title3.html?pending-pin");
  ASSERT_TRUE(content::NavigateToURL(contents, previous));
  contents->GetController().LoadURL(destination, content::Referrer(),
                                    ui::PAGE_TRANSITION_TYPED, std::string());
  slow.WaitForRequest();
  ASSERT_EQ(contents->GetVisibleURL(), destination);
  ASSERT_EQ(contents->GetLastCommittedURL(), previous);
  const auto id = TabIdentity::GetId(contents);
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  // Complete the request before asserting so a failed expectation cannot leave
  // the server waiting for an unfinished connection during test teardown.
  slow.Send("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n"
            "<title>Pending destination</title><p>Loaded</p>");
  slow.Done();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  base::RunLoop().RunUntilIdle();
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  ASSERT_TRUE(model.Find(id));
  EXPECT_EQ(model.Find(id)->saved_url, destination.spec());
  EXPECT_EQ(model.Find(id)->saved_title, "Pending destination");
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  tabs->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(OpenSavedPage(browser(), model, id));
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  EXPECT_EQ(tabs->GetActiveWebContents()->GetLastCommittedURL(), destination);
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), id);
}
IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       ReplaceWhileLoadingKeepsTheVisibleDestination) {
  net::test_server::ControllableHttpResponse slow(
      embedded_test_server(), "/title3.html?pending-replace");
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  const auto previous = embedded_test_server()->GetURL("/title2.html");
  const auto destination =
      embedded_test_server()->GetURL("/title3.html?pending-replace");
  ASSERT_TRUE(content::NavigateToURL(contents, previous));
  const auto id = TabIdentity::GetId(contents);
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  ASSERT_EQ(model.Find(id)->saved_url, previous.spec());
  contents->GetController().LoadURL(destination, content::Referrer(),
                                    ui::PAGE_TRANSITION_TYPED, std::string());
  slow.WaitForRequest();
  EXPECT_EQ(contents->GetVisibleURL(), destination);
  EXPECT_TRUE(
      CanRunSavedPageAction(browser(), model, id, SavedPageAction::kReplace));
  EXPECT_TRUE(CanRunCommandBarAction(browser(), CommandBarAction::kReplacePin));
  EXPECT_TRUE(CanRunCommandBarAction(browser(), CommandBarAction::kResetPin));
  EXPECT_TRUE(ReplaceSavedPage(browser(), &model, id));
  EXPECT_EQ(model.Find(id)->saved_url, destination.spec());
  EXPECT_TRUE(model.Find(id)->saved_title.empty())
      << "Do not attach the previous page's title to a pending destination";
  slow.Send("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n"
            "<title>Replacement destination</title><p>Loaded</p>");
  slow.Done();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  CaptureSavedPages(browser(), &model);
  EXPECT_EQ(model.Find(id)->saved_title, "Replacement destination");
  ASSERT_TRUE(content::NavigateToURL(contents, previous));
  CaptureSavedPages(browser(), &model);
  EXPECT_EQ(model.Find(id)->saved_url, destination.spec());
}
IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       FailedReloadRetainsPinnedTitleAndDestination) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  const auto url = embedded_test_server()->GetURL("/title2.html");
  ASSERT_TRUE(content::NavigateToURL(contents, url));
  const auto id = TabIdentity::GetId(contents);
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(embedded_test_server()->ShutdownAndWaitUntilComplete());
  content::TestNavigationObserver failed(contents);
  contents->GetController().Reload(content::ReloadType::BYPASSING_CACHE, false);
  failed.Wait();
  ASSERT_FALSE(failed.last_navigation_succeeded());
  ASSERT_TRUE(contents->GetPrimaryMainFrame()->IsErrorDocument());
  base::RunLoop().RunUntilIdle();
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  ASSERT_TRUE(model.Find(id));
  EXPECT_EQ(model.Find(id)->saved_title, "Title Of Awesomeness");
  EXPECT_EQ(model.Find(id)->saved_url, url.spec());
  EXPECT_TRUE(Named(Root(), u"Title Of Awesomeness"));
}

IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       ReopeningPinKeepsItsKnownTitleWhileLoading) {
  net::test_server::ControllableHttpResponse first(embedded_test_server(),
                                                  "/title2.html?reopen-title");
  net::test_server::ControllableHttpResponse reopen(embedded_test_server(),
                                                   "/title2.html?reopen-title");
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* tabs = browser()->GetTabStripModel();
  auto* contents = tabs->GetActiveWebContents();
  const auto destination =
      embedded_test_server()->GetURL("/title2.html?reopen-title");
  contents->GetController().LoadURL(destination, content::Referrer(),
                                    ui::PAGE_TRANSITION_TYPED, std::string());
  first.WaitForRequest();
  first.Send("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n"
             "Cache-Control: no-store\r\n\r\n<title>Known saved title</title>");
  first.Done();
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  const auto id = TabIdentity::GetId(contents);
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  tabs->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  base::RunLoop().RunUntilIdle();
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  ASSERT_TRUE(OpenSavedPage(browser(), model, id));
  reopen.WaitForRequest();
  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(Named(Root(), u"Known saved title"))
      << "Retain a known label until the reopened page supplies its own title";
  reopen.Send("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n"
              "Cache-Control: no-store\r\n\r\n<title>Loaded title</title>");
  reopen.Done();
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(Named(Root(), u"Loaded title"));
}
IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       ClosedFavoriteReopensOriginalAsNativePin) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* tabs = browser()->GetTabStripModel();
  const auto original = embedded_test_server()->GetURL("/title2.html");
  ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(), original));
  const auto id = TabIdentity::GetId(tabs->GetActiveWebContents());
  tabs->SetTabPinned(tabs->active_index(), true);
  base::RunLoop().RunUntilIdle();
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  ASSERT_TRUE(model.Find(id));
  EXPECT_TRUE(model.Find(id)->favorite);
  EXPECT_FALSE(model.Find(id)->saved);
  EXPECT_EQ(model.Find(id)->saved_url, original.spec());
  ASSERT_TRUE(content::NavigateToURL(
      tabs->GetActiveWebContents(), embedded_test_server()->GetURL("/title3.html")));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  tabs->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE |
                                  TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  ASSERT_TRUE(model.Find(id));
  EXPECT_TRUE(model.Find(id)->favorite);
  EXPECT_EQ(model.Find(id)->saved_url, original.spec());
  EXPECT_EQ(model.Find(id)->saved_title, "Title Of Awesomeness");
  auto* tile = NamedButtonWithPrefix(Root(), u"Title Of Awesomeness");
  ASSERT_TRUE(tile) << "A closed Favorite must retain its tile";
  views::test::ButtonTestApi(tile).NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tabs->GetActiveWebContents()->GetLastCommittedURL() == original;
  }));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), id);
  EXPECT_TRUE(tabs->GetActiveTab()->IsPinned());
  tabs->SetTabPinned(tabs->active_index(), false);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  EXPECT_FALSE(model.Find(id)->favorite);
  EXPECT_FALSE(model.Find(id)->saved);
  EXPECT_TRUE(model.Find(id)->saved_url.empty());
}
IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       FavoriteOverflowStaysAboveTemporaryTabs) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* tabs = browser()->GetTabStripModel();
  std::vector<std::string> ids;
  for (int i = 1; i <= 5; ++i) {
    if (i > 1)
      chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
    auto* contents = tabs->GetActiveWebContents();
    ASSERT_TRUE(content::NavigateToURL(
        contents, embedded_test_server()->GetURL("/title2.html")));
    ASSERT_TRUE(content::ExecJs(
        contents, "document.title='Favorite " + std::to_string(i) + "'"));
    ids.push_back(TabIdentity::GetId(contents));
    tabs->SetTabPinned(tabs->active_index(), true);
  }
  base::RunLoop().RunUntilIdle();
  auto* saved = NamedView(Root(), u"Pinned tabs and folders");
  auto* temporary = NamedView(Root(), u"Temporary tabs");
  ASSERT_TRUE(saved);
  ASSERT_TRUE(temporary);
  EXPECT_TRUE(Named(saved, u"Favorite 5"));
  EXPECT_FALSE(Named(temporary, u"Favorite 5"));
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  for (int i = 0; i < 5; ++i) {
    ASSERT_TRUE(model.Find(ids[i]));
    EXPECT_FALSE(model.Find(ids[i])->saved)
        << "Favorite intent must not turn into an ordinary saved pin";
    EXPECT_TRUE(model.Find(ids[i])->favorite);
    EXPECT_TRUE(tabs->GetTabAtIndex(i)->IsPinned());
  }
}
IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       UndoPinPreservesLiveNavigationAndNewTabs) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* tabs = browser()->GetTabStripModel();
  auto* contents = tabs->GetActiveWebContents();
  const auto original = embedded_test_server()->GetURL("/title2.html");
  const auto current = embedded_test_server()->GetURL("/title3.html");
  ASSERT_TRUE(content::NavigateToURL(contents, original));
  const auto id = TabIdentity::GetId(contents);
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  ASSERT_TRUE(content::NavigateToURL(contents, current));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  const auto new_id = TabIdentity::GetId(tabs->GetActiveWebContents());
  base::RunLoop().RunUntilIdle();
  auto* undo = NamedView(Root(), u"Undo last sidebar organization edit");
  ASSERT_TRUE(undo && undo->GetVisible() && undo->GetEnabled());
  views::test::ButtonTestApi(views::Button::AsButton(undo))
      .NotifyDefaultMouseClick();
  base::RunLoop().RunUntilIdle();
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  ASSERT_TRUE(model.Find(id));
  EXPECT_FALSE(model.Find(id)->saved);
  EXPECT_TRUE(model.Find(new_id));
  EXPECT_EQ(tabs->count(), 2);
  EXPECT_EQ(tabs->GetWebContentsAt(0), contents);
  EXPECT_EQ(contents->GetLastCommittedURL(), current);
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), new_id);
  EXPECT_FALSE(undo->GetVisible());
}
IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest, UndoNewFolderAfterCancelNaming) {
  auto* create = NamedView(Root(), u"New folder in Pinned");
  ASSERT_TRUE(create);
  views::test::ButtonTestApi(views::Button::AsButton(create))
      .NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(Root(), u"Rename New folder"); }));
  auto* field = views::AsViewClass<views::Textfield>(
      NamedView(Root(), u"Rename New folder"));
  ASSERT_TRUE(field);
  EXPECT_FALSE(NamedView(Root(), u"Undo last sidebar organization edit")
                   ->GetEnabled());
  auto* row = views::AsViewClass<OrganizationRow>(field->parent());
  ASSERT_TRUE(row);
  row->HandleKeyEvent(field, ui::KeyEvent(ui::EventType::kKeyPressed,
                                          ui::VKEY_ESCAPE, ui::EF_NONE));
  base::RunLoop().RunUntilIdle();
  auto* undo = NamedView(Root(), u"Undo last sidebar organization edit");
  ASSERT_TRUE(undo && undo->GetVisible() && undo->GetEnabled());
  views::test::ButtonTestApi(views::Button::AsButton(undo))
      .NotifyDefaultMouseClick();
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(Named(Root(), u"New folder"));
  EXPECT_FALSE(undo->GetVisible());
  EXPECT_EQ(browser()->GetTabStripModel()->count(), 1);
}
IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       UndoTemporaryMoveKeepsCurrentPageAndOriginalIntent) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* tabs = browser()->GetTabStripModel();
  auto* contents = tabs->GetActiveWebContents();
  const auto original = embedded_test_server()->GetURL("/title2.html");
  const auto current = embedded_test_server()->GetURL("/title3.html");
  ASSERT_TRUE(content::NavigateToURL(contents, original));
  const auto id = TabIdentity::GetId(contents);
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  ASSERT_TRUE(content::NavigateToURL(contents, current));
  base::RunLoop().RunUntilIdle();
  DropPinToTemporary(contents->GetTitle());
  auto* undo = NamedView(Root(), u"Undo last sidebar organization edit");
  ASSERT_TRUE(undo && undo->GetVisible() && undo->GetEnabled());
  views::test::ButtonTestApi(views::Button::AsButton(undo))
      .NotifyDefaultMouseClick();
  base::RunLoop().RunUntilIdle();
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  ASSERT_TRUE(model.Find(id));
  EXPECT_TRUE(model.Find(id)->saved);
  EXPECT_EQ(model.Find(id)->saved_url, original.spec());
  EXPECT_EQ(tabs->GetActiveWebContents(), contents);
  EXPECT_EQ(contents->GetLastCommittedURL(), current);
}
IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       StaleUndoPreservesNewerOrganization) {
  ASSERT_TRUE(embedded_test_server()->Start());
  ASSERT_TRUE(content::NavigateToURL(
      browser()->GetTabStripModel()->GetActiveWebContents(),
      embedded_test_server()->GetURL("/title2.html")));
  const auto id =
      TabIdentity::GetId(browser()->GetTabStripModel()->GetActiveWebContents());
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  auto* undo = NamedView(Root(), u"Undo last sidebar organization edit");
  ASSERT_TRUE(undo && undo->GetVisible());
  OrganizationModel newer;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &newer,
                               nullptr));
  ASSERT_TRUE(newer.Rename(id, "Later explicit alias", nullptr));
  ASSERT_TRUE(WriteOrganization(browser()->GetProfile()->GetPrefs(),
                                SpaceIdentity::GetId(browser()), newer,
                                nullptr));
  views::test::ButtonTestApi(views::Button::AsButton(undo))
      .NotifyDefaultMouseClick();
  base::RunLoop().RunUntilIdle();
  OrganizationModel actual;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &actual,
                               nullptr));
  EXPECT_EQ(actual.snapshot(), newer.snapshot());
  EXPECT_TRUE(Named(Root(), u"Later explicit alias"));
  EXPECT_FALSE(undo->GetVisible());
}
IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest, UndoRespectsLayoutHold) {
  ASSERT_TRUE(content::NavigateToURL(
      browser()->GetTabStripModel()->GetActiveWebContents(),
      GURL("chrome://version/")));
  const auto id =
      TabIdentity::GetId(browser()->GetTabStripModel()->GetActiveWebContents());
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  auto* undo = NamedView(Root(), u"Undo last sidebar organization edit");
  ASSERT_TRUE(undo && undo->GetVisible());
  {
    auto hold = WorkspaceController::Get().PreventSwitchingDuringDrag();
    views::test::ButtonTestApi(views::Button::AsButton(undo))
        .NotifyDefaultMouseClick();
    OrganizationModel held;
    ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                                 SpaceIdentity::GetId(browser()), &held,
                                 nullptr));
    EXPECT_TRUE(held.Find(id)->saved);
  }
  views::test::ButtonTestApi(views::Button::AsButton(undo))
      .NotifyDefaultMouseClick();
  base::RunLoop().RunUntilIdle();
  OrganizationModel released;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &released,
                               nullptr));
  EXPECT_FALSE(released.Find(id)->saved);
}
IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest, LastPinnedCloseKeepsSpaceOpen) {
  auto* tabs = browser()->GetTabStripModel();
  ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(),
                                     GURL("chrome://version/")));
  const auto title = tabs->GetActiveWebContents()->GetTitle();
  const auto id = TabIdentity::GetId(tabs->GetActiveWebContents());
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  chrome::ExecuteCommand(browser(), IDC_CLOSE_TAB);
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(tabs->count(), 1);
  EXPECT_NE(TabIdentity::GetId(tabs->GetActiveWebContents()), id);
  ASSERT_TRUE(Named(Root(), title));
}

IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest, ResetAndReplaceAreExplicit) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* tabs = browser()->GetTabStripModel();
  auto* contents = tabs->GetActiveWebContents();
  const auto original = embedded_test_server()->GetURL("/title2.html");
  const auto replacement = embedded_test_server()->GetURL("/title3.html");
  ASSERT_TRUE(content::NavigateToURL(contents, original));
  const auto id = TabIdentity::GetId(contents);
  OrganizationModel model;
  ASSERT_TRUE(model.AdoptTab(id, nullptr));
  ASSERT_TRUE(model.SetSaved(id, true, nullptr));
  CaptureSavedPages(browser(), &model);
  ASSERT_EQ(model.Find(id)->saved_url, original.spec());
  ASSERT_TRUE(content::NavigateToURL(contents, replacement));
  CaptureSavedPages(browser(), &model);
  EXPECT_EQ(model.Find(id)->saved_url, original.spec());
  ASSERT_TRUE(ResetSavedPage(browser(), model, id));
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  EXPECT_EQ(contents->GetLastCommittedURL(), original);
  ASSERT_TRUE(content::NavigateToURL(contents, replacement));
  ASSERT_TRUE(ReplaceSavedPage(browser(), &model, id));
  EXPECT_EQ(model.Find(id)->saved_url, replacement.spec());
  ASSERT_TRUE(content::NavigateToURL(contents, original));
  ASSERT_TRUE(ResetSavedPage(browser(), model, id));
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  EXPECT_EQ(contents->GetLastCommittedURL(), replacement);
  EXPECT_EQ(tabs->count(), 1);
}

IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest, PRE_DormantPinSurvivesRestart) {
  auto* tabs = browser()->GetTabStripModel();
  ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(),
                                     GURL("chrome://version/")));
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  tabs->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE |
                                  TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  base::RunLoop().RunUntilIdle();
}
IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest, DormantPinSurvivesRestart) {
  auto* tabs = browser()->GetTabStripModel();
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  const Node* page = nullptr;
  for (const auto& node : model.snapshot())
    if (node.saved_url == "chrome://version/")
      page = &node;
  ASSERT_TRUE(page);
  const auto id = page->id;
  const auto title = base::UTF8ToUTF16(page->saved_title);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return Named(Root(), title) != nullptr; }));
  auto* pin = Named(Root(), title);
  const int before = tabs->count();
  views::test::ButtonTestApi(views::Button::AsButton(pin))
      .NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tabs->GetActiveWebContents()->GetLastCommittedURL() ==
           GURL("chrome://version/");
  }));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), id);
  EXPECT_EQ(tabs->count(), before + 1);
  // A second activation reuses the live page. History restore of the previous
  // session creates a different identity instead of merging two live tabs.
  ASSERT_TRUE(OpenSavedPage(browser(), model, id));
  EXPECT_EQ(tabs->count(), before + 1);
  chrome::RestoreTab(browser());
  base::RunLoop().RunUntilIdle();
  int matches = 0;
  for (int i = 0; i < tabs->count(); ++i)
    matches += TabIdentity::GetId(tabs->GetWebContentsAt(i)) == id;
  EXPECT_EQ(matches, 1);
}

IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       PRE_DormantFavoriteSurvivesRestart) {
  auto* tabs = browser()->GetTabStripModel();
  ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(),
                                     GURL("chrome://version/")));
  const auto id = TabIdentity::GetId(tabs->GetActiveWebContents());
  tabs->SetTabPinned(tabs->active_index(), true);
  base::RunLoop().RunUntilIdle();
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  ASSERT_TRUE(model.Find(id));
  ASSERT_TRUE(model.Find(id)->favorite);
  ASSERT_EQ(model.Find(id)->saved_url, "chrome://version/");
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  tabs->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE |
                                  TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  base::RunLoop().RunUntilIdle();
}

IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       DormantFavoriteSurvivesRestart) {
  auto* tabs = browser()->GetTabStripModel();
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  const Node* favorite = nullptr;
  for (const auto& node : model.snapshot()) {
    if (node.favorite && node.saved_url == "chrome://version/")
      favorite = &node;
  }
  ASSERT_TRUE(favorite);
  const auto id = favorite->id;
  const auto title = base::UTF8ToUTF16(favorite->saved_title);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedButtonWithPrefix(Root(), title) != nullptr; }));
  const int before = tabs->count();
  views::test::ButtonTestApi(
      NamedButtonWithPrefix(Root(), title))
      .NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tabs->GetActiveWebContents()->GetLastCommittedURL() ==
           GURL("chrome://version/");
  }));
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), id);
  EXPECT_TRUE(tabs->GetActiveTab()->IsPinned());
  EXPECT_EQ(tabs->count(), before + 1);
  ASSERT_TRUE(OpenSavedPage(browser(), model, id));
  EXPECT_EQ(tabs->count(), before + 1);
}

IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       LongUnicodeTitleStillRetainsOriginal) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* tabs = browser()->GetTabStripModel();
  auto* contents = tabs->GetActiveWebContents();
  const auto url = embedded_test_server()->GetURL("/title2.html");
  ASSERT_TRUE(content::NavigateToURL(contents, url));
  ASSERT_TRUE(content::ExecJs(contents, "document.title = '界'.repeat(1500)"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return contents->GetTitle().size() == 1500; }));
  const auto id = TabIdentity::GetId(contents);
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  ASSERT_EQ(model.Find(id)->saved_url, url.spec());
  EXPECT_LE(model.Find(id)->saved_title.size(), 4096u);
  EXPECT_TRUE(base::IsStringUTF8(model.Find(id)->saved_title));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  tabs->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(OpenSavedPage(browser(), model, id));
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  EXPECT_EQ(tabs->GetActiveWebContents()->GetLastCommittedURL(), url);
}

IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       MovedLivePageIsRevealedWithoutMovingItBack) {
  auto* tabs = browser()->GetTabStripModel();
  ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(),
                                     GURL("chrome://version/")));
  const auto id = TabIdentity::GetId(tabs->GetActiveWebContents());
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  OrganizationModel model;
  const auto origin_space = SpaceIdentity::GetId(browser());
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               origin_space, &model, nullptr));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  tabs->ActivateTabAt(0);
  chrome::MoveActiveTabToNewWindow(browser());
  BrowserWindowInterface* moved = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* candidate) {
          if (candidate != browser() &&
              candidate->GetProfile() == browser()->GetProfile())
            for (int i = 0; i < candidate->GetTabStripModel()->count(); ++i)
              if (TabIdentity::ExistingId(
                      candidate->GetTabStripModel()->GetWebContentsAt(i)) == id)
                moved = candidate;
          return true;
        });
    return moved != nullptr;
  }));
  WorkspaceController::Get().Select(origin_space);
  base::RunLoop().RunUntilIdle();
  OrganizationModel before_drop;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               origin_space, &before_drop, nullptr));
  // An organization move requires a live page in its destination. Revealing
  // a different window must not consume this retained source pin.
  ASSERT_NO_FATAL_FAILURE(
      DropPinToTemporary(base::UTF8ToUTF16(model.Find(id)->saved_title)));
  OrganizationModel retained;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               origin_space, &retained, nullptr));
  ASSERT_TRUE(retained.Find(id));
  EXPECT_TRUE(retained.Find(id)->saved);
  EXPECT_EQ(retained.snapshot(), before_drop.snapshot());
  EXPECT_EQ(tabs->count(), 1);
  EXPECT_TRUE(browser()->GetWindow()->IsVisible());
  ASSERT_TRUE(OpenSavedPage(browser(), model, id));
  EXPECT_TRUE(moved->GetWindow()->IsVisible());
  EXPECT_EQ(tabs->count(), 1);
  auto* moved_tabs = moved->GetTabStripModel();
  ASSERT_EQ(moved_tabs->count(), 1);
  EXPECT_EQ(TabIdentity::GetId(moved_tabs->GetActiveWebContents()), id);
  chrome::NewTab(moved, NewTabTypes::kNewTabCommand);
  moved_tabs->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  base::RunLoop().RunUntilIdle();
  WorkspaceController::Get().Select(origin_space);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(OpenSavedPage(browser(), model, id));
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  EXPECT_EQ(tabs->count(), 2);
  EXPECT_EQ(tabs->GetActiveWebContents()->GetLastCommittedURL(),
            GURL("chrome://version/"));
}

IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       MovedRevealResolvesIdentityAfterPresentation) {
  MovedPin pin;
  ASSERT_NO_FATAL_FAILURE(PrepareMovedPin(browser(), &pin));
  bool changed = false;
  OnNextShow on_show(
      BrowserView::GetBrowserViewForBrowser(pin.owner)->GetWidget(),
      base::BindOnce(
          [](bool* changed, BrowserWindowInterface* owner) {
            *changed = true;
            owner->GetTabStripModel()->MoveWebContentsAt(0, 1, false);
          },
          &changed, pin.owner.get()));
  EXPECT_TRUE(OpenSavedPage(browser(), pin.intent, pin.id));
  ASSERT_TRUE(changed);
  EXPECT_EQ(TabIdentity::ExistingId(
                pin.owner->GetTabStripModel()->GetActiveWebContents()),
            pin.id);
}

IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       MovedRevealRefusesPageClosedDuringPresentation) {
  MovedPin pin;
  ASSERT_NO_FATAL_FAILURE(PrepareMovedPin(browser(), &pin));
  bool changed = false;
  OnNextShow on_show(
      BrowserView::GetBrowserViewForBrowser(pin.owner)->GetWidget(),
      base::BindOnce(
          [](bool* changed, BrowserWindowInterface* owner) {
            *changed = true;
            owner->GetTabStripModel()->CloseWebContentsAt(
                0, TabCloseTypes::CLOSE_USER_GESTURE);
          },
          &changed, pin.owner.get()));
  EXPECT_FALSE(OpenSavedPage(browser(), pin.intent, pin.id));
  ASSERT_TRUE(changed);
  EXPECT_EQ(pin.owner->GetTabStripModel()->count(), 1);
}

IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       MovedResetRefusesClosedOriginAfterPresentation) {
  MovedPin pin;
  auto* origin = CreateBrowser(browser()->GetProfile());
  ASSERT_NO_FATAL_FAILURE(PrepareMovedPin(origin, &pin));
  const auto origin_alive = origin->GetWeakPtr();
  bool changed = false;
  OnNextShow on_show(
      BrowserView::GetBrowserViewForBrowser(pin.owner)->GetWidget(),
      base::BindOnce(
          [](SavedPageBrowserTest* test, bool* changed,
             BrowserWindowInterface* origin) {
            *changed = true;
            test->CloseAuxiliaryBrowser(origin);
          },
          base::Unretained(this), &changed, origin));
  EXPECT_FALSE(ResetSavedPage(origin, pin.intent, pin.id));
  ASSERT_TRUE(changed);
  EXPECT_FALSE(origin_alive);
}

IN_PROC_BROWSER_TEST_F(SavedPageBrowserTest,
                       DormantPinToTemporaryOpensInDestination) {
  auto* tabs = browser()->GetTabStripModel();
  const GURL original("chrome://version/");
  ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(), original));
  const auto title = tabs->GetActiveWebContents()->GetTitle();
  const auto id = TabIdentity::GetId(tabs->GetActiveWebContents());
  ASSERT_TRUE(Root()->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  tabs->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  base::RunLoop().RunUntilIdle();
  ASSERT_NO_FATAL_FAILURE(DropPinToTemporary(title));
  ASSERT_EQ(tabs->count(), 2);
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  EXPECT_EQ(tabs->GetActiveWebContents()->GetLastCommittedURL(), original);
  EXPECT_EQ(TabIdentity::GetId(tabs->GetActiveWebContents()), id);
  OrganizationModel model;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &model,
                               nullptr));
  ASSERT_TRUE(model.Find(id));
  EXPECT_FALSE(model.Find(id)->saved);
  EXPECT_TRUE(model.Find(id)->saved_url.empty());
  auto* temporary = NamedView(Root(), u"Temporary tabs");
  ASSERT_TRUE(temporary);
  // Navigation completion and the sidebar's posted refresh are independent.
  // Observe the actual resulting row instead of racing that refresh task.
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return Named(temporary, title) != nullptr; }));
}

}  // namespace
}  // namespace personal
