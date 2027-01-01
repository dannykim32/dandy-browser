// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/command_bar.h"

#include <algorithm>
#include <atomic>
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
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/search_test_utils.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "personal/browser_snapshot.h"
#include "personal/command_bar_navigation.h"
#include "personal/identity.h"
#include "personal/model_frame_snapshot.h"
#include "personal/organization_prefs.h"
#include "personal/organization_row.h"
#include "personal/shell_style.h"
#include "personal/sidebar.h"
#include "personal/tab_finder.h"
#include "personal/tab_shortcut_dispatch.h"
#include "personal/workspace.h"
#include "ui/accessibility/ax_action_data.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/base_window.h"
#include "ui/base/models/menu_model.h"
#include "ui/gfx/render_text.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_test_api.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"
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

  void CheckHiddenEditor(std::u16string query, std::u16string_view name) {
    auto* view = BrowserView::GetBrowserViewForBrowser(browser());
    SetShellCollapsed(view, true);
    view->DeprecatedLayoutImmediately();
    chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return FindField(u"Search or enter a URL"); }));
    auto* field = FindField(u"Search or enter a URL");
    field->InsertOrReplaceText(query);
    static_cast<views::View*>(field)->OnKeyPressed(
        ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE));
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return !FindField(u"Search or enter a URL"); }));
    EXPECT_FALSE(view->GetProperty(kShellCollapsedKey));
    auto* editor = Named(view, name);
    ASSERT_TRUE(editor);
    EXPECT_TRUE(editor->IsDrawn());
    EXPECT_TRUE(editor->HasFocus());
  }

  // Exercise renderer input, since assigning .value in script does not
  // represent a user edit. The fixture has no beforeunload handler.
  void CheckMirrorDraft(bool edit_original, bool join, bool blur = false) {
    auto& ws = WorkspaceController::Get();
    auto* left = browser();
    auto* original = left->GetTabStripModel()->GetActiveWebContents();
    ASSERT_TRUE(content::NavigateToURL(
        original, embedded_test_server()->GetURL("/title1.html")));
    const auto id = TabIdentity::GetId(original);
    ASSERT_TRUE(ws.OpenMirror(left));
    auto* right = ws.MirrorPeer(left);
    ASSERT_TRUE(right);
    ASSERT_TRUE(ws.SelectMirrorTab(right, id));
    auto* copy = right->GetTabStripModel()->GetActiveWebContents();
    ASSERT_TRUE(content::WaitForLoadStop(copy));
    auto* source = edit_original ? left : right;
    auto* other = edit_original ? right : left;
    auto draft = (edit_original ? original : copy)->GetWeakPtr();
    auto sibling = (edit_original ? copy : original)->GetWeakPtr();
    draft->Focus();
    content::SimulateEndOfPaintHoldingOnPrimaryMainFrame(draft.get());
    ASSERT_TRUE(content::ExecJs(draft.get(), R"(
      document.body.innerHTML = '<textarea></textarea>';
      const field = document.querySelector('textarea');
      window.edited = new Promise(resolve => {
        field.oninput = () => resolve(field.value);
      });
      field.focus();
    )"));
    content::SimulateCharTyped(draft.get(), 'x');
    ASSERT_EQ("x", content::EvalJs(draft.get(), "window.edited"));
    if (blur) {
      ASSERT_TRUE(content::ExecJs(
          draft.get(), "document.querySelector('textarea').blur()"));
      ASSERT_TRUE(base::test::RunUntil(
          [&] { return !draft->IsFocusedElementEditable(); }));
    }
    ASSERT_FALSE(draft->NeedToFireBeforeUnload());
    if (join) {
      auto closing = source->GetWeakPtr();
      ASSERT_TRUE(ws.HandleMirrorClose(source));
      ASSERT_TRUE(base::test::RunUntil([&] { return !closing; }));
    } else {
      chrome::NewTab(source, NewTabTypes::kNewTabCommand);
      ASSERT_TRUE(base::test::RunUntil(
          [&] { return !ws.SharesPage(sibling.get()); }));
    }
    ASSERT_TRUE(draft);
    ASSERT_TRUE(sibling);
    EXPECT_EQ(sibling.get(), other->GetTabStripModel()->GetActiveWebContents());
    EXPECT_NE(TabIdentity::GetId(draft.get()), TabIdentity::GetId(sibling.get()));
    EXPECT_EQ("x", content::EvalJs(
                       draft.get(), "document.querySelector('textarea').value"));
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

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, AddressBookmarkOpensInEditedTab) {
  auto* model =
      BookmarkModelFactory::GetForBrowserContext(browser()->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return model->loaded(); }));
  auto* tabs = browser()->GetTabStripModel();
  auto* original = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      original, embedded_test_server()->GetURL("/title1.html")));
  auto url = embedded_test_server()->GetURL("/title2.html?item=a%2Fb#notes");
  model->AddURL(model->other_node(), 0, u"Wildflower catalogue", url);
  auto bar =
      CommandBar::Show(browser(), {}, {}, CommandBar::Mode::kEditAddress);
  ASSERT_TRUE(bar);
  EXPECT_FALSE(bar->HasSuggestionForTesting(url.spec()));
  bar->SetQueryForTesting(u"wildflower");
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bar && bar->HasSuggestionForTesting(url.spec()); }));
  bar->SelectNextForTesting();
  bar->SubmitForTesting();
  EXPECT_EQ(1, tabs->count());
  EXPECT_EQ(original, tabs->GetActiveWebContents());
  EXPECT_EQ(url, original->GetVisibleURL());
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       ProviderCompletionsRespectPrivacyAndScope) {
  std::atomic<int> requests{0};
  net::EmbeddedTestServer provider;
  provider.RegisterRequestHandler(base::BindRepeating(
      [](std::atomic<int>* counter, const net::test_server::HttpRequest& req)
          -> std::unique_ptr<net::test_server::HttpResponse> {
        if (!req.relative_url.starts_with("/suggest?")) {
          return nullptr;
        }
        ++*counter;
        auto response = std::make_unique<net::test_server::BasicHttpResponse>();
        response->set_content_type("application/json");
        response->set_content(R"(["wildflower",["wildflower garden"]])");
        return response;
      },
      base::Unretained(&requests)));
  ASSERT_TRUE(provider.Start());
  auto* profile = browser()->GetProfile();
  auto* service = TemplateURLServiceFactory::GetForProfile(profile);
  search_test_utils::WaitForTemplateURLServiceToLoad(service);
  TemplateURLData data;
  data.SetShortName(u"Local fixture");
  data.SetKeyword(u"localfixture.test");
  data.SetURL(provider.GetURL("/result").spec() + "?q={searchTerms}");
  data.suggestions_url =
      provider.GetURL("/suggest").spec() + "?q={searchTerms}";
  service->SetUserSelectedDefaultSearchProvider(
      service->Add(std::make_unique<TemplateURL>(data)));
  auto* prefs = profile->GetPrefs();
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  prefs->SetBoolean("search.suggest_enabled", false);
  bar->SetQueryForTesting(u"privatequery");
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bar && bar->SuggestionsDoneForTesting(); }));
  EXPECT_EQ(requests.load(), 0);
  prefs->SetBoolean("search.suggest_enabled", true);
  bar->SetQueryForTesting(u">wildflower");
  EXPECT_TRUE(bar->SuggestionsDoneForTesting());
  bar->SetQueryForTesting(u"@tabs secret");
  EXPECT_TRUE(bar->SuggestionsDoneForTesting());
  EXPECT_EQ(requests.load(), 0);
  bar->Refocus(CommandBar::Mode::kNewTab);
  bar->SetQueryForTesting(u"wildflower");
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bar && bar->SuggestionsDoneForTesting(); }));
  EXPECT_EQ(requests.load(), 1);
  auto url = provider.GetURL("/result?q=wildflower+garden");
  ASSERT_TRUE(bar->HasSuggestionForTesting(url.spec()));
  auto* tabs = browser()->GetTabStripModel();
  auto count = tabs->count();
  bar->SelectNextForTesting();
  bar->SubmitForTesting();
  ASSERT_EQ(tabs->count(), count + 1);
  EXPECT_EQ(tabs->GetActiveWebContents()->GetVisibleURL(), url);
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       AddressHistoryAndLocalSearchAreSeparate) {
  auto url = embedded_test_server()->GetURL("/title1.html");
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(contents, url));
  ASSERT_TRUE(content::NavigateToURL(
      contents, embedded_test_server()->GetURL("/title2.html")));
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  auto text = base::UTF8ToUTF16(embedded_test_server()->GetURL("/titl").spec());
  bar->SetQueryForTesting(text);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return bar && bar->HasSuggestionForTesting(url.spec()); }));
  bar->SetQueryForTesting(u"@tabs " + text);
  EXPECT_FALSE(bar->HasSuggestionForTesting(url.spec()));
  bar->SetQueryForTesting(u">" + text);
  EXPECT_FALSE(bar->HasSuggestionForTesting(url.spec()));
  bar->SetQueryForTesting(u"");
  EXPECT_FALSE(bar->HasSuggestionForTesting(url.spec()));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       MirrorFinderOrderAndConflictingCloses) {
  auto& ws = WorkspaceController::Get();
  auto* left = browser();
  auto* tabs = left->GetTabStripModel();
  auto* first = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      first, embedded_test_server()->GetURL("/title1.html")));
  ASSERT_TRUE(
      content::ExecJs(first, "document.title='Mercury'; window.unsent='kept'"));
  const auto first_id = TabIdentity::GetId(first);
  chrome::NewTab(left, NewTabTypes::kNewTabCommand);
  auto* second = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      second, embedded_test_server()->GetURL("/title2.html")));
  ASSERT_TRUE(content::ExecJs(second, "document.title='Venus'"));
  const auto second_id = TabIdentity::GetId(second);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(ws.OpenMirror(left, first_id));
  auto* right = ws.MirrorPeer(left);
  ASSERT_TRUE(right);
  chrome::NewTab(right, NewTabTypes::kNewTabCommand);
  auto* third = right->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      third, embedded_test_server()->GetURL("/title3.html")));
  ASSERT_TRUE(content::ExecJs(third, "document.title='Saturn'"));
  base::RunLoop().RunUntilIdle();
  auto* order =
      Submenu(Submenu(SidebarMenuForTesting(right, second_id), u"Move to"),
              base::UTF8ToUTF16(ws.SpaceForBrowser(right).DisplayName()));
  ASSERT_TRUE(ChooseItem(order, u"Move up"));
  base::RunLoop().RunUntilIdle();
  for (auto* owner : {left, right}) {
    auto* root = BrowserView::GetBrowserViewForBrowser(owner);
    auto* mercury = SidebarRowForTesting(owner, first_id);
    auto* venus = SidebarRowForTesting(owner, second_id);
    ASSERT_TRUE(mercury);
    ASSERT_TRUE(venus);
    auto* rows = venus->parent();
    ASSERT_EQ(rows, mercury->parent());
    EXPECT_LT(rows->GetIndexOf(venus).value(),
              rows->GetIndexOf(mercury).value());
    root->GetWidget()->LayoutRootViewIfNecessary();
    EXPECT_LT(venus->GetBoundsInScreen().y(), mercury->GetBoundsInScreen().y());
  }
  left->GetWindow()->Show();
  auto bar = CommandBar::Show(left, {}, {}, CommandBar::Mode::kFindTabs);
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"Mercury");
  bar->SubmitForTesting();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return tabs->GetActiveWebContents() == first; }));
  EXPECT_EQ(third, right->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ("kept", content::EvalJs(first, "window.unsent"));
  EXPECT_TRUE(ActivateMatchingWebTab(right, second->GetLastCommittedURL()));
  EXPECT_EQ(second, right->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(3, tabs->count() + right->GetTabStripModel()->count());
  auto peer = right->GetWeakPtr();
  ASSERT_TRUE(ws.HandleMirrorClose(right));
  ASSERT_TRUE(ws.HandleMirrorClose(left));
  ASSERT_TRUE(base::test::RunUntil([&] { return !peer; }));
  EXPECT_EQ(left, ws.presented_browser());
  EXPECT_EQ(3, tabs->count());
  EXPECT_EQ(first, tabs->GetActiveWebContents());
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, MirrorGuardsAssistantAndSwitch) {
  auto& ws = WorkspaceController::Get();
  auto* owner = browser();
  const auto id = SpaceIdentity::GetId(owner);
  auto* tabs = owner->GetTabStripModel();
  auto* task = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      task, embedded_test_server()->GetURL("/title1.html")));
  SetModelTaskTab(task, true);
  chrome::NewTab(owner, NewTabTypes::kNewTabCommand);
  EXPECT_FALSE(ws.OpenMirror(owner, TabIdentity::GetId(task)));
  ASSERT_TRUE(ws.OpenMirror(owner));
  auto* peer = ws.MirrorPeer(owner);
  ASSERT_TRUE(peer);
  EXPECT_EQ(2, tabs->count());
  EXPECT_FALSE(ws.ReturnToOneWindow(peer));
  EXPECT_EQ(peer, ws.MirrorPeer(owner));
  EXPECT_EQ(0, tabs->GetIndexOfWebContents(task));
  SetModelTaskTab(task, false);
  auto* survivor = peer->GetTabStripModel();
  auto weak = owner->GetWeakPtr();
  ws.Create(peer, "Design", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !weak && ws.presented_browser() && ws.presented_browser() != peer;
  }));
  EXPECT_EQ(2u, ws.Spaces().size());
  EXPECT_FALSE(ws.other_window());
  ws.Select(id);
  ASSERT_EQ(peer, ws.presented_browser());
  EXPECT_EQ(3, survivor->count());
  EXPECT_GE(survivor->GetIndexOfWebContents(task), 0);
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, MirrorBothWindowsKeepDrafts) {
  auto& ws = WorkspaceController::Get();
  auto* left = browser();
  auto* tabs = left->GetTabStripModel();
  const auto space = SpaceIdentity::GetId(left);
  const auto count = ws.Spaces().size();
  auto* a = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      a, embedded_test_server()->GetURL("/title1.html")));
  ASSERT_TRUE(
      content::ExecJs(a, "document.title='First draft';window.unsent='A'"));
  const auto id = TabIdentity::GetId(a);
  chrome::NewTab(left, NewTabTypes::kNewTabCommand);
  auto* b = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      b, embedded_test_server()->GetURL("/title2.html")));
  ASSERT_TRUE(
      content::ExecJs(b, "document.title='Second draft';window.unsent='B'"));
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(
      ChooseItem(SidebarMenuForTesting(left, id), u"Open in second window"));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return ws.MirrorPeer(left) != nullptr; }));
  auto* right = ws.MirrorPeer(left);
  auto* other = right->GetTabStripModel();
  EXPECT_EQ(left, ws.MirrorPeer(right));
  EXPECT_EQ(space, SpaceIdentity::GetId(right));
  EXPECT_EQ(left->GetProfile(), right->GetProfile());
  EXPECT_EQ(count, ws.Spaces().size());
  EXPECT_EQ(a, other->GetActiveWebContents());
  EXPECT_EQ(b, tabs->GetActiveWebContents());
  EXPECT_FALSE(ws.OpenMirror(right));
  const auto second_id = TabIdentity::GetId(b);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return SidebarRowForTesting(left, id) &&
           SidebarRowForTesting(right, second_id);
  }));
  chrome::NewTab(right, NewTabTypes::kNewTabCommand);
  auto* c = other->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      c, embedded_test_server()->GetURL("/title3.html")));
  ASSERT_TRUE(content::ExecJs(c, "document.title='Third draft'"));
  const auto third = TabIdentity::GetId(c);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return SidebarRowForTesting(left, third); }));
  ASSERT_TRUE(ChooseItem(SidebarMenuForTesting(left, third), u"Pin tab"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    OrganizationModel model;
    return ReadOrganization(left->GetProfile()->GetPrefs(), space, &model,
                            nullptr) &&
           model.Find(third) && model.Find(third)->saved &&
           !model.Find(third)->saved_url.empty();
  }));
  ASSERT_TRUE(
      ChooseItem(SidebarMenuForTesting(left, third), u"Add to Favorites"));
  EXPECT_TRUE(other->IsTabPinned(other->GetIndexOfWebContents(c)));
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(
      ChooseItem(SidebarMenuForTesting(left, third), u"Remove from Favorites"));
  EXPECT_FALSE(other->IsTabPinned(other->GetIndexOfWebContents(c)));
  ASSERT_TRUE(ws.SelectMirrorTab(left, id));
  EXPECT_EQ(c, other->GetActiveWebContents());
  EXPECT_EQ(a, tabs->GetActiveWebContents());
  EXPECT_EQ("A", content::EvalJs(a, "window.unsent"));
  EXPECT_EQ("B", content::EvalJs(b, "window.unsent"));
  EXPECT_EQ(3, tabs->count() + other->count());
  left->GetWindow()->Show();
  ASSERT_TRUE(ws.SelectMirrorTab(left, third));
  EXPECT_EQ(left, ws.presented_browser());
  auto* second_view = tabs->GetActiveWebContents();
  ASSERT_NE(c, second_view);
  EXPECT_EQ(c, other->GetActiveWebContents());
  EXPECT_EQ(third, TabIdentity::GetId(second_view));
  EXPECT_EQ(4, tabs->count() + other->count());
  tabs->ActivateTabAt(tabs->GetIndexOfWebContents(a));
  ASSERT_TRUE(base::test::RunUntil([&] { return tabs->count() == 2; }));
  EXPECT_EQ(a, tabs->GetActiveWebContents());
  EXPECT_EQ(c, other->GetActiveWebContents());
  EXPECT_TRUE(left->GetWindow()->IsVisible());
  ASSERT_TRUE(ChooseItem(SidebarMenuForTesting(right, TabIdentity::GetId(b)),
                         u"Close tab"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tabs->count() == 1 && !SidebarRowForTesting(right, second_id);
  }));
  auto weak = right->GetWeakPtr();
  right->GetWindow()->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !weak; }));
  EXPECT_FALSE(ws.other_window());
  EXPECT_EQ(left, ws.presented_browser());
  EXPECT_EQ(2, tabs->count());
  EXPECT_EQ(a, tabs->GetActiveWebContents());
  EXPECT_NE(-1, tabs->GetIndexOfWebContents(c));
  EXPECT_EQ("A", content::EvalJs(a, "window.unsent"));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       MirrorCopiesOnlyWhileBothViewsAreSelected) {
  auto& ws = WorkspaceController::Get();
  auto* left = browser();
  auto* tabs = left->GetTabStripModel();
  auto* a = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      a, embedded_test_server()->GetURL("/title1.html")));
  ASSERT_TRUE(content::ExecJs(a, "window.draft='left'"));
  chrome::NewTab(left, NewTabTypes::kNewTabCommand);
  auto* b = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      b, embedded_test_server()->GetURL("/title2.html")));
  ASSERT_TRUE(content::ExecJs(b, "window.draft='right'"));
  ASSERT_TRUE(ws.OpenMirror(left));
  auto* right = ws.MirrorPeer(left);
  ASSERT_TRUE(right);
  auto* other = right->GetTabStripModel();
  const auto id = TabIdentity::GetId(b);
  ASSERT_EQ(b, tabs->GetActiveWebContents());
  ASSERT_EQ(a, other->GetActiveWebContents());
  for (int n = 0; n < 4; ++n) {
    ASSERT_TRUE(
        base::test::RunUntil([&] { return SidebarRowForTesting(right, id); }));
    auto* row =
        views::AsViewClass<OrganizationRow>(SidebarRowForTesting(right, id));
    ASSERT_TRUE(row);
    views::test::ButtonTestApi(views::Button::AsButton(row->button()))
        .NotifyDefaultMouseClick();
    ASSERT_EQ(2, other->count());
    auto* view = other->GetActiveWebContents();
    ASSERT_NE(b, view);
    ASSERT_TRUE(content::WaitForLoadStop(view));
    EXPECT_EQ(b, tabs->GetActiveWebContents());
    EXPECT_EQ(id, TabIdentity::GetId(view));
    ASSERT_TRUE(content::ExecJs(view, "window.draft='different'"));
    EXPECT_EQ("right", content::EvalJs(b, "window.draft"));
    ASSERT_TRUE(ws.SelectMirrorTab(right, id));
    EXPECT_EQ(2, other->count());
    EXPECT_EQ(view, other->GetActiveWebContents());
    for (auto* host : {static_cast<BrowserWindowInterface*>(left), right}) {
      auto pages = CollectFinderPages(host, {}, {});
      ASSERT_EQ(1u, pages.size());
      EXPECT_EQ(TabIdentity::GetId(a), pages.front().id);
    }
    auto weak = view->GetWeakPtr();
    other->ActivateTabAt(other->GetIndexOfWebContents(a));
    ASSERT_TRUE(base::test::RunUntil([&] { return !weak; }));
    EXPECT_EQ(1, other->count());
    EXPECT_EQ(1, tabs->count());
    EXPECT_EQ(id, TabIdentity::GetId(b));
  }
  EXPECT_EQ("left", content::EvalJs(a, "window.draft"));
  EXPECT_EQ("right", content::EvalJs(b, "window.draft"));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       MirrorExplicitCopySurvivesSelection) {
  auto& ws = WorkspaceController::Get();
  auto* left = browser();
  auto* tabs = left->GetTabStripModel();
  auto* doc = tabs->GetActiveWebContents();
  const auto url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(content::NavigateToURL(doc, url));
  ASSERT_TRUE(content::ExecJs(doc, "window.draft='untouched'"));
  auto id = TabIdentity::GetId(doc);
  ASSERT_TRUE(ws.OpenMirror(left));
  auto* right = ws.MirrorPeer(left);
  ASSERT_TRUE(right);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(ChooseItem(SidebarMenuForTesting(right, id),
                         u"Open copy in this window"));
  auto* other = right->GetTabStripModel();
  auto* copy = other->GetActiveWebContents();
  ASSERT_NE(copy, doc);
  EXPECT_NE(id, TabIdentity::GetId(copy));
  EXPECT_EQ(url, copy->GetVisibleURL());
  EXPECT_EQ(doc, tabs->GetActiveWebContents());
  EXPECT_EQ("untouched", content::EvalJs(doc, "window.draft"));
  ASSERT_TRUE(content::WaitForLoadStop(copy));
  const auto permanent_id = TabIdentity::GetId(copy);
  ASSERT_TRUE(ws.SelectMirrorTab(left, permanent_id));
  EXPECT_NE(copy, tabs->GetActiveWebContents());
  EXPECT_EQ(copy, other->GetActiveWebContents());
  ASSERT_EQ(4, tabs->count() + other->count());
  tabs->ActivateTabAt(tabs->GetIndexOfWebContents(doc));
  ASSERT_TRUE(base::test::RunUntil([&] { return tabs->count() == 1; }));
  EXPECT_EQ(2, other->count());
  EXPECT_EQ(permanent_id, TabIdentity::GetId(copy));
  EXPECT_NE(id, permanent_id);
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, MirrorRetainsDraftAfterBlur) {
  CheckMirrorDraft(/*edit_original=*/true, /*join=*/false, /*blur=*/true);
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, MirrorRetainsDraftOnJoin) {
  CheckMirrorDraft(/*edit_original=*/false, /*join=*/true);
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, MirrorRetainsDraftCopy) {
  CheckMirrorDraft(/*edit_original=*/false, /*join=*/false);
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, MirrorRetainsDraftOriginal) {
  CheckMirrorDraft(/*edit_original=*/true, /*join=*/false);
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, MirrorOriginalLeavesFirst) {
  auto& ws = WorkspaceController::Get();
  auto* left = browser();
  auto* tabs = left->GetTabStripModel();
  auto* original = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      original, embedded_test_server()->GetURL("/title1.html")));
  auto weak = original->GetWeakPtr();
  const auto id = TabIdentity::GetId(original);
  ASSERT_TRUE(ws.OpenMirror(left));
  auto* right = ws.MirrorPeer(left);
  ASSERT_TRUE(right);
  auto* other = right->GetTabStripModel();
  ASSERT_TRUE(ws.SelectMirrorTab(right, id));
  auto* view = other->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(view));
  ASSERT_TRUE(content::ExecJs(view, "window.draft='survivor'"));
  chrome::NewTab(left, NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(base::test::RunUntil([&] { return !weak; }));
  EXPECT_EQ(1, tabs->count());
  EXPECT_EQ(view, other->GetActiveWebContents());
  EXPECT_EQ(id, TabIdentity::GetId(view));
  EXPECT_EQ("survivor", content::EvalJs(view, "window.draft"));
  EXPECT_FALSE(ws.SharesPage(view));
  ASSERT_TRUE(ws.SelectMirrorTab(left, id));
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  auto closing = left->GetWeakPtr();
  ASSERT_TRUE(ws.HandleMirrorClose(left));
  ASSERT_TRUE(base::test::RunUntil([&] { return !closing; }));
  EXPECT_EQ(view, other->GetActiveWebContents());
  EXPECT_EQ(3, other->count());
  EXPECT_EQ(id, TabIdentity::GetId(view));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, MirrorDivergingPageSurvives) {
  auto& ws = WorkspaceController::Get();
  auto* left = browser();
  auto* doc = left->GetTabStripModel()->GetActiveWebContents();
  const auto url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(content::NavigateToURL(doc, url));
  auto id = TabIdentity::GetId(doc);
  ASSERT_TRUE(ws.OpenMirror(left));
  auto* right = ws.MirrorPeer(left);
  ASSERT_TRUE(right);
  auto* other = right->GetTabStripModel();
  ASSERT_TRUE(ws.SelectMirrorTab(right, id));
  auto* view = other->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(view));
  ASSERT_EQ(id, TabIdentity::GetId(view));
  auto target = embedded_test_server()->GetURL("/title2.html");
  ASSERT_TRUE(content::NavigateToURL(view, target));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return TabIdentity::GetId(view) != id; }));
  other->ActivateTabAt(0);
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(2, other->count());
  EXPECT_EQ(url, doc->GetLastCommittedURL());
  EXPECT_EQ(target, view->GetLastCommittedURL());
  EXPECT_EQ(id, TabIdentity::GetId(doc));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, MirrorProtectedViewIsKept) {
  auto& ws = WorkspaceController::Get();
  auto* left = browser();
  auto* original = left->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      original, embedded_test_server()->GetURL("/title1.html")));
  const auto id = TabIdentity::GetId(original);
  ASSERT_TRUE(ws.OpenMirror(left));
  auto* right = ws.MirrorPeer(left);
  ASSERT_TRUE(right);
  auto* other = right->GetTabStripModel();
  ASSERT_TRUE(ws.SelectMirrorTab(right, id));
  auto* view = other->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(view));
  ASSERT_TRUE(
      content::ExecJs(view, "window.onbeforeunload=()=>{return 'saved?'};"));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return view->NeedToFireBeforeUnload(); }));
  other->ActivateTabAt(0);
  ASSERT_TRUE(base::test::RunUntil([&] { return !ws.SharesPage(original); }));
  ASSERT_EQ(2, other->count());
  EXPECT_NE(id, TabIdentity::GetId(view));
  ASSERT_TRUE(content::ExecJs(view, "window.onbeforeunload=null;"));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       MirrorCloseOriginalKeepsOtherView) {
  auto& ws = WorkspaceController::Get();
  auto* left = browser();
  auto* strip = left->GetTabStripModel();
  auto* original = strip->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      original, embedded_test_server()->GetURL("/title1.html")));
  const auto id = TabIdentity::GetId(original);
  ASSERT_TRUE(ws.OpenMirror(left));
  auto* right = ws.MirrorPeer(left);
  ASSERT_TRUE(right);
  auto* other = right->GetTabStripModel();
  ASSERT_TRUE(ws.SelectMirrorTab(right, id));
  auto* view = other->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(view));
  auto weak = left->GetWeakPtr();
  strip->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !weak && !ws.SharesPage(view); }));
  EXPECT_EQ(2, other->count());
  EXPECT_EQ(view, other->GetActiveWebContents());
  EXPECT_EQ(id, TabIdentity::GetId(view));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       MirrorJoinClosesOnlyRedundantView) {
  auto& ws = WorkspaceController::Get();
  auto* left = browser();
  auto* original = left->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      original, embedded_test_server()->GetURL("/title1.html")));
  const auto id = TabIdentity::GetId(original);
  ASSERT_TRUE(ws.OpenMirror(left));
  auto* right = ws.MirrorPeer(left);
  ASSERT_TRUE(right);
  auto* other = right->GetTabStripModel();
  ASSERT_TRUE(ws.SelectMirrorTab(right, id));
  auto* view = other->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(view));
  auto weak = left->GetWeakPtr();
  ASSERT_TRUE(ws.HandleMirrorClose(left));
  ASSERT_TRUE(base::test::RunUntil([&] { return !weak; }));
  EXPECT_FALSE(ws.other_window());
  EXPECT_EQ(2, other->count());
  EXPECT_EQ(view, other->GetActiveWebContents());
  EXPECT_EQ(id, TabIdentity::GetId(view));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, MirrorCloseOriginalThenReopen) {
  auto& ws = WorkspaceController::Get();
  auto* left = browser();
  auto* a = left->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      a, embedded_test_server()->GetURL("/title1.html")));
  const auto count = ws.Spaces().size();
  const auto id = SpaceIdentity::GetId(left);
  ASSERT_TRUE(ChooseItem(Submenu(SpaceOptionsForTesting(left), u"Windows"),
                         u"Open this Space in a new window"));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return ws.MirrorPeer(left) != nullptr; }));
  auto* right = ws.MirrorPeer(left);
  auto* b = right->GetTabStripModel()->GetActiveWebContents();
  EXPECT_NE(a, b);
  ws.Select(base::Uuid::GenerateRandomV4().AsLowercaseString());
  ASSERT_EQ(right, ws.MirrorPeer(left));
  auto original = left->GetWeakPtr();
  left->GetWindow()->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !original; }));
  ASSERT_EQ(right, ws.presented_browser());
  EXPECT_EQ(id, SpaceIdentity::GetId(right));
  EXPECT_EQ(b, right->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(2, right->GetTabStripModel()->count());
  ASSERT_TRUE(ws.OpenMirror(right));
  auto* last = ws.MirrorPeer(right);
  ASSERT_TRUE(last);
  EXPECT_EQ(a, last->GetTabStripModel()->GetActiveWebContents());
  // AppKit can still have this newly opened window at zero alpha. The
  // command deliberately refuses to hide the last visible frame until then.
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !NativeWindowWaitingForFrame(last); }));
  ASSERT_TRUE(ws.ReturnToOneWindow(last));
  EXPECT_EQ(2, last->GetTabStripModel()->count());
  EXPECT_EQ(a, last->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(count, ws.Spaces().size());
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       SpaceWindowsKeepBothDraftsAndShareCatalog) {
  auto& ws = WorkspaceController::Get();
  auto* left = browser();
  const auto original = SpaceIdentity::GetId(left);
  auto* first = left->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      first, embedded_test_server()->GetURL("/title1.html")));
  ASSERT_TRUE(content::ExecJs(first, "window.unsent = 'first'"));
  ws.Create(left, "Research", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return ws.presented_browser() && ws.presented_browser() != left &&
           !left->GetWindow()->IsVisible();
  }));
  auto* right = ws.presented_browser();
  const auto research = SpaceIdentity::GetId(right);
  auto* second = right->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      second, embedded_test_server()->GetURL("/title2.html")));
  ASSERT_TRUE(content::ExecJs(second, "window.unsent = 'second'"));
  ws.Select(original);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return ws.presented_browser() == left && !right->GetWindow()->IsVisible();
  }));
  const auto bounds = left->GetWindow()->GetBounds();
  auto* menu = Submenu(SpaceOptionsForTesting(left), u"Windows");
  ASSERT_TRUE(ChooseItem(menu, u"Open Research in new window"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return ws.presented_browser() == right && right->GetWindow()->IsVisible();
  }));
  EXPECT_EQ(left, ws.other_window());
  EXPECT_TRUE(left->GetWindow()->IsVisible());
  EXPECT_EQ(left->GetWindow()->GetBounds(), bounds);
  EXPECT_NE(right->GetWindow()->GetBounds(), bounds);
  const auto second_bounds = right->GetWindow()->GetBounds();
  ws.Select(original);
  ASSERT_EQ(left, ws.presented_browser());
  ASSERT_EQ(right, ws.other_window());
  EXPECT_TRUE(right->GetWindow()->IsVisible());
  EXPECT_EQ(right->GetWindow()->GetBounds(), second_bounds);
  // Creating a Space replaces only the active window. The other stays live.
  ws.Create(left, "Design", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return ws.presented_browser() != left && !left->GetWindow()->IsVisible();
  }));
  auto* design = ws.presented_browser();
  ASSERT_TRUE(design);
  EXPECT_NE(right, design);
  EXPECT_EQ(3u, ws.Spaces().size());
  EXPECT_EQ(right, ws.other_window());
  EXPECT_TRUE(right->GetWindow()->IsVisible());
  ws.Select(research);
  ASSERT_EQ(right, ws.presented_browser());
  EXPECT_EQ(design, ws.other_window());
  ws.OpenAlongside(right, original);
  EXPECT_EQ(right, ws.presented_browser());
  EXPECT_EQ(design, ws.other_window());
  {
    auto hold = ws.PreventSwitchingDuringDrag();
    EXPECT_FALSE(ws.ReturnToOneWindow(right));
  }
  EXPECT_FALSE(ws.ReturnToOneWindow(design));
  ASSERT_TRUE(ChooseItem(Submenu(SpaceOptionsForTesting(right), u"Windows"),
                         u"Return to one window"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !ws.other_window() && !design->GetWindow()->IsVisible(); }));
  EXPECT_TRUE(right->GetWindow()->IsVisible());
  ws.Select(original);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return ws.presented_browser() == left && !right->GetWindow()->IsVisible();
  }));
  EXPECT_EQ(first, left->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(second, right->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ("first", content::EvalJs(first, "window.unsent"));
  EXPECT_EQ("second", content::EvalJs(second, "window.unsent"));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       SpaceWindowsSeparateProfilesAndHandleClose) {
  auto& ws = WorkspaceController::Get();
  const auto original = SpaceIdentity::GetId(browser());
  auto* personal = browser()->GetTabStripModel()->GetActiveWebContents();
  const auto url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(content::NavigateToURL(personal, url));
  ASSERT_TRUE(content::ExecJs(personal, "localStorage.user='personal'"));
  ws.Create(browser(), "Work", true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return ws.presented_browser() && !browser()->GetWindow()->IsVisible() &&
           ws.presented_browser()->GetProfile() != browser()->GetProfile();
  }));
  auto* work = ws.presented_browser();
  auto* page = work->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(page, url));
  EXPECT_EQ(true, content::EvalJs(page, "localStorage.getItem('user')===null"));
  ASSERT_TRUE(content::ExecJs(page, "localStorage.user='work'"));
  ws.OpenAlongside(work, original);
  ASSERT_EQ(browser(), ws.presented_browser());
  ASSERT_EQ(work, ws.other_window());
  EXPECT_TRUE(work->GetWindow()->IsVisible());
  EXPECT_EQ("personal", content::EvalJs(personal, "localStorage.user"));
  EXPECT_EQ("work", content::EvalJs(page, "localStorage.user"));
  ws.Select(SpaceIdentity::GetId(work));
  ASSERT_EQ(work, ws.presented_browser());
  CloseBrowserSynchronously(work);
  EXPECT_FALSE(ws.other_window());
  EXPECT_EQ(browser(), ws.presented_browser());
  EXPECT_TRUE(browser()->GetWindow()->IsVisible());
  EXPECT_EQ(2u, ws.Spaces().size());
  EXPECT_EQ("personal", content::EvalJs(personal, "localStorage.user"));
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

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       FinderCommandSwitchesInCollapsedSpace) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* tabs = browser()->GetTabStripModel();
  auto* first = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      first, embedded_test_server()->GetURL("/title1.html")));
  ASSERT_TRUE(content::ExecJs(
      first, "document.title='Launch notes'; window.draft='not saved'"));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  SetShellCollapsed(view, true);
  view->DeprecatedLayoutImmediately();
  chrome::ExecuteCommand(browser(), IDC_TAB_SEARCH);
  auto* field = FindField(u"Find tabs and pins in this Space");
  ASSERT_TRUE(field);
  EXPECT_TRUE(field->GetText().empty());
  field->InsertOrReplaceText(u"launch");
  chrome::ExecuteCommand(browser(), IDC_TAB_SEARCH);
  ASSERT_EQ(field, FindField(u"Find tabs and pins in this Space"));
  EXPECT_EQ(field->GetSelectedText(), u"launch");
  static_cast<views::View*>(field)->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tabs->GetActiveWebContents() == first &&
           !FindField(u"Find tabs and pins in this Space");
  }));
  EXPECT_EQ("not saved", content::EvalJs(first, "window.draft"));
  EXPECT_EQ(2, tabs->count());
  EXPECT_TRUE(view->GetProperty(kShellCollapsedKey));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       FinderShortcutKeepsPrivateTextOutOfSearch) {
  chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
  auto* field = FindField(u"Search or enter a URL");
  ASSERT_TRUE(field);
  field->InsertOrReplaceText(u"private budget");
  auto* editor = static_cast<views::View*>(field);
  editor->OnKeyPressed(ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_A,
                                    ui::EF_COMMAND_DOWN | ui::EF_SHIFT_DOWN));
  ASSERT_EQ(field, FindField(u"Find tabs and pins in this Space"));
  EXPECT_EQ(field->GetText(), u"private budget");
  editor->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE));
  ASSERT_EQ(field, FindField(u"Find tabs and pins in this Space"));
  chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
  ASSERT_EQ(field, FindField(u"Search or enter a URL"));
  EXPECT_TRUE(field->GetText().empty());
  chrome::ExecuteCommand(browser(), IDC_TAB_SEARCH);
  ASSERT_EQ(field, FindField(u"Find tabs and pins in this Space"));
  field->InsertOrReplaceText(u"local only");
  editor->OnKeyPressed(ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_T,
                                    ui::EF_COMMAND_DOWN));
  ASSERT_EQ(field, FindField(u"Search or enter a URL"));
  EXPECT_TRUE(field->GetText().empty());
  EXPECT_EQ(1, browser()->GetTabStripModel()->count());
  field->GetWidget()->Close();
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       FinderLeavesAuxiliaryWindowsAlone) {
  auto* other = chrome::OpenEmptyWindow(browser()->GetProfile());
  ASSERT_TRUE(other);
  EXPECT_TRUE(SpaceIdentity::GetId(other).empty());
  EXPECT_FALSE(RunTabShortcutIfRegistered(other, TabShortcutAction::kFindTabs));
  EXPECT_FALSE(RunTabShortcutIfRegistered(CreateIncognitoBrowser(),
                                          TabShortcutAction::kFindTabs));
  EXPECT_FALSE(FindField(u"Find tabs and pins in this Space"));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, LocalFinderNeverSearchesTheWeb) {
  auto* tabs = browser()->GetTabStripModel();
  const auto url = embedded_test_server()->GetURL("/title1.html");
  auto* first = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(first, url));
  ASSERT_TRUE(content::ExecJs(first, "document.title='Quarterly billing'"));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto* current = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(current));
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  auto* button = Named(bar.get(), u"Find tabs in this Space");
  ASSERT_TRUE(button);
  ui::AXActionData press;
  press.action = ax::mojom::Action::kDoDefault;
  ASSERT_TRUE(button->HandleAccessibleAction(press));
  auto* field = FindField(u"Find tabs and pins in this Space");
  ASSERT_TRUE(field);
  EXPECT_TRUE(field->GetText().empty());
  bar->SetQueryForTesting(u"private no match");
  EXPECT_TRUE(Named(bar.get(), u"No matching tabs or pins"));
  bar->SubmitForTesting();
  EXPECT_EQ(2, tabs->count());
  EXPECT_EQ(current, tabs->GetActiveWebContents());
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"127.0 BILLING");
  ASSERT_TRUE(Named(bar.get(), u"Quarterly billing · 127.0.0.1 · Temporary"));
  EXPECT_FALSE(Named(bar.get(), u"Search or open 127.0 BILLING"));
  ASSERT_TRUE(Named(bar.get(), u"Split with current tab"));
  static_cast<views::View*>(field)->OnKeyPressed(ui::KeyEvent(
      ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_ALT_DOWN));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !bar && tabs->GetSplitForTab(0).has_value(); }));
  EXPECT_EQ(tabs->GetSplitForTab(0), tabs->GetSplitForTab(1));
  EXPECT_EQ(tabs->count(), 2);
  EXPECT_EQ(first->GetLastCommittedURL(), url);
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, FinderPagesThroughNestedPins) {
  Node folder;
  folder.kind = Node::Kind::kFolder;
  folder.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  folder.title = "Finance";
  folder.collapsed = true;
  Node inner = folder;
  inner.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  inner.parent = folder.id;
  inner.title = "Plans";
  std::vector<Node> nodes{folder, inner};
  for (int i = 0; i < 550; ++i) {
    Node pin;
    pin.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
    pin.saved = true;
    pin.saved_url =
        embedded_test_server()
            ->GetURL("/title1.html?secret=private" + std::to_string(i))
            .spec();
    pin.saved_title = "Budget " + std::to_string(i);
    pin.parent = inner.id;
    nodes.push_back(pin);
  }
  OrganizationModel model;
  ASSERT_TRUE(model.Restore(4, std::move(nodes), nullptr));
  ASSERT_TRUE(WriteOrganization(browser()->GetProfile()->GetPrefs(),
                                SpaceIdentity::GetId(browser()), model));
  BrowserSpaceSnapshot snapshot;
  EXPECT_FALSE(CaptureBrowserSpaceSnapshot(browser(), &snapshot, nullptr));
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"@tabs private549");
  EXPECT_TRUE(Named(bar.get(), u"No matching tabs or pins"));
  bar->SetQueryForTesting(u"finance budget");
  EXPECT_TRUE(Named(bar.get(), u"1–5 of 550"));
  EXPECT_FALSE(Named(bar.get(), u"Split with current tab"));
  ui::AXActionData press;
  press.action = ax::mojom::Action::kDoDefault;
  auto* previous = Named(bar.get(), u"Previous results");
  ASSERT_TRUE(previous);
  ASSERT_TRUE(previous->HandleAccessibleAction(press));
  EXPECT_TRUE(Named(bar.get(), u"546–550 of 550"));
  auto* next = Named(bar.get(), u"Next results");
  ASSERT_TRUE(next);
  ASSERT_TRUE(next->HandleAccessibleAction(press));
  EXPECT_TRUE(Named(bar.get(), u"1–5 of 550"));
  auto* search = FindField(u"Find tabs and pins in this Space");
  ASSERT_TRUE(search);
  for (auto key : {ui::VKEY_DOWN, ui::VKEY_UP}) {
    static_cast<views::View*>(search)->OnKeyPressed(
        ui::KeyEvent(ui::EventType::kKeyPressed, key, ui::EF_COMMAND_DOWN));
    EXPECT_TRUE(Named(
        bar.get(), key == ui::VKEY_DOWN ? u"546–550 of 550" : u"1–5 of 550"));
  }
  for (int i = 0; i < 5; ++i) {
    bar->SelectNextForTesting();
  }
  EXPECT_TRUE(Named(bar.get(), u"6–10 of 550"));
  auto* field = FindField(u"Find tabs and pins in this Space");
  ASSERT_TRUE(field);
  static_cast<views::View*>(field)->OnKeyPressed(ui::KeyEvent(
      ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_ALT_DOWN));
  EXPECT_EQ(browser()->GetTabStripModel()->count(), 1);
  ASSERT_TRUE(bar);
  bar->SubmitForTesting();
  auto* tabs = browser()->GetTabStripModel();
  ASSERT_EQ(2, tabs->count());
  EXPECT_EQ(tabs->GetActiveWebContents()->GetVisibleURL().query(),
            "secret=private5");
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       FinderKeepsQueriesLocalAndExitsCleanly) {
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  auto* field = FindField(u"Search or enter a URL");
  ASSERT_TRUE(field);
  field->InsertOrReplaceText(u"@tabs secret scope");
  EXPECT_EQ(field->GetText(), u"secret scope");
  field->SelectAll(false);
  field->InsertOrReplaceText(std::u16string(257, u'a'));
  EXPECT_TRUE(Named(bar.get(), u"Try a shorter search"));
  bar->SubmitForTesting();
  ASSERT_TRUE(bar);
  field->SelectAll(false);
  field->InsertOrReplaceText(u">new space");
  EXPECT_FALSE(Named(bar.get(), u"New space"));
  EXPECT_FALSE(Named(bar.get(), u"Search or open >new space"));
  bar->SubmitForTesting();
  ASSERT_TRUE(bar);
  EXPECT_EQ(browser()->GetTabStripModel()->count(), 1);
  ui::AXActionData press;
  press.action = ax::mojom::Action::kDoDefault;
  auto* exit = Named(bar.get(), u"Exit tab search");
  ASSERT_TRUE(exit);
  ASSERT_TRUE(exit->HandleAccessibleAction(press));
  EXPECT_TRUE(field->GetText().empty());
  EXPECT_EQ(field, FindField(u"Search or enter a URL"));
  bar->GetWidget()->Close();
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest,
                       FinderExcludesOtherSpacesInSameProfile) {
  auto* tabs = browser()->GetTabStripModel();
  auto* source = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      source, embedded_test_server()->GetURL("/title1.html")));
  ASSERT_TRUE(
      content::ExecJs(source, "document.title='Confidential research'"));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  auto& controller = WorkspaceController::Get();
  const auto original = SpaceIdentity::GetId(browser());
  controller.Create(browser(), "Reading", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return controller.presented_browser() &&
           controller.presented_browser() != browser();
  }));
  auto* other = controller.presented_browser();
  ASSERT_EQ(other->GetProfile(), browser()->GetProfile());
  auto bar = CommandBar::Show(other, {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"@tabs confidential");
  EXPECT_TRUE(Named(bar.get(), u"No matching tabs or pins"));
  bar->GetWidget()->Close();
  controller.Select(original);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return browser()->GetWindow()->IsVisible() && !bar; }));
  bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"@tabs confidential");
  ASSERT_TRUE(
      Named(bar.get(), u"Confidential research · 127.0.0.1 · Temporary"));
  bar->SubmitForTesting();
  EXPECT_EQ(source, tabs->GetActiveWebContents());
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, FinderUsesSidebarAndPageTitles) {
  auto* tabs = browser()->GetTabStripModel();
  auto* source = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      source, embedded_test_server()->GetURL("/title1.html")));
  ASSERT_TRUE(
      content::ExecJs(source, "document.title='Original quarterly plan'"));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  auto bar = CommandBar::Show(browser(), {}, {}, CommandBar::Mode::kNewTab,
                              base::BindRepeating([](content::WebContents*) {
                                return std::u16string(u"Budget forecast");
                              }));
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"@tabs original");
  EXPECT_TRUE(Named(bar.get(), u"Budget forecast · 127.0.0.1 · Temporary"));
  bar->SetQueryForTesting(u"budget");
  EXPECT_TRUE(Named(bar.get(), u"Budget forecast · 127.0.0.1 · Temporary"));
  auto* field = FindField(u"Find tabs and pins in this Space");
  ASSERT_TRUE(field);
  tabs->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  static_cast<views::View*>(field)->OnKeyPressed(ui::KeyEvent(
      ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_ALT_DOWN));
  EXPECT_FALSE(tabs->GetSplitForTab(0));
  EXPECT_EQ(1, tabs->count());
  ASSERT_TRUE(bar);
  bar->SubmitForTesting();
  ASSERT_TRUE(bar);
  EXPECT_TRUE(Named(bar.get(), u"No matching tabs or pins"));
  EXPECT_EQ(1, tabs->count());
  bar->GetWidget()->Close();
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
  bar->SetQueryForTesting(u"@tabs retained");
  ASSERT_TRUE(
      Named(bar.get(), u"Retained Planning · 127.0.0.1 · Pinned · Closed"));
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
  EXPECT_FALSE(
      Named(bar.get(), u"Retained Planning · 127.0.0.1 · Pinned · Closed"));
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
  bar->SetQueryForTesting(u"@tabs retained");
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

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, CommandsAvoidOppositeActions) {
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u">pr");
  EXPECT_FALSE(Named(bar.get(), u"Settings"));
  EXPECT_TRUE(Named(bar.get(), u"Space options…"));
  bar->SetQueryForTesting(u">close");
  EXPECT_FALSE(Named(bar.get(), u"Reopen closed tab"));
  bar->SetQueryForTesting(u">pin");
  EXPECT_TRUE(Named(bar.get(), u"Pin current tab"));
  EXPECT_FALSE(Named(bar.get(), u"Reset to pinned URL"));
  bar->GetWidget()->Close();
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, HiddenSidebarShowsFolderEditor) {
  CheckHiddenEditor(u">new folder", u"Rename New folder");
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, HiddenSidebarShowsSpaceEditor) {
  CheckHiddenEditor(u">new space", u"Space name");
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, SettingsHomeLinksToSpaceControls) {
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(contents, GURL("chrome://settings/")));
  ASSERT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      for (let i = 0; i < 200; ++i) {
        const root = document.querySelector('settings-ui')?.shadowRoot
            ?.querySelector('settings-main')?.shadowRoot
            ?.querySelector('settings-people-page-index')?.shadowRoot
            ?.querySelector('settings-people-page')?.shadowRoot;
        const ids = ['dandyAppearance', 'dandyImport', 'dandyResources',
                     'dandyAccess', 'dandyAbout'];
        if (ids.every(id => root?.getElementById(id)?.getClientRects().length)) {
          // Simulate the content width of a narrow split without resizing
          // the test runner's native window.
          const main = document.querySelector('settings-ui').shadowRoot
              .querySelector('settings-main');
          main.style.flex = '0 0 460px';
          const row = root.getElementById('dandyAppearance');
          if (row.getBoundingClientRect().right >
              main.getBoundingClientRect().right + 1) {
            return false;
          }
          row.click();
          return true;
        }
        await new Promise(resolve => setTimeout(resolve, 25));
      }
      return false;
    })()
  )"));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return contents->GetLastCommittedURL() == GURL("chrome://settings/appearance");
  }));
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
  bar->SetQueryForTesting(u"downloads");
  EXPECT_TRUE(Named(bar.get(), u"Search or open downloads"));
  bar->SetQueryForTesting(u">downloads");
  ASSERT_TRUE(Named(bar.get(), u"Downloads"));
  bar->SubmitForTesting();
  EXPECT_EQ(selected, CommandBarAction::kDownloads);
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
  EXPECT_TRUE(Named(bar.get(), u"Import from Chrome or Arc"));
  bar->SetQueryForTesting(u">colour");
  EXPECT_TRUE(Named(bar.get(), u"Space color…"));
  bar->SetQueryForTesting(u">icon");
  EXPECT_TRUE(Named(bar.get(), u"Space icon…"));
  for (auto query : {u">smart tab names", u">customize dandy", u">tips"}) {
    bar->SetQueryForTesting(query);
    EXPECT_TRUE(Named(bar.get(), u"Appearance"));
  }
  bar->SetQueryForTesting(u">version");
  EXPECT_TRUE(Named(bar.get(), u"About Dandy and updates"));
  bar->SetQueryForTesting(u">report");
  EXPECT_TRUE(Named(bar.get(), u"Report a problem…"));
  bar->SetQueryForTesting(u">space settings");
  EXPECT_TRUE(Named(bar.get(), u"Space options…"));
  bar->SetQueryForTesting(u">no such command");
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
  ASSERT_NO_FATAL_FAILURE(
      run(u">tour", GURL("chrome://new-tab-page/#spaces")));
  ASSERT_NO_FATAL_FAILURE(
      run(u">whats new", GURL("chrome://new-tab-page/#whats-new")));
  ASSERT_NO_FATAL_FAILURE(run(u">settings", GURL("chrome://settings/")));
  ASSERT_NO_FATAL_FAILURE(
      run(u">claude", GURL("chrome://settings/modelAccess")));
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  SetShellCollapsed(view, true);
  view->DeprecatedLayoutImmediately();
  ASSERT_NO_FATAL_FAILURE(
      run(u">appearance", GURL("chrome://settings/appearance")));
  ASSERT_NO_FATAL_FAILURE(run(u">updates", GURL("chrome://settings/help")));
  ASSERT_NO_FATAL_FAILURE(run(u">cookies", GURL("chrome://settings/efficiency")));
  ASSERT_NO_FATAL_FAILURE(run(u">memory", GURL("chrome://settings/performance")));
  ASSERT_NO_FATAL_FAILURE(run(u">privacy", GURL("chrome://settings/privacy")));
  ASSERT_NO_FATAL_FAILURE(
      run(u">safe browsing", GURL("chrome://settings/efficiency")));
  ASSERT_NO_FATAL_FAILURE(run(u">passwords", GURL("chrome://settings/autofill")));
  ASSERT_NO_FATAL_FAILURE(run(u">extensions", GURL("chrome://extensions/")));
  ASSERT_NO_FATAL_FAILURE(run(u">history", GURL("chrome://history/")));
  ASSERT_NO_FATAL_FAILURE(
      run(u">default browser", GURL("chrome://settings/defaultBrowser")));
  ASSERT_NO_FATAL_FAILURE(
      run(u">download settings", GURL("chrome://settings/downloads")));
  ASSERT_NO_FATAL_FAILURE(
      run(u">site settings", GURL("chrome://settings/content")));
  ASSERT_NO_FATAL_FAILURE(run(u">search engine", GURL("chrome://settings/search")));
  EXPECT_TRUE(view->GetProperty(kShellCollapsedKey));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, AboutUsesDandyUpdater) {
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(contents, GURL("chrome://settings/help")));
  // A test process deliberately has no Sparkle. Never report Chromium's
  // updater error or claim the app is current in this case.
  EXPECT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      for (let i = 0; i < 200; ++i) {
        const root = document.querySelector('settings-ui')?.shadowRoot
            ?.querySelector('settings-main')?.shadowRoot
            ?.querySelector('settings-about-page')?.shadowRoot;
        const build = root?.querySelector('#dandyBuild');
        if (build) {
          return build.textContent.includes('Dandy') &&
              root.querySelector('#updateStatusMessage').hidden &&
              root.textContent.includes('unavailable in this session') &&
              root.querySelector('#reportDandy').href.endsWith('/issues/new/choose') &&
              !root.querySelector('#checkDandy') &&
              !root.querySelector('#automaticDandy');
        }
        await new Promise(resolve => setTimeout(resolve, 25));
      }
      return false;
    })()
  )"));
}

IN_PROC_BROWSER_TEST_F(CommandBarBrowserTest, AppearanceFollowsCurrentSpace) {
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  auto& workspace = WorkspaceController::Get();
  ASSERT_TRUE(content::NavigateToURL(contents,
                                    GURL("chrome://settings/appearance")));
  ASSERT_EQ(true, content::EvalJs(contents, R"(
    (async () => {
      for (let i = 0; i < 200; ++i) {
        const root = document.querySelector('settings-ui')?.shadowRoot
            ?.querySelector('settings-main')?.shadowRoot
            ?.querySelector('settings-appearance-page-index')?.shadowRoot
            ?.querySelector('settings-appearance-page')?.shadowRoot;
        if (root?.querySelector('#spaceColor')) {
          window.appearanceRoot = root;
          return true;
        }
        await new Promise(resolve => setTimeout(resolve, 25));
      }
      return false;
    })()
  )"));
  auto* state = g_browser_process->local_state();
  EXPECT_FALSE(state->GetBoolean("personal.show_occasional_tips"));
  ASSERT_EQ(true, content::EvalJs(contents, R"(
    !window.appearanceRoot.querySelector('#showTips').checked &&
        !!window.appearanceRoot.querySelector('a[href="chrome://new-tab-page/#spaces"]') &&
        !!window.appearanceRoot.querySelector('a[href="chrome://new-tab-page/#whats-new"]')
  )"));
  ASSERT_TRUE(content::ExecJs(contents, R"(
    window.appearanceRoot.querySelector('#showTips').click();
  )"));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return state->GetBoolean("personal.show_occasional_tips"); }));
  EXPECT_FALSE(workspace.SpaceForBrowser(browser()).smart_tab_names);
  EXPECT_FALSE(browser()->GetProfile()->GetPrefs()->GetBoolean(
      "search.suggest_enabled"));
  ASSERT_TRUE(content::ExecJs(contents, R"(
    window.appearanceRoot.querySelector('#showTips').click();
    for (const [id, value] of [['spaceColor', 'mint'], ['spaceIcon', 'book']]) {
      const el = window.appearanceRoot.querySelector('#' + id);
      el.value = value;
      el.dispatchEvent(new Event('change'));
    }
    window.appearanceRoot.querySelector('#smartNames').click();
  )"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    const auto space = workspace.SpaceForBrowser(browser());
    return space.theme == "mint" && space.icon == "book" && space.smart_tab_names;
  }));
  ASSERT_TRUE(content::ExecJs(contents, R"(
    chrome.send('dandyChangeAppearance', ['another-space', 'color', 'rose']);
    chrome.send('dandyChangeAppearance', ['another-space', 'tips', true]);
  )"));
  EXPECT_EQ("mint", workspace.SpaceForBrowser(browser()).theme);
  workspace.SetTheme(browser(), "sky");
  EXPECT_EQ("sky", content::EvalJs(contents, R"(
    (async () => {
      const color = window.appearanceRoot.querySelector('#spaceColor');
      for (let i = 0; i < 200 && color.value !== 'sky'; ++i)
        await new Promise(resolve => setTimeout(resolve, 25));
      return color.value;
    })()
  )"));
  EXPECT_FALSE(state->GetBoolean("personal.show_occasional_tips"));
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
  bar->SetQueryForTesting(u">pin");
  EXPECT_FALSE(Named(bar.get(), u"Unpin current tab"));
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
  bar->SetQueryForTesting(u"@tabs retained");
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
  bar->SetQueryForTesting(u"@tabs retained");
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
  bar->SetQueryForTesting(u">mirror");
  EXPECT_TRUE(Named(bar.get(), u"Open this Space in a new window"));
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
  bar->SetQueryForTesting(u"@tabs REPOR");
  auto* top = Named(bar.get(), kResult);
  ASSERT_TRUE(top);
  const auto id = top->GetViewAccessibility().GetUniqueId();
  bar->SetQueryForTesting(u"REPORT");
  top = Named(bar.get(), kResult);
  ASSERT_TRUE(top);
  EXPECT_EQ(id, top->GetViewAccessibility().GetUniqueId());
  EXPECT_TRUE(Named(bar.get(), u"Weekly report 3 · example.org · Pinned · Closed"));
  EXPECT_FALSE(Named(bar.get(), u"Weekly report 4 · example.org · Pinned · Closed"));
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
