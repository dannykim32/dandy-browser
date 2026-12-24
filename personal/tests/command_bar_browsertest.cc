// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include <algorithm>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "personal/browser_snapshot.h"
#include "personal/command_bar.h"
#include "personal/command_bar_navigation.h"
#include "personal/identity.h"
#include "personal/model_frame_snapshot.h"
#include "personal/organization_prefs.h"
#include "personal/organization_row.h"
#include "personal/shell_style.h"
#include "personal/sidebar.h"
#include "personal/workspace.h"
#include "ui/accessibility/ax_action_data.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/base_window.h"
#include "ui/base/models/menu_model.h"
#include "ui/gfx/render_text.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_test_api.h"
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

ui::MenuModel* Submenu(ui::MenuModel* parent, std::u16string_view name) {
  if (parent) {
    for (size_t i = 0; i < parent->GetItemCount(); ++i)
      if (parent->GetLabelAt(i) == name)
        return parent->GetSubmenuModelAt(i);
  }
  return nullptr;
}

bool ChooseItem(ui::MenuModel* menu, std::u16string_view name) {
  if (!menu)
    return false;
  for (size_t i = 0; i < menu->GetItemCount(); ++i) {
    if (menu->GetLabelAt(i) == name && menu->IsEnabledAt(i)) {
      menu->ActivatedAt(i);
      return true;
    }
  }
  return false;
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       ReuseExactTabAndDuplicateExplicitly) {
  const auto url = embedded_test_server()->GetURL("/title1.html?a=1#draft");
  const auto query = base::UTF8ToUTF16(url.spec());
  auto* tabs = browser()->GetTabStripModel();
  auto* draft = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(draft, url));
  ASSERT_TRUE(content::ExecJs(draft, "window.unsent = 'pending'"));
  const auto id = TabIdentity::GetId(draft);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_EQ(2, tabs->count());
  ASSERT_TRUE(OpenCommandBarQuery(browser(), query));
  EXPECT_EQ(2, tabs->count());
  ASSERT_EQ(draft, tabs->GetActiveWebContents());
  EXPECT_EQ("pending", content::EvalJs(draft, "window.unsent"));
  ASSERT_TRUE(OpenCommandBarQuery(browser(), query));
  EXPECT_EQ(2, tabs->count());
  EXPECT_FALSE(ActivateMatchingWebTab(
      browser(), embedded_test_server()->GetURL("/title1.html?a=1#other")));
  EXPECT_FALSE(ActivateMatchingWebTab(
      browser(), embedded_test_server()->GetURL("/title1.html?a=2#draft")));
  SetModelTaskTab(draft, true);
  EXPECT_FALSE(ActivateMatchingWebTab(browser(), url));
  SetModelTaskTab(draft, false);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(
      ChooseItem(SidebarMenuForTesting(browser(), id), u"Duplicate tab"));
  ASSERT_EQ(3, tabs->count());
  auto* copy = tabs->GetActiveWebContents();
  ASSERT_NE(draft, copy);
  ASSERT_TRUE(content::WaitForLoadStop(copy));
  EXPECT_EQ(url, copy->GetLastCommittedURL());
  EXPECT_NE(id, TabIdentity::GetId(copy));
  ASSERT_TRUE(OpenCommandBarQuery(browser(), query));
  EXPECT_EQ(copy, tabs->GetActiveWebContents());
  EXPECT_EQ(3, tabs->count());
  EXPECT_EQ("pending", content::EvalJs(draft, "window.unsent"));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, ReuseUserNewTabLinksOnly) {
  auto* tabs = browser()->GetTabStripModel();
  const auto url = embedded_test_server()->GetURL("/title1.html");
  auto* target = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(target, url));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto* origin = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      origin, embedded_test_server()->GetURL("/title2.html")));
  content::OpenURLParams link(url, content::Referrer(),
                              WindowOpenDisposition::kNewForegroundTab,
                              ui::PAGE_TRANSITION_LINK, false);
  link.user_gesture = false;
  EXPECT_FALSE(ReuseUserLink(browser(), origin, link));
  link.user_gesture = true;
  link.has_rel_opener = true;
  EXPECT_FALSE(ReuseUserLink(browser(), origin, link));
  link.has_rel_opener = false;
  link.disposition = WindowOpenDisposition::kCurrentTab;
  EXPECT_FALSE(ReuseUserLink(browser(), origin, link));
  link.disposition = WindowOpenDisposition::kNewBackgroundTab;
  EXPECT_FALSE(ReuseUserLink(browser(), target, link));
  ASSERT_EQ(origin, tabs->GetActiveWebContents());
  EXPECT_EQ(nullptr, origin->OpenURL(link, {}));
  EXPECT_EQ(target, tabs->GetActiveWebContents());
  EXPECT_EQ(2, tabs->count());
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, RowMenuExcludesIsolatedSpaces) {
  auto& controller = WorkspaceController::Get();
  const auto source = SpaceIdentity::GetId(browser());
  auto* draft = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      draft, embedded_test_server()->GetURL("/title1.html")));
  controller.Create(browser(), "Private Work", true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return controller.presented_browser() &&
           controller.presented_browser()->GetProfile() !=
               browser()->GetProfile();
  }));
  controller.Select(source);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return browser()->GetWindow()->IsVisible(); }));
  auto* move = Submenu(
      SidebarMenuForTesting(browser(), TabIdentity::GetId(draft)), u"Move to");
  ASSERT_TRUE(move);
  EXPECT_FALSE(Submenu(move, u"Private Work"));
  EXPECT_EQ(1u, move->GetItemCount());
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       RowMenuKeepsBothDraftsOnConflict) {
  const auto url = embedded_test_server()->GetURL("/title1.html");
  auto& controller = WorkspaceController::Get();
  const auto source = SpaceIdentity::GetId(browser());
  auto* draft = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(draft, url));
  ASSERT_TRUE(content::ExecJs(draft, "window.unsent='left'"));
  controller.Create(browser(), "Research", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return controller.presented_browser() &&
           controller.presented_browser() != browser();
  }));
  auto* research = controller.presented_browser();
  auto* other = research->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(other, url));
  ASSERT_TRUE(content::ExecJs(other, "window.unsent='right'"));
  controller.Select(source);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return browser()->GetWindow()->IsVisible() &&
           !research->GetWindow()->IsVisible();
  }));
  auto* move = Submenu(
      SidebarMenuForTesting(browser(), TabIdentity::GetId(draft)), u"Move to");
  ASSERT_TRUE(ChooseItem(Submenu(move, u"Research"), u"Temporary"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !browser()->GetWindow()->IsVisible() &&
           research->GetWindow()->IsVisible();
  }));
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(1, browser()->GetTabStripModel()->count());
  ASSERT_EQ(1, research->GetTabStripModel()->count());
  EXPECT_EQ("left", content::EvalJs(draft, "window.unsent"));
  EXPECT_EQ("right", content::EvalJs(other, "window.unsent"));
  controller.Select(source);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return browser()->GetWindow()->IsVisible(); }));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       RowMenuTransfersDraftToNestedFolder) {
  auto* tabs = browser()->GetTabStripModel();
  auto* draft = tabs->GetActiveWebContents();
  const auto url = embedded_test_server()->GetURL("/title1.html?draft");
  ASSERT_TRUE(content::NavigateToURL(draft, url));
  ASSERT_TRUE(content::ExecJs(draft, "window.unsent = 'pending'"));
  auto& controller = WorkspaceController::Get();
  const auto source = SpaceIdentity::GetId(browser());
  const auto id = TabIdentity::GetId(draft);
  controller.Create(browser(), "Research", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return controller.presented_browser() &&
           controller.presented_browser() != browser();
  }));
  auto* research = controller.presented_browser();
  const auto dest = SpaceIdentity::GetId(research);
  ASSERT_EQ(research->GetProfile(), browser()->GetProfile());
  EXPECT_FALSE(ActivateMatchingWebTab(research, url));
  auto* view = BrowserView::GetBrowserViewForBrowser(research);
  auto* add = Named(view, u"New folder in Pinned");
  ASSERT_TRUE(add);
  ui::AXActionData click;
  click.action = ax::mojom::Action::kDoDefault;
  ASSERT_TRUE(add->HandleAccessibleAction(click));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return Named(view, u"Rename New folder"); }));
  auto* field =
      views::AsViewClass<views::Textfield>(Named(view, u"Rename New folder"));
  ASSERT_TRUE(field);
  field->SetText(u"Reports");
  auto* editor = views::AsViewClass<OrganizationRow>(field->parent());
  ASSERT_TRUE(editor);
  editor->HandleKeyEvent(field, ui::KeyEvent(ui::EventType::kKeyPressed,
                                             ui::VKEY_RETURN, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil([&] { return Named(view, u"Reports"); }));
  OrganizationModel tree;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(), dest, &tree,
                               nullptr));
  const auto folders = tree.Children("");
  const auto folder = std::ranges::find_if(folders, [&](const std::string& f) {
    return tree.Find(f)->title == "Reports";
  });
  ASSERT_NE(folder, folders.end());
  ASSERT_TRUE(
      ChooseItem(SidebarMenuForTesting(research, *folder), u"New folder"));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return Named(view, u"Rename New folder"); }));
  field =
      views::AsViewClass<views::Textfield>(Named(view, u"Rename New folder"));
  ASSERT_TRUE(field);
  field->SetText(u"Quarterly");
  editor = views::AsViewClass<OrganizationRow>(field->parent());
  ASSERT_TRUE(editor);
  editor->HandleKeyEvent(field, ui::KeyEvent(ui::EventType::kKeyPressed,
                                             ui::VKEY_RETURN, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil([&] { return Named(view, u"Quarterly"); }));
  auto* self =
      Submenu(Submenu(SidebarMenuForTesting(research, *folder), u"Move to"),
              u"Research");
  ASSERT_TRUE(self);
  EXPECT_FALSE(Submenu(self, u"Reports"));
  controller.Select(source);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return browser()->GetWindow()->IsVisible() &&
           !research->GetWindow()->IsVisible();
  }));
  auto* row = SidebarMenuForTesting(browser(), id);
  ASSERT_TRUE(row);
  auto* move = Submenu(row, u"Move to");
  ASSERT_TRUE(move);
  EXPECT_FALSE(ChooseItem(row, u"Move up"));
  auto* target = Submenu(move, u"Research");
  ASSERT_TRUE(target);
  ASSERT_TRUE(ChooseItem(Submenu(target, u"Reports"), u"Quarterly"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return research->GetTabStripModel()->GetActiveWebContents() == draft;
  }));
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(1, tabs->count());
  EXPECT_EQ("pending", content::EvalJs(draft, "window.unsent"));
  EXPECT_EQ(id, TabIdentity::GetId(draft));
  auto* prefs = browser()->GetProfile()->GetPrefs();
  OrganizationModel from, to;
  ASSERT_TRUE(ReadOrganization(prefs, source, &from, nullptr));
  ASSERT_TRUE(ReadOrganization(prefs, dest, &to, nullptr));
  EXPECT_FALSE(from.Find(id));
  const Node* moved = to.Find(id);
  ASSERT_TRUE(moved);
  EXPECT_TRUE(moved->saved);
  EXPECT_EQ(url.spec(), moved->saved_url);
  ASSERT_TRUE(to.Find(moved->parent));
  EXPECT_EQ("Quarterly", to.Find(moved->parent)->title);
  EXPECT_EQ(*folder, to.Find(moved->parent)->parent);
  controller.Select(source);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return browser()->GetWindow()->IsVisible(); }));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, RecentTabsAndExplicitDuplicate) {
  auto* tabs = browser()->GetTabStripModel();
  auto* first = tabs->GetActiveWebContents();
  const auto url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(content::NavigateToURL(first, url));
  ASSERT_TRUE(content::ExecJs(first, "document.title='Quarterly planning'"));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto* second = tabs->GetActiveWebContents();
  ASSERT_NE(first, second);
  ASSERT_TRUE(content::NavigateToURL(
      second, embedded_test_server()->GetURL("/title2.html")));
  const int count = tabs->count();
  auto bar = CommandBar::Show(browser(), {}, {TabIdentity::GetId(first)});
  ASSERT_TRUE(bar);
  EXPECT_TRUE(Named(bar.get(), u"Recent tabs"));
  EXPECT_TRUE(CanRunCommandBarAction(browser(), CommandBarAction::kMoveTab));
  bar->SelectNextForTesting();
  bar->SubmitForTesting();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return tabs->GetActiveWebContents() == first && !bar; }));
  EXPECT_EQ(tabs->count(), count);

  chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return FindField(u"Search or enter a URL"); }));
  auto* field = FindField(u"Search or enter a URL");
  field->InsertOrReplaceText(u">duplicate");
  static_cast<views::View*>(field)->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tabs->count() == count + 1 &&
           tabs->GetActiveWebContents() != first &&
           tabs->GetActiveWebContents()->GetLastCommittedURL() == url;
  }));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, SharedPaletteRespectsDestination) {
  auto* tabs = browser()->GetTabStripModel();
  auto* original = tabs->GetActiveWebContents();
  const int count = tabs->count();
  const auto url = embedded_test_server()->GetURL("/title1.html?x=1#here");
  ASSERT_TRUE(content::NavigateToURL(original, url));
  int width = 0;
  for (bool edit : {true, false}) {
    chrome::ExecuteCommand(browser(), edit ? IDC_FOCUS_LOCATION : IDC_NEW_TAB);
    const auto* name = edit ? u"Edit address" : u"Search or enter a URL";
    ASSERT_TRUE(base::test::RunUntil([&] { return FindField(name); }));
    auto* field = FindField(name);
    auto* palette = field->GetWidget()->GetContentsView();
    EXPECT_FALSE(Named(palette, u"New tab"));
    EXPECT_FALSE(Named(palette, u"New folder"));
    EXPECT_EQ(!!Named(palette, u"Show commands"), !edit);
    EXPECT_FALSE(Named(palette, u"Pin current tab"));
    EXPECT_EQ(tabs->count(), count);
    if (edit) {
      width = palette->width();
      EXPECT_GT(width, 0);
      EXPECT_EQ(field->GetHorizontalAlignment(), gfx::ALIGN_CENTER);
      EXPECT_EQ(field->bounds().CenterPoint().x(), field->parent()->width() / 2);
      EXPECT_EQ(field->GetSelectedText(), base::UTF8ToUTF16(url.spec()));
      field->GetWidget()->Close();
      ASSERT_TRUE(base::test::RunUntil([&] { return !FindField(name); }));
    } else {
      EXPECT_EQ(palette->width(), width);
      EXPECT_TRUE(field->GetText().empty());
      const auto next = embedded_test_server()->GetURL("/title2.html");
      field->InsertOrReplaceText(base::UTF8ToUTF16(next.spec()));
      static_cast<views::View*>(field)->OnKeyPressed(
          ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE));
      ASSERT_TRUE(base::test::RunUntil([&] {
        return tabs->GetActiveWebContents()->GetLastCommittedURL() == next;
      }));
      EXPECT_EQ(tabs->count(), count + 1);
      EXPECT_EQ(original->GetLastCommittedURL(), url);
    }
  }
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, EditAddressPreservesFullUrlAndTab) {
  auto* tabs = browser()->GetTabStripModel();
  auto* original = tabs->GetActiveWebContents();
  const int count = tabs->count();
  const auto url = embedded_test_server()->GetURL(
      "/title1.html?escaped=a%2Fb&item=" + std::string(159, 'a') + "#details");
  ASSERT_TRUE(content::NavigateToURL(original, url));
  chrome::ExecuteCommand(browser(), IDC_FOCUS_LOCATION);
  ASSERT_TRUE(base::test::RunUntil([&] { return FindField(u"Edit address"); }));
  auto* field = FindField(u"Edit address");
  ASSERT_TRUE(field);
  EXPECT_EQ(field->GetSelectedText(), base::UTF8ToUTF16(url.spec()));
  auto* text = views::TextfieldTestApi(field).GetRenderText();
  EXPECT_FALSE(text->multiline());
  EXPECT_GT(text->GetStringSize().width(), field->width());
  // The initial selection must expose the origin even when the URL overflows.
  EXPECT_EQ(field->GetCursorPosition(), 0u);
  EXPECT_NEAR(text->GetUpdatedCursorBounds().x(), text->display_rect().x(), 1);
  const int height = field->height();
  static_cast<views::View*>(field)->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RIGHT, ui::EF_NONE));
  EXPECT_EQ(field->GetCursorPosition(), field->GetText().size());
  EXPECT_NEAR(text->GetUpdatedCursorBounds().right(),
              text->display_rect().right(), 1);
  field->SelectAll(/*reversed=*/true);
  auto destination = embedded_test_server()->GetURL("/title2.html?x=3#updated");
  field->InsertOrReplaceText(base::UTF8ToUTF16(destination.spec()));
  EXPECT_EQ(field->height(), height);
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
  EXPECT_EQ(active_id(), 0);
  bar->SetQueryForTesting(u">");
  auto* action = Named(bar.get(), u"Add Split View");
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

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, OnlyExplicitCommandsRunActions) {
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
  EXPECT_FALSE(Named(bar.get(), u"New folder"));
  EXPECT_TRUE(Named(bar.get(), u"Search or open new folder"));
  bar->SetQueryForTesting(u">new folder");
  ASSERT_TRUE(Named(bar.get(), u"New folder"));
  bar->SubmitForTesting();
  EXPECT_EQ(selected, CommandBarAction::kNewFolder);
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));
  selected.reset();
  bar = show();
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u">create folder");
  ASSERT_TRUE(Named(bar.get(), u"New folder"));
  bar->SubmitForTesting();
  EXPECT_EQ(selected, CommandBarAction::kNewFolder);
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));
  selected.reset();
  bar = show();
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u">import from chrome or arc");
  EXPECT_FALSE(Named(bar.get(), u"Import from Chrome or Arc"));
  EXPECT_TRUE(Named(bar.get(), u"No matching commands"));
  bar->SubmitForTesting();
  ASSERT_TRUE(bar);
  EXPECT_FALSE(selected);
  const int before_partial = browser()->GetTabStripModel()->count();
  bar->SetQueryForTesting(u"new folder");
  EXPECT_FALSE(Named(bar.get(), u"New folder"));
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

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       SpaceMenuKeepsAdvancedConnection) {
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      contents, embedded_test_server()->GetURL("/title1.html")));
  auto* access = Submenu(SpaceOptionsForTesting(browser()), u"Model access");
  ASSERT_TRUE(ChooseItem(access, u"One-time connection…"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return FindField(u"Local connection path"); }));
  EXPECT_EQ(browser()->GetTabStripModel()->GetActiveWebContents(), contents);
  FindField(u"Local connection path")->GetWidget()->CloseNow();

  access = Submenu(SpaceOptionsForTesting(browser()), u"Model access");
  ASSERT_TRUE(ChooseItem(access, u"Set up Codex or Claude Code…"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return browser()
               ->GetTabStripModel()
               ->GetActiveWebContents()
               ->GetLastCommittedURL() == GURL("chrome://settings/modelAccess");
  }));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, SettingsAndModelShortcuts) {
  auto run = [&](std::u16string query, const GURL& target) {
    chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return FindField(u"Search or enter a URL"); }));
    auto* field = FindField(u"Search or enter a URL");
    field->InsertOrReplaceText(query);
    static_cast<views::View*>(field)->OnKeyPressed(
        ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE));
    ASSERT_TRUE(base::test::RunUntil([&] {
      auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
      return contents && contents->GetLastCommittedURL() == target;
    })) << target;
  };
  ASSERT_NO_FATAL_FAILURE(run(u">settings", GURL("chrome://settings/")));
  ASSERT_NO_FATAL_FAILURE(
      run(u">claude", GURL("chrome://settings/modelAccess")));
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
  auto* private_browser = CreateIncognitoBrowser();
  EXPECT_TRUE(AvailableCommandBarActions(private_browser).empty());
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, SavedStateChangesWhileSearching) {
  auto* active = browser()->GetTabStripModel()->GetActiveWebContents();
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u">pin current tab");
  EXPECT_TRUE(Named(bar.get(), u"Pin current tab"));
  Node pin;
  pin.id = TabIdentity::GetId(active);
  pin.saved = true;
  pin.saved_url = "https://example.org/";
  pin.saved_title = "Report";
  OrganizationModel model;
  ASSERT_TRUE(model.Restore(4, {pin}, nullptr));
  ASSERT_TRUE(WriteOrganization(browser()->GetProfile()->GetPrefs(),
                                SpaceIdentity::GetId(browser()), model));
  bar->SetQueryForTesting(u">unpin current tab");
  EXPECT_TRUE(Named(bar.get(), u"Unpin current tab"));
  bar->GetWidget()->Close();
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

  browser()->GetTabStripModel()->SetTabPinned(0, false);
  bar->SetQueryForTesting(u">pin current tab");
  ASSERT_TRUE(Named(bar.get(), u"Pin current tab"));
  bar->SubmitForTesting();
  EXPECT_EQ(selected, CommandBarAction::kPinTab);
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

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, ReplacementStaysInContextMenu) {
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
                       LargeSpaceKeepsBestMatchesAndBoundsInitialActions) {
  // A prefix match near the end must outrank hundreds of partial matches.
  std::vector<Node> pins;
  for (int i = 0; i < 500; ++i) {
    Node pin;
    pin.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
    pin.saved = true;
    pin.saved_url = "https://example.org/report/" + std::to_string(i);
    pin.saved_title = i == 499 ? "Report summary"
                               : "Weekly report " + std::to_string(i);
    pins.push_back(std::move(pin));
  }
  OrganizationModel model;
  ASSERT_TRUE(model.Restore(4, std::move(pins), nullptr));
  ASSERT_TRUE(WriteOrganization(browser()->GetProfile()->GetPrefs(),
                                SpaceIdentity::GetId(browser()), model));
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  EXPECT_FALSE(Named(bar.get(), u"New tab"));
  EXPECT_FALSE(Named(bar.get(), u"Add Split View"));
  EXPECT_FALSE(Named(bar.get(), u"Quick lookup window"));
  bar->SetQueryForTesting(u">");
  EXPECT_TRUE(Named(bar.get(), u"Add Split View"));
  EXPECT_FALSE(Named(bar.get(), u"Quick lookup window"));
  bar->SetQueryForTesting(u">quick");
  EXPECT_TRUE(Named(bar.get(), u"Quick lookup window"));
  bar->SetQueryForTesting(u">blank");
  EXPECT_TRUE(Named(bar.get(), u"New blank window"));
  // Opt in for local comparisons. Keep timing out of the correctness gate.
  if (base::CommandLine::ForCurrentProcess()->HasSwitch(
          "measure-dandy-command-bar")) {
    ASSERT_TRUE(base::ThreadTicks::IsSupported());
    for (int round = 0; round < 6; ++round) {
      const auto start = base::ThreadTicks::Now();
      for (int repeat = 0; repeat < 3; ++repeat) {
        for (const auto* query : {u"r", u"re", u"rep", u"repo", u"repor",
                                  u"report", u"report ", u"report s",
                                  u"report su", u"report sum"}) {
          bar->SetQueryForTesting(query);
        }
      }
      const auto elapsed = base::ThreadTicks::Now() - start;
      std::cout << "Search CPU per edit us " << elapsed.InMicroseconds() / 30
                << std::endl;
    }
  }

  constexpr std::u16string_view kResult =
      u"Report summary · example.org · Pinned · Closed";
  bar->SetQueryForTesting(u"REPOR");
  auto* top = Named(bar.get(), kResult);
  ASSERT_TRUE(top);
  const auto id = top->GetViewAccessibility().GetUniqueId();
  bar->SetQueryForTesting(u"REPORT");
  top = Named(bar.get(), kResult);
  ASSERT_TRUE(top);
  EXPECT_EQ(id, top->GetViewAccessibility().GetUniqueId());
  EXPECT_TRUE(Named(bar.get(), u"Weekly report 3 · example.org · Pinned · Closed"));
  EXPECT_FALSE(Named(bar.get(), u"Weekly report 4 · example.org · Pinned · Closed"));
  bar->SelectNextForTesting();
  bar->SubmitForTesting();
  ASSERT_EQ(browser()->GetTabStripModel()->count(), 2);
  EXPECT_EQ(browser()->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL(),
            GURL("https://example.org/report/499"));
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
