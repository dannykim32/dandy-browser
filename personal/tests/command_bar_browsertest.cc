// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include <optional>

#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/run_until.h"
#include "base/uuid.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "personal/browser_snapshot.h"
#include "personal/command_bar.h"
#include "personal/identity.h"
#include "personal/organization_prefs.h"
#include "personal/shell_style.h"
#include "personal/workspace.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/base_window.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/textarea/textarea.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace personal {
namespace {
views::View* Named(views::View* root, std::u16string_view name) {
  if (!root->GetVisible())
    return nullptr;
  if (root->GetViewAccessibility().GetCachedName() == name)
    return root;
  for (auto child : root->children())
    if (auto* found = Named(child, name))
      return found;
  return nullptr;
}
class CommandBarBrowserTest : public InProcessBrowserTest {
 public:
  CommandBarBrowserTest() { UseSoftwareCompositing(); }

 protected:
  void SetUpOnMainThread() override {
    ASSERT_TRUE(embedded_test_server()->Start());
  }
  views::Textfield* FindField(std::u16string_view name) {
    auto* view = BrowserView::GetBrowserViewForBrowser(browser());
    for (auto widget :
         views::Widget::GetAllOwnedWidgets(view->GetWidget()->GetNativeView())) {
      if (!widget->IsClosed()) {
        if (auto* field = views::AsViewClass<views::Textfield>(
                Named(widget->GetContentsView(), name)))
          return field;
      }
    }
    return nullptr;
  }

  std::string MakeDormantPin(BrowserWindowInterface* owner) {
    auto* tabs = owner->GetTabStripModel();
    auto* contents = tabs->GetActiveWebContents();
    EXPECT_TRUE(content::NavigateToURL(
        contents, embedded_test_server()->GetURL("/title2.html")));
    EXPECT_TRUE(
        content::ExecJs(contents, "document.title='Retained Planning'"));
    const auto id = TabIdentity::GetId(contents);
    EXPECT_TRUE(BrowserView::GetBrowserViewForBrowser(owner)
                    ->GetFocusManager()
                    ->ProcessAccelerator(ui::Accelerator(
                        ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
    base::RunLoop().RunUntilIdle();
    chrome::NewTab(owner, NewTabTypes::kNewTabCommand);
    tabs->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE |
                                    TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
    base::RunLoop().RunUntilIdle();
    return id;
  }
};

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, EditAddressPreservesFullUrlAndTab) {
  auto* tabs = browser()->GetTabStripModel();
  auto* original = tabs->GetActiveWebContents();
  const int count = tabs->count();
  const auto url = embedded_test_server()->GetURL(
      "/title1.html?escaped=a%2Fb&item=" + std::string(159, 'a') + "#details");
  ASSERT_TRUE(content::NavigateToURL(original, url));
  chrome::ExecuteCommand(browser(), IDC_FOCUS_LOCATION);
  ASSERT_TRUE(base::test::RunUntil([&] { return FindField(u"Edit address"); }));
  auto* field = views::AsViewClass<views::Textarea>(FindField(u"Edit address"));
  ASSERT_TRUE(field);
  EXPECT_EQ(field->GetSelectedText(), base::UTF8ToUTF16(url.spec()));
  EXPECT_GT(field->GetNumLines(), 1u);
  EXPECT_GE(field->GetContentsBounds().height(),
            field->GetFontList().GetHeight() *
                static_cast<int>(field->GetNumLines()));
  auto destination = embedded_test_server()->GetURL("/title2.html?x=3#updated");
  field->InsertOrReplaceText(base::UTF8ToUTF16(destination.spec()));
  static_cast<views::View*>(field)->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return original->GetLastCommittedURL() == destination;
  }));
  EXPECT_EQ(tabs->count(), count);
  EXPECT_EQ(tabs->GetActiveWebContents(), original);
  EXPECT_FALSE(FindField(u"Edit address"));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, CancelAddressKeepsCollapsedSidebar) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* tabs = browser()->GetTabStripModel();
  auto* contents = tabs->GetActiveWebContents();
  const auto url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(content::NavigateToURL(contents, url));
  SetShellCollapsed(view, true);
  view->DeprecatedLayoutImmediately();
  chrome::ExecuteCommand(browser(), IDC_FOCUS_LOCATION);
  ASSERT_TRUE(base::test::RunUntil([&] { return FindField(u"Edit address"); }));
  auto* field = FindField(u"Edit address");
  field->InsertOrReplaceText(u"other page");
  static_cast<views::View*>(field)->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_ESCAPE, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil([&] { return !FindField(u"Edit address"); }));
  EXPECT_EQ(contents->GetLastCommittedURL(), url);
  EXPECT_TRUE(view->GetProperty(kShellCollapsedKey));
  chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return FindField(u"Search or enter a URL");
  }));
  EXPECT_TRUE(FindField(u"Search or enter a URL")->GetText().empty());
  FindField(u"Search or enter a URL")->GetWidget()->Close();
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, FindsAndReopensDormantPin) {
  const auto id = MakeDormantPin(browser());
  BrowserSpaceSnapshot snapshot;
  ASSERT_TRUE(CaptureBrowserSpaceSnapshot(browser(), &snapshot, nullptr));
  const SnapshotTab* dormant = nullptr;
  for (const auto& page : snapshot.tabs)
    if (page.id == id)
      dormant = &page;
  ASSERT_TRUE(dormant);
  EXPECT_FALSE(dormant->open);
  EXPECT_TRUE(dormant->saved);
  EXPECT_FALSE(dormant->active);
  const auto original = dormant->url;
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"retained");
  ASSERT_TRUE(
      Named(bar.get(), u"Retained Planning · 127.0.0.1 · Pinned · Closed"));
  bar->SelectNextForTesting();
  bar->SubmitForTesting();
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));
  auto* tabs = browser()->GetTabStripModel();
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  EXPECT_EQ(tabs->count(), 2);
  EXPECT_EQ(TabIdentity::ExistingId(tabs->GetActiveWebContents()), id);
  EXPECT_EQ(tabs->GetActiveWebContents()->GetLastCommittedURL().spec(),
            original);
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       AccessibleSelectionTracksActionsAndFilteredPages) {
  MakeDormantPin(browser());
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  auto* query = Named(bar.get(), u"Search or enter a URL");
  ASSERT_TRUE(query);
  const auto active_id = [&] {
    ui::AXNodeData data;
    query->GetViewAccessibility().GetAccessibleNodeData(&data);
    return data.GetIntAttribute(ax::mojom::IntAttribute::kActivedescendantId);
  };
  auto* action = Named(bar.get(), u"New tab");
  ASSERT_TRUE(action);
  EXPECT_EQ(active_id(), action->GetViewAccessibility().GetUniqueId());

  bar->SetQueryForTesting(u"retained");
  auto* search = Named(bar.get(), u"Search or open retained");
  ASSERT_TRUE(search);
  EXPECT_EQ(active_id(), search->GetViewAccessibility().GetUniqueId());
  // Return still means URL/search while its visible row is selected.
  auto* result =
      Named(bar.get(), u"Retained Planning · 127.0.0.1 · Pinned · Closed");
  ASSERT_TRUE(result);
  bar->SelectNextForTesting();
  EXPECT_EQ(active_id(), result->GetViewAccessibility().GetUniqueId());
  bar->SelectNextForTesting();
  EXPECT_EQ(active_id(), search->GetViewAccessibility().GetUniqueId());
  // Wrap back to the visible URL/search choice.
  bar->SelectNextForTesting();
  EXPECT_NE(active_id(), 0);

  bar->SetQueryForTesting(u"no matching page or action");
  search = Named(bar.get(), u"Search or open no matching page or action");
  ASSERT_TRUE(search);
  EXPECT_EQ(active_id(), search->GetViewAccessibility().GetUniqueId());
  // Removed results must not remain referenced.
  bar->SetQueryForTesting(u">new folder");
  action = Named(bar.get(), u"New folder");
  ASSERT_TRUE(action);
  EXPECT_EQ(active_id(), action->GetViewAccessibility().GetUniqueId());
  bar->GetWidget()->Close();
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, RemovedPinNeverUsesCachedURL) {
  const auto id = MakeDormantPin(browser());
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"retained");
  bar->SelectNextForTesting();
  OrganizationModel model;
  const auto space = SpaceIdentity::GetId(browser());
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(), space,
                               &model, nullptr));
  ASSERT_TRUE(model.ForgetTab(id, nullptr));
  ASSERT_TRUE(WriteOrganization(browser()->GetProfile()->GetPrefs(), space,
                                model, nullptr));
  bar->SubmitForTesting();
  ASSERT_TRUE(bar);
  EXPECT_EQ(browser()->GetTabStripModel()->count(), 1);
  EXPECT_FALSE(
      Named(bar.get(), u"Retained Planning · 127.0.0.1 · Pinned · Closed"));
  bar->GetWidget()->Close();
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       NaturalActionRequiresExactNameOrSelection) {
  std::optional<CommandBarAction> selected;
  auto show = [&] {
    return CommandBar::Show(
        browser(),
        base::BindRepeating([](std::optional<CommandBarAction>* result,
                               CommandBarAction action) { *result = action; },
                            &selected));
  };
  auto bar = show();
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"new folder");
  ASSERT_TRUE(Named(bar.get(), u"New folder"));
  bar->SubmitForTesting();
  EXPECT_EQ(selected, CommandBarAction::kNewFolder);
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));
  selected.reset();
  bar = show();
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"create folder");
  ASSERT_TRUE(Named(bar.get(), u"New folder"));
  bar->SelectNextForTesting();
  bar->SubmitForTesting();
  EXPECT_EQ(selected, CommandBarAction::kNewFolder);
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));
  selected.reset();
  bar = show();
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u">import from chrome or arc");
  ASSERT_TRUE(Named(bar.get(), u"Import from Chrome or Arc"));
  bar->SubmitForTesting();
  EXPECT_EQ(selected, CommandBarAction::kImportBrowser);
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));
  selected.reset();
  bar = show();
  ASSERT_TRUE(bar);
  const int before_partial = browser()->GetTabStripModel()->count();
  bar->SetQueryForTesting(u"new");
  ASSERT_TRUE(Named(bar.get(), u"New folder"));
  bar->SubmitForTesting();
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));
  EXPECT_FALSE(selected);
  EXPECT_EQ(browser()->GetTabStripModel()->count(), before_partial + 1);
  selected.reset();
  bar = show();
  ASSERT_TRUE(bar);
  const int count = browser()->GetTabStripModel()->count();
  bar->SetQueryForTesting(u"chrome://version");
  bar->SubmitForTesting();
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));
  EXPECT_FALSE(selected);
  EXPECT_EQ(browser()->GetTabStripModel()->count(), count + 1);
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, SavedActionsFollowCurrentIntent) {
  auto* tabs = browser()->GetTabStripModel();
  auto* contents = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      contents, embedded_test_server()->GetURL("/title2.html")));
  EXPECT_TRUE(CanRunCommandBarAction(browser(), CommandBarAction::kPinTab));
  EXPECT_FALSE(CanRunCommandBarAction(browser(), CommandBarAction::kUnpinTab));
  ASSERT_TRUE(BrowserView::GetBrowserViewForBrowser(browser())
                  ->GetFocusManager()
                  ->ProcessAccelerator(ui::Accelerator(
                      ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(CanRunCommandBarAction(browser(), CommandBarAction::kPinTab));
  EXPECT_TRUE(CanRunCommandBarAction(browser(), CommandBarAction::kUnpinTab));
  EXPECT_FALSE(CanRunCommandBarAction(browser(), CommandBarAction::kResetPin));
  ASSERT_TRUE(content::NavigateToURL(
      contents, embedded_test_server()->GetURL("/title3.html")));
  EXPECT_TRUE(CanRunCommandBarAction(browser(), CommandBarAction::kResetPin));
  EXPECT_TRUE(CanRunCommandBarAction(browser(), CommandBarAction::kReplacePin));
  auto* private_browser = CreateIncognitoBrowser();
  EXPECT_TRUE(AvailableCommandBarActions(private_browser).empty());
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, StaleActionIsRevalidated) {
  std::optional<CommandBarAction> selected;
  auto bar = CommandBar::Show(
      browser(),
      base::BindRepeating([](std::optional<CommandBarAction>* result,
                             CommandBarAction action) { *result = action; },
                          &selected));
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u">pin current tab");
  ASSERT_TRUE(Named(bar.get(), u"Pin current tab"));
  browser()->GetTabStripModel()->SetTabPinned(0, true);
  bar->SubmitForTesting();
  ASSERT_TRUE(bar);
  EXPECT_FALSE(selected);
  EXPECT_FALSE(Named(bar.get(), u"Pin current tab"));
  bar->GetWidget()->Close();
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       DormantPinsKeepOrganizationOrderDespiteClosedMRU) {
  const auto first = MakeDormantPin(browser());
  const auto second = MakeDormantPin(browser());
  ASSERT_NE(first, second);
  auto bar = CommandBar::Show(browser(), {}, {second, first});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"retained");
  bar->SelectNextForTesting();
  bar->SubmitForTesting();
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));
  EXPECT_EQ(TabIdentity::ExistingId(
                browser()->GetTabStripModel()->GetActiveWebContents()),
            first);
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       URLSubmissionRespectsAnAcquiredLayoutHold) {
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"chrome://version");
  const int count = browser()->GetTabStripModel()->count();
  {
    auto hold = WorkspaceController::Get().PreventSwitchingDuringDrag();
    bar->SubmitForTesting();
    EXPECT_EQ(browser()->GetTabStripModel()->count(), count);
    EXPECT_TRUE(bar);
  }
  if (bar)
    bar->GetWidget()->Close();
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, DoesNotCreatePrivatePalette) {
  auto* private_browser = CreateIncognitoBrowser();
  auto bar = CommandBar::Show(private_browser, {});
  EXPECT_FALSE(bar);
  if (bar)
    bar->GetWidget()->Close();
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       ReplaceOnlyAppearsForRetainableCurrentPages) {
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      contents, embedded_test_server()->GetURL("/title2.html")));
  ASSERT_TRUE(BrowserView::GetBrowserViewForBrowser(browser())
                  ->GetFocusManager()
                  ->ProcessAccelerator(ui::Accelerator(
                      ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(content::NavigateToURL(
      contents, GURL("data:text/html,<title>Draft</title>Draft")));
  EXPECT_FALSE(
      CanRunCommandBarAction(browser(), CommandBarAction::kReplacePin));
  EXPECT_TRUE(CanRunCommandBarAction(browser(), CommandBarAction::kResetPin));
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u">replace");
  EXPECT_FALSE(Named(bar.get(), u"Replace pinned URL with current page"));
  bar->GetWidget()->Close();
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       DormantPinDoesNotCrossSharedProfileSpaces) {
  const auto original = SpaceIdentity::GetId(browser());
  WorkspaceController::Get().Create(browser(), "Research", false);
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
  MakeDormantPin(research);
  WorkspaceController::Get().Select(original);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return browser()->GetWindow()->IsVisible(); }));
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"retained");
  EXPECT_FALSE(
      Named(bar.get(), u"Retained Planning · 127.0.0.1 · Pinned · Closed"));
  bar->GetWidget()->Close();
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       DormantPagesRespectSnapshotLimitWithoutPartialOutput) {
  OrganizationModel model;
  for (int i = 0; i < 512; ++i) {
    const auto id = base::Uuid::GenerateRandomV4().AsLowercaseString();
    ASSERT_TRUE(model.AdoptTab(id, nullptr));
    ASSERT_TRUE(model.SetSaved(id, true, nullptr));
    ASSERT_TRUE(
        model.SetSavedPage(id, "https://example.org/", "Saved", nullptr));
  }
  ASSERT_TRUE(WriteOrganization(browser()->GetProfile()->GetPrefs(),
                                SpaceIdentity::GetId(browser()), model,
                                nullptr));
  BrowserSpaceSnapshot snapshot;
  snapshot.space_name = "unchanged";
  EXPECT_FALSE(CaptureBrowserSpaceSnapshot(browser(), &snapshot, nullptr));
  EXPECT_EQ(snapshot.space_name, "unchanged");
  EXPECT_TRUE(snapshot.tabs.empty());
}
}  // namespace
}  // namespace personal
