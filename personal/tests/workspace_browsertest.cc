// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/workspace.h"

#include <algorithm>
#include <atomic>

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/run_loop.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "base/uuid.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/sessions/session_restore_observer.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_live_tab_context.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/extensions/extension_action_test_helper.h"
#include "chrome/browser/ui/omnibox/omnibox_controller.h"
#include "chrome/browser/ui/omnibox/omnibox_popup_state_manager.h"
#include "chrome/browser/ui/omnibox/omnibox_popup_view.h"
#include "chrome/browser/ui/startup/startup_tab.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/toolbar/toolbar_actions_model.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_desktop.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_popup_host.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/interactive_test_utils.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/core/session_id.h"
#include "components/sessions/core/tab_restore_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "content/public/test/url_loader_interceptor.h"
#include "extensions/test/test_extension_dir.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "personal/browser_snapshot.h"
#include "personal/command_bar.h"
#include "personal/command_bar_navigation.h"
#include "personal/external_link_preview.h"
#include "personal/identity.h"
#include "personal/model_query_grant.h"
#include "personal/organization_prefs.h"
#include "personal/organization_row.h"
#include "personal/page_read_scope.h"
#include "personal/shell_style.h"
#include "personal/sidebar_editor.h"
#include "personal/split_view.h"
#include "personal/tab_shortcut_dispatch.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/accessibility/ax_action_data.h"
#include "ui/base/base_window.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/drop_target_event.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/base/dragdrop/os_exchange_data_provider.h"
#include "ui/base/window_open_disposition.h"
#include "ui/compositor/compositor.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/image/image.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/checkbox.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/combobox/combobox.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/drag_controller.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/any_widget_observer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace personal {
namespace {
BrowserWindowInterface* VisibleSpace() {
  // Wait for the handoff to settle. The old window deliberately remains
  // ordered behind the new one until the compositor has produced a frame.
  size_t visible = 0;
  BrowserWindowInterface* result = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
            candidate->GetProfile()->IsRegularProfile() &&
            candidate->GetWindow()->IsVisible()) {
          ++visible;
          result = candidate;
        }
        return true;
      });
  return visible == 1 ? result : nullptr;
}
class WorkspaceBrowserTest : public InProcessBrowserTest {
 public:
  WorkspaceBrowserTest() { UseSoftwareCompositing(); }
};

class ModelSnapshotBrowserTest : public WorkspaceBrowserTest {
 public:
  void SetUpOnMainThread() override {
    WorkspaceBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
  }
};

views::View* NamedView(views::View* root, std::u16string_view name) {
  if (!root->GetVisible())
    return nullptr;
  if (root->GetViewAccessibility().GetCachedName() == name)
    return root;
  for (auto child : root->children())
    if (auto* found = NamedView(child, name))
      return found;
  return nullptr;
}
views::Widget* RecentSwitcherWidget(BrowserWindowInterface* browser) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser);
  for (auto widget :
       views::Widget::GetAllOwnedWidgets(view->GetWidget()->GetNativeView())) {
    if (NamedView(widget->GetContentsView(), u"Recent tabs")) {
      return widget;
    }
  }
  return nullptr;
}
OrganizationRow* FirstRow(views::View* root) {
  if (auto* row = views::AsViewClass<OrganizationRow>(root))
    return row;
  for (auto child : root->children())
    if (auto* row = FirstRow(child))
      return row;
  return nullptr;
}

// Check the handoff itself, not just which window remains after it settles.
class SpaceHandoffObserver : public views::WidgetObserver {
 public:
  explicit SpaceHandoffObserver(BrowserWindowInterface* destination)
      : destination_(destination) {}

  void OnWidgetVisibilityChanged(views::Widget*, bool visible) override {
    if (!visible) {
      ++hides;
      EXPECT_FALSE(NativeWindowWaitingForFrame(destination_))
          << "Destination is transparent";
      EXPECT_TRUE(destination_->GetWindow()->IsVisible())
          << "No Space covers the desktop";
    }
  }

  int hides = 0;

 private:
  const raw_ptr<BrowserWindowInterface> destination_;
};

bool CreateVisibleTestSpace(BrowserWindowInterface* original, bool isolated) {
  // AppKit can order a window before its first compositor frame arrives.
  // Start from the same visible, interactive window a user would switch from.
  if (!base::test::RunUntil([&] {
        return VisibleSpace() == original &&
               !NativeWindowWaitingForFrame(original) &&
               !NativeWindowIsBusy(original);
      })) {
    return false;
  }
  auto& controller = WorkspaceController::Get();
  controller.Create(original, "Writing", isolated);
  return base::test::RunUntil([&] {
           auto* current = VisibleSpace();
           return !controller.error().empty() ||
                  (current && current != original &&
                   current == controller.presented_browser() &&
                   !NativeWindowWaitingForFrame(current));
         }) &&
         controller.error().empty();
}

void CheckSpaceHandoff(BrowserWindowInterface* original, bool isolated) {
  auto& controller = WorkspaceController::Get();
  const auto first = SpaceIdentity::GetId(original);
  ASSERT_TRUE(CreateVisibleTestSpace(original, isolated)) << controller.error();
  auto* second = VisibleSpace();
  ASSERT_EQ(isolated, second->GetProfile() != original->GetProfile());
  for (int i = 0; i < 4; ++i) {
    auto* source =
        BrowserView::GetBrowserViewForBrowser(VisibleSpace())->GetWidget();
    BrowserWindowInterface* target = i % 2 ? second : original;
    // Force a new compositor frame even for an already warm destination.
    auto bounds = source->GetWindowBoundsInScreen();
    bounds.set_width(850 + i * 25);
    source->SetBounds(bounds);
    SpaceHandoffObserver observer(target);
    source->AddObserver(&observer);
    controller.Select(i % 2 ? SpaceIdentity::GetId(second) : first);
    const bool switched =
        base::test::RunUntil([&] { return VisibleSpace() == target; });
    source->RemoveObserver(&observer);
    ASSERT_TRUE(switched);
    EXPECT_EQ(1, observer.hides);
    EXPECT_EQ(bounds.width(), target->GetWindow()->GetBounds().width());
  }
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, DormantPinsUseOnlyLocalHostIcons) {
  std::atomic<int> requests = 0;
  SkBitmap png;
  png.allocN32Pixels(16, 16);
  png.eraseColor(SK_ColorRED);
  const auto bytes = gfx::Image::CreateFrom1xBitmap(png).As1xPNGBytes();
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& req = params->url_request;
        if (!req.url.DomainIs("example.com"))
          return false;
        EXPECT_EQ(GURL("https://saved.example.com/favicon.ico"), req.url);
        EXPECT_TRUE(req.referrer.is_empty());
        EXPECT_EQ(network::mojom::CredentialsMode::kOmit, req.credentials_mode);
        EXPECT_EQ(network::mojom::RedirectMode::kError, req.redirect_mode);
        ++requests;
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: image/png\n\n",
            base::as_string_view(base::span(*bytes)), params->client.get());
        return true;
      }));
  auto* profile = browser()->GetProfile();
  auto* service = FaviconServiceFactory::GetForProfile(
      profile, ServiceAccessType::EXPLICIT_ACCESS);
  ASSERT_TRUE(service);
  SkBitmap pixels;
  pixels.allocN32Pixels(16, 16);
  pixels.eraseColor(SK_ColorBLUE);
  service->MergeFavicon(GURL("https://known.example/visited"),
                        GURL("https://known.example/favicon.ico"),
                        favicon_base::IconType::kFavicon,
                        gfx::Image::CreateFrom1xBitmap(pixels).As1xPNGBytes(),
                        gfx::Size(16, 16));
  base::CancelableTaskTracker tracker;
  base::test::TestFuture<const favicon_base::FaviconRawBitmapResult&> seeded;
  service->GetRawFaviconForPageURL(GURL("https://known.example/unopened"),
                                   {favicon_base::IconType::kFavicon}, 16,
                                   /*fallback_to_host=*/true,
                                   seeded.GetCallback(), &tracker);
  ASSERT_TRUE(seeded.Get().is_valid());
  BrowserWindowCreateParams params(profile, true);
  params.personal_space_id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  OrganizationModel model;
  for (const std::string host :
       {"known.example", "unseen.example", "saved.example.com"}) {
    const auto id = base::Uuid::GenerateRandomV4().AsLowercaseString();
    ASSERT_TRUE(model.AdoptTab(id, nullptr));
    ASSERT_TRUE(model.SetSaved(id, true, nullptr));
    ASSERT_TRUE(
        model.SetSavedPage(id, "https://" + host + "/unopened", host, nullptr));
  }
  const auto second_id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  ASSERT_TRUE(model.AdoptTab(second_id, nullptr));
  ASSERT_TRUE(model.SetSaved(second_id, true, nullptr));
  ASSERT_TRUE(model.SetSavedPage(
      second_id, "https://saved.example.com/private?a=secret#details",
      "Another", nullptr));
  ASSERT_TRUE(
      WriteOrganization(profile->GetPrefs(), params.personal_space_id, model));
  auto* extra = CreateBrowserWindow(std::move(params));
  ASSERT_TRUE(extra);
  ASSERT_TRUE(AddTabAtIndexToBrowser(extra, 0, GURL("about:blank"),
                                     ui::PAGE_TRANSITION_AUTO_TOPLEVEL));
  extra->GetWindow()->Show();
  auto* root = BrowserView::GetBrowserViewForBrowser(extra);
  base::RunLoop().RunUntilIdle();
  auto* pinned = NamedView(root, u"Pinned tabs and folders");
  ASSERT_TRUE(pinned);
  auto pin = [&](std::u16string_view name) -> views::LabelButton* {
    for (auto child : pinned->children()) {
      auto* row = views::AsViewClass<OrganizationRow>(child);
      if (!row)
        continue;
      auto* button = views::AsViewClass<views::LabelButton>(row->button());
      if (button && button->GetText() == name)
        return button;
    }
    return nullptr;
  };
  ASSERT_TRUE(pin(u"known.example")) << pinned->children().size();
  ASSERT_TRUE(pin(u"unseen.example"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* known = pin(u"known.example");
    return known && !known->GetImage(views::Button::STATE_NORMAL).isNull();
  }));
  EXPECT_TRUE(
      pin(u"unseen.example")->GetImage(views::Button::STATE_NORMAL).isNull());
  EXPECT_EQ(1, extra->GetTabStripModel()->count());
  ASSERT_TRUE(pin(u"Another"));
  EXPECT_EQ(0, requests.load());
  auto& controller = WorkspaceController::Get();
  controller.SetFetchSiteIcons(extra, true);
  EXPECT_TRUE(controller.SpaceForBrowser(extra).fetch_site_icons);
  EXPECT_FALSE(controller.SpaceForBrowser(browser()).fetch_site_icons);
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* first = pin(u"saved.example.com");
    auto* other = pin(u"Another");
    return first && other &&
           !first->GetImage(views::Button::STATE_NORMAL).isNull() &&
           !other->GetImage(views::Button::STATE_NORMAL).isNull();
  }));
  EXPECT_EQ(1, requests.load());
  EXPECT_EQ(1, extra->GetTabStripModel()->count());
  EXPECT_TRUE(
      pin(u"unseen.example")->GetImage(views::Button::STATE_NORMAL).isNull());
  controller.SetFetchSiteIcons(extra, false);
  EXPECT_FALSE(controller.SpaceForBrowser(extra).fetch_site_icons);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, SpaceDeletionWithDockOverflow) {
  auto& controller = WorkspaceController::Get();
  for (int i = 0; i < 6; ++i) {
    auto* old = VisibleSpace();
    controller.Create(old, "Space", false);
    ASSERT_TRUE(base::test::RunUntil([&] {
      auto* next = VisibleSpace();
      return next && next != old &&
             !next->GetTabStripModel()->GetActiveWebContents()->IsLoading();
    }));
    // Five shortcuts, then four and the All button. Neither arrangement
    // should crowd Downloads out of the narrowest sidebar.
    if (i >= 3) {
      auto* window = BrowserView::GetBrowserViewForBrowser(VisibleSpace());
      base::RunLoop().RunUntilIdle();
      window->DeprecatedLayoutImmediately();
      auto* dock = NamedView(window, u"Spaces");
      ASSERT_TRUE(dock);
      auto* downloads = NamedView(dock->parent(), u"Downloads");
      ASSERT_TRUE(downloads);
      EXPECT_FALSE(dock->Contains(downloads));
      int right = dock->GetBoundsInScreen().x();
      for (const auto& child : dock->children()) {
        if (!child->GetVisible())
          continue;
        const auto bounds = child->GetBoundsInScreen();
        EXPECT_GE(bounds.x(), right);
        EXPECT_GE(bounds.width(), 34);
        right = bounds.right();
      }
      EXPECT_LE(right + 8, downloads->GetBoundsInScreen().x());
    }
  }
  auto* current = VisibleSpace();
  auto* view = BrowserView::GetBrowserViewForBrowser(current);
  base::RunLoop().RunUntilIdle();
  view->DeprecatedLayoutImmediately();
  auto* dock = NamedView(view, u"Spaces");
  ASSERT_TRUE(dock);
  EXPECT_TRUE(NamedView(dock, u"All 7 Spaces"));
  EXPECT_TRUE(NamedView(dock, u"Space · 6"));
  auto id = SpaceIdentity::GetId(current);
  ASSERT_EQ("", controller.DeleteEmptySpace(current, id));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return controller.Spaces().size() == 6 && VisibleSpace() == browser();
  }));
  base::RunLoop().RunUntilIdle();
  auto* destination = BrowserView::GetBrowserViewForBrowser(browser());
  EXPECT_TRUE(NamedView(destination, u"All 6 Spaces"));
  EXPECT_TRUE(NamedView(destination, u"Deleted “Space · 6”"));
  for (const auto& space : controller.Spaces())
    EXPECT_NE(space.id, id);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       RapidSpaceSwitchKeepsFinalSelection) {
  auto& controller = WorkspaceController::Get();
  const auto first = SpaceIdentity::GetId(browser());
  ASSERT_TRUE(CreateVisibleTestSpace(browser(), false)) << controller.error();
  auto* second = VisibleSpace();
  const auto id = SpaceIdentity::GetId(second);
  for (int i = 0; i < 3; ++i) {
    controller.Select(first);
    controller.Select(id);
  }
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() == second && controller.presented_browser() == second;
  }));
  controller.Select(first);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() == browser() &&
           controller.presented_browser() == browser();
  }));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, ExplicitDeletionActions) {
  auto editor = std::make_unique<SidebarEditor>(
      base::BindRepeating(
          [](SidebarEditor::Purpose, std::u16string, bool) { return true; }),
      base::DoNothing());
  editor->SetPalette(Palette(browser(), false));
  editor->Confirm(SidebarEditor::Purpose::kDeleteFolder, u"Delete folder?",
                  u"Details");
  EXPECT_TRUE(NamedView(editor.get(), u"Delete folder"));
  editor->Confirm(SidebarEditor::Purpose::kDeleteSpace, u"Delete Space?",
                  u"Details");
  EXPECT_TRUE(NamedView(editor.get(), u"Delete Space"));
  EXPECT_TRUE(NamedView(editor.get(), u"Cancel"));
  editor->Confirm(SidebarEditor::Purpose::kDeleteSpace,
                  u"Can’t delete this Space", u"Remove your folders first.",
                  true);
  EXPECT_FALSE(NamedView(editor.get(), u"Delete Space"));
  EXPECT_TRUE(NamedView(editor.get(), u"OK"));
  editor->Open(SidebarEditor::Purpose::kRenameSpace, u"Writing");
  EXPECT_TRUE(NamedView(editor.get(), u"Save name"));
  EXPECT_TRUE(NamedView(editor.get(), u"Cancel"));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, DeleteOnlyConfirmedEmptySpace) {
  auto& controller = WorkspaceController::Get();
  const auto first = SpaceIdentity::GetId(browser());
  EXPECT_FALSE(controller.DeleteEmptySpace(browser(), first).empty());
  controller.Create(browser(), "Space", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* current = VisibleSpace();
    return current && current != browser() &&
           current->GetTabStripModel()->GetActiveWebContents() &&
           !current->GetTabStripModel()->GetActiveWebContents()->IsLoading();
  }));
  auto* second = VisibleSpace();
  const auto id = SpaceIdentity::GetId(second);
  EXPECT_FALSE(controller.DeleteEmptySpace(second, first).empty());
  OrganizationModel saved;
  std::string error;
  ASSERT_TRUE(saved.AddFolder(
      base::Uuid::GenerateRandomV4().AsLowercaseString(), "", "Keep", &error));
  auto* prefs = second->GetProfile()->GetPrefs();
  ASSERT_TRUE(WriteOrganization(prefs, id, saved));
  EXPECT_FALSE(controller.DeleteEmptySpace(second, id).empty());
  ASSERT_TRUE(WriteOrganization(prefs, id, OrganizationModel()));
  // A saved edit racing the posted close must keep the Space and explain why.
  std::string notice;
  auto watch = controller.ObserveSpaceDeletion(base::BindRepeating(
      [](std::string* result, const std::string& text) { *result = text; },
      &notice));
  ASSERT_EQ("", controller.DeleteEmptySpace(second, id));
  ASSERT_TRUE(WriteOrganization(prefs, id, saved));
  ASSERT_TRUE(base::test::RunUntil([&] { return !notice.empty(); }));
  EXPECT_TRUE(notice.contains("Space kept"));
  EXPECT_EQ(2u, controller.Spaces().size());
  ASSERT_TRUE(WriteOrganization(prefs, id, OrganizationModel()));
  ASSERT_EQ("", controller.DeleteEmptySpace(second, id));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() == browser() && controller.Spaces().size() == 1;
  }));
  EXPECT_EQ(first, controller.Spaces()[0].id);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, DistinguishesAutomaticSpaceIcons) {
  auto& controller = WorkspaceController::Get();
  for (const char* name : {"Admin", "Engineering", "Space", "Space"}) {
    auto* previous = VisibleSpace();
    controller.Create(previous, name, false);
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return VisibleSpace() && VisibleSpace() != previous; }));
  }
  const auto spaces = controller.Spaces();
  ASSERT_EQ(5u, spaces.size());
  EXPECT_EQ("work", spaces[1].automatic_icon);
  EXPECT_EQ("code", spaces[2].automatic_icon);
  EXPECT_NE(spaces[3].automatic_icon, spaces[4].automatic_icon);
  EXPECT_NE(spaces[3].DisplayName(), spaces[4].DisplayName());
  EXPECT_EQ("Space", spaces[4].name);
  EXPECT_TRUE(SpaceWindowTitle(VisibleSpace(), u"Page")
                  .contains(base::UTF8ToUTF16(spaces[4].DisplayName())));
  controller.SetIcon(VisibleSpace(), "book");
  EXPECT_EQ("book", controller.SpaceForBrowser(VisibleSpace()).icon);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, SpaceHandoffKeepsWindowVisible) {
  CheckSpaceHandoff(browser(), false);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       IsolatedSpaceHandoffKeepsWindowVisible) {
  CheckSpaceHandoff(browser(), true);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, AbortedHandoffKeepsOriginalSpace) {
  auto& controller = WorkspaceController::Get();
  controller.Create(browser(), "Writing", false);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return VisibleSpace() && VisibleSpace() != browser(); }));
  auto* current = VisibleSpace();
  {
    // Model an early return before the native target is ordered in front.
    auto guard = controller.BeginPresentation(browser(), true);
    ASSERT_TRUE(guard);
    EXPECT_TRUE(current->GetWindow()->IsVisible());
  }
  EXPECT_EQ(current, controller.presented_browser());
  EXPECT_EQ(current, VisibleSpace());
  controller.Select(SpaceIdentity::GetId(browser()));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return VisibleSpace() == browser(); }));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, SpaceShortcutsWorkWhileCollapsed) {
  auto& controller = WorkspaceController::Get();
  const auto first = SpaceIdentity::GetId(browser());
  controller.Create(browser(), "Writing", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && SpaceIdentity::GetId(VisibleSpace()) != first;
  }));
  auto* second = VisibleSpace();
  auto* view = BrowserView::GetBrowserViewForBrowser(second);
  constexpr int modifiers = ui::EF_PLATFORM_ACCELERATOR | ui::EF_ALT_DOWN;
  const ui::Accelerator toggle(ui::VKEY_S, modifiers);
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(toggle));
  EXPECT_TRUE(view->GetProperty(kShellCollapsedKey));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_1, modifiers)));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return VisibleSpace() == browser(); }));
  auto* first_view = BrowserView::GetBrowserViewForBrowser(browser());
  {
    auto hold = controller.PreventSwitchingDuringDrag();
    EXPECT_FALSE(first_view->GetFocusManager()->ProcessAccelerator(
        ui::Accelerator(ui::VKEY_2, modifiers)));
    EXPECT_FALSE(first_view->GetFocusManager()->ProcessAccelerator(
        ui::Accelerator(ui::VKEY_2, ui::EF_CONTROL_DOWN)));
  }
  ASSERT_TRUE(first_view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_2, ui::EF_CONTROL_DOWN)));
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == second; }));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_LEFT, modifiers)));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return VisibleSpace() == browser(); }));
  ASSERT_TRUE(first_view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_RIGHT, modifiers)));
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == second; }));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(toggle));
  EXPECT_FALSE(view->GetProperty(kShellCollapsedKey));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, ArcPinShortcutMovesTemporaryTab) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return NamedView(view, u"Temporary tabs") &&
           FirstRow(NamedView(view, u"Temporary tabs"));
  }));
  EXPECT_TRUE(NamedView(view, u"Pinned"));
  EXPECT_TRUE(NamedView(view, u"⌘D to pin · Right-click a tab for Favorites"));
  const auto id =
      TabIdentity::GetId(browser()->GetTabStripModel()->GetActiveWebContents());
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* pinned = NamedView(view, u"Pinned tabs and folders");
    return pinned && FirstRow(pinned) &&
           !FirstRow(NamedView(view, u"Temporary tabs"));
  }));
  EXPECT_FALSE(NamedView(view, u"⌘D to pin · Right-click a tab for Favorites"));
  OrganizationModel saved;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &saved,
                               nullptr));
  ASSERT_TRUE(saved.Find(id));
  EXPECT_TRUE(saved.Find(id)->saved);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ClearTemporaryUndoRestoresExactLiveTabs) {
  auto* tabs = browser()->GetTabStripModel();
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Clear Temporary tabs"); }));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(),
                                     GURL("chrome://version/")));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(),
                                     GURL("chrome://about/")));
  ASSERT_EQ(tabs->count(), 3);
  auto* first = tabs->GetWebContentsAt(1);
  auto* second = tabs->GetWebContentsAt(2);
  const auto first_id = TabIdentity::GetId(first);
  const auto second_id = TabIdentity::GetId(second);
  ASSERT_FALSE(first->NeedToFireBeforeUnloadOrUnloadEvents());
  ASSERT_FALSE(second->NeedToFireBeforeUnloadOrUnloadEvents());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return NamedView(view, u"Temporary tabs") &&
           FirstRow(NamedView(view, u"Temporary tabs"));
  }));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN)));
  ASSERT_EQ(tabs->count(), 1);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Undo clear of Temporary tabs"); }));
  auto* undo = NamedView(view, u"Undo clear of Temporary tabs");
  ui::AXActionData activate;
  activate.action = ax::mojom::Action::kDoDefault;
  ASSERT_TRUE(undo->HandleAccessibleAction(activate));
  ASSERT_TRUE(base::test::RunUntil([&] { return tabs->count() == 3; }));
  EXPECT_EQ(tabs->GetWebContentsAt(1), first);
  EXPECT_EQ(tabs->GetWebContentsAt(2), second);
  EXPECT_EQ(TabIdentity::GetId(tabs->GetWebContentsAt(1)), first_id);
  EXPECT_EQ(TabIdentity::GetId(tabs->GetWebContentsAt(2)), second_id);
  EXPECT_EQ(tabs->GetActiveWebContents(), second);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ClearTemporaryKeepsWindowOpenAndUndoesNewTabs) {
  auto* tabs = browser()->GetTabStripModel();
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_EQ(tabs->count(), 2);
  auto* first = tabs->GetWebContentsAt(0);
  auto* second = tabs->GetWebContentsAt(1);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Clear Temporary tabs"); }));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN)));
  ASSERT_EQ(tabs->count(), 1);
  EXPECT_NE(first, tabs->GetActiveWebContents());
  EXPECT_NE(second, tabs->GetActiveWebContents());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Undo clear of Temporary tabs"); }));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN)));
  ASSERT_TRUE(base::test::RunUntil([&] { return tabs->count() == 2; }));
  EXPECT_EQ(tabs->GetWebContentsAt(0), first);
  EXPECT_EQ(tabs->GetWebContentsAt(1), second);
  EXPECT_EQ(tabs->GetActiveWebContents(), second);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ClearIncludesLiveTabBeforeSidebarRefresh) {
  auto* strip = browser()->GetTabStripModel();
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* original = strip->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(original, GURL("chrome://version/")));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Clear Temporary tabs"); }));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  auto* duplicate = chrome::DuplicateTabAt(browser(), 0);
  ASSERT_TRUE(duplicate);
  const auto duplicate_id = TabIdentity::GetId(duplicate);
  ASSERT_NE(TabIdentity::GetId(original), duplicate_id);
  ASSERT_EQ(GURL("chrome://version/"), duplicate->GetLastCommittedURL());
  ASSERT_EQ(2, strip->count());
  ASSERT_EQ(duplicate, strip->GetActiveWebContents());
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN)));
  ASSERT_EQ(1, strip->count());
  EXPECT_EQ(original, strip->GetActiveWebContents());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Undo clear of Temporary tabs"); }));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN)));
  EXPECT_EQ(2, strip->count());
  EXPECT_EQ(duplicate, strip->GetWebContentsAt(1));
  EXPECT_EQ(duplicate, strip->GetActiveWebContents());
  // Clear again immediately after Undo, then exercise ordinary recovery once
  // this unregistered live identity's exact in-memory Undo has expired.
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN)));
  ASSERT_EQ(1, strip->count());
  auto* history =
      TabRestoreServiceFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(history);
  ASSERT_FALSE(history->entries().empty());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Undo clear of Temporary tabs"); }));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Clear Temporary tabs"); }));
  chrome::RestoreTab(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return strip->count() == 2; }));
  EXPECT_EQ(original, strip->GetWebContentsAt(0));
  auto* restored = strip->GetActiveWebContents();
  EXPECT_EQ(duplicate_id, TabIdentity::GetId(restored));
  ASSERT_TRUE(content::WaitForLoadStop(restored));
  EXPECT_EQ(GURL("chrome://version/"), restored->GetLastCommittedURL());
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ClearIncludesTransferredTabBeforeSidebarRefresh) {
  auto* strip = browser()->GetTabStripModel();
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Clear Temporary tabs"); }));
  auto* pinned = strip->GetActiveWebContents();
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  OrganizationModel initial;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &initial,
                               nullptr));
  const auto* saved = initial.Find(TabIdentity::GetId(pinned));
  ASSERT_TRUE(saved);
  ASSERT_TRUE(saved->saved);

  BrowserWindowCreateParams params(browser()->GetProfile(), true);
  params.personal_space_id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  auto* extra = CreateBrowserWindow(std::move(params));
  ASSERT_TRUE(extra);
  ASSERT_TRUE(AddTabAtIndexToBrowser(extra, 0, GURL("about:blank"),
                                     ui::PAGE_TRANSITION_AUTO_TOPLEVEL));
  ASSERT_TRUE(AddTabAtIndexToBrowser(extra, 1, GURL("chrome://version/"),
                                     ui::PAGE_TRANSITION_AUTO_TOPLEVEL));
  auto* source_strip = extra->GetTabStripModel();
  auto* moved = source_strip->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(moved, GURL("chrome://version/")));
  ASSERT_FALSE(moved->NeedToFireBeforeUnloadOrUnloadEvents());
  ASSERT_FALSE(initial.Find(TabIdentity::GetId(moved)));
  ASSERT_EQ(moved, source_strip->GetWebContentsAt(1));
  strip->InsertDetachedTabAt(1, source_strip->DetachTabAtForInsertion(1),
                             ADD_ACTIVE);
  ASSERT_EQ(2, strip->count());
  ASSERT_EQ(moved, strip->GetActiveWebContents());
  // Invoke the real command before its queued sidebar reconciliation runs.
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN)));
  ASSERT_EQ(1, strip->count());
  EXPECT_EQ(pinned, strip->GetActiveWebContents());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Undo clear of Temporary tabs"); }));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN)));
  EXPECT_EQ(2, strip->count());
  EXPECT_EQ(moved, strip->GetWebContentsAt(1));
  EXPECT_EQ(moved, strip->GetActiveWebContents());
  EXPECT_EQ(GURL("chrome://version/"), moved->GetLastCommittedURL());
  CloseBrowserSynchronously(extra);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ClearTemporaryRefusesUnloadSensitivePage) {
  auto* tabs = browser()->GetTabStripModel();
  ASSERT_EQ(tabs->count(), 1);
  auto* protected_page = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(),
                                     GURL("chrome://settings/")));
  ASSERT_TRUE(
      tabs->GetActiveWebContents()->NeedToFireBeforeUnloadOrUnloadEvents());
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Clear Temporary tabs"); }));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN)));
  EXPECT_EQ(tabs->count(), 1);
  EXPECT_EQ(tabs->GetActiveWebContents(), protected_page);
  EXPECT_TRUE(NamedView(view, u"Some pages need to be closed individually."));
  EXPECT_FALSE(NamedView(view, u"Undo clear of Temporary tabs"));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       UndoClearKeepsReplacementTabWhenUserNavigates) {
  auto* tabs = browser()->GetTabStripModel();
  auto* original = tabs->GetActiveWebContents();
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Clear Temporary tabs"); }));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN)));
  ASSERT_EQ(tabs->count(), 1);
  auto* replacement = tabs->GetActiveWebContents();
  ASSERT_NE(replacement, original);
  ASSERT_TRUE(content::NavigateToURL(replacement, GURL("chrome://version/")));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN)));
  ASSERT_EQ(tabs->count(), 2);
  EXPECT_EQ(tabs->GetWebContentsAt(0), original);
  EXPECT_EQ(tabs->GetWebContentsAt(1), replacement);
  EXPECT_EQ(replacement->GetLastCommittedURL(), GURL("chrome://version/"));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ClearTemporaryExpiresIntoChromiumHistory) {
  auto* tabs = browser()->GetTabStripModel();
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(),
                                     GURL("chrome://version/")));
  ASSERT_EQ(tabs->count(), 2);
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_K, ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN)));
  ASSERT_EQ(tabs->count(), 1);
  auto* history =
      TabRestoreServiceFactory::GetForProfile(browser()->GetProfile());
  ASSERT_TRUE(history);
  ASSERT_FALSE(history->entries().empty());
  const SessionID entry_id = history->entries().front()->id;
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Clear Temporary tabs"); }));
  ASSERT_EQ(tabs->count(), 1);
  auto restored = history->RestoreEntryById(
      BrowserLiveTabContext::From(browser()), entry_id,
      WindowOpenDisposition::kNewForegroundTab);
  ASSERT_TRUE(restored);
  ASSERT_EQ(tabs->count(), 2);
  EXPECT_EQ(tabs->GetActiveWebContents()->GetLastCommittedURL(),
            GURL("chrome://version/"));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       SidebarNumberShortcutsFollowVisibleOrder) {
  auto* tabs = browser()->GetTabStripModel();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* pinned = NamedView(view, u"Pinned tabs and folders");
    return pinned && FirstRow(pinned);
  }));
  tabs->ActivateTabAt(0);
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_1, ui::EF_PLATFORM_ACCELERATOR)));
  EXPECT_EQ(tabs->active_index(), 2);
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_2, ui::EF_PLATFORM_ACCELERATOR)));
  EXPECT_EQ(tabs->active_index(), 0);
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_9, ui::EF_PLATFORM_ACCELERATOR)));
  EXPECT_EQ(tabs->active_index(), 1);
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_NUMPAD1, ui::EF_PLATFORM_ACCELERATOR)));
  EXPECT_EQ(tabs->active_index(), 2);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       RecentTabShortcutUsesCurrentSpaceHistory) {
  auto* tabs = browser()->GetTabStripModel();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  tabs->ActivateTabAt(0);
  tabs->ActivateTabAt(1);
  tabs->ActivateTabAt(2);
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_TAB, ui::EF_CONTROL_DOWN)));
  EXPECT_EQ(tabs->active_index(), 1);
  ASSERT_TRUE(RecentSwitcherWidget(browser()));
  EXPECT_TRUE(RecentSwitcherWidget(browser())->IsVisible());
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_TAB, ui::EF_CONTROL_DOWN)));
  EXPECT_EQ(tabs->active_index(), 0);
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_TAB, ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN)));
  EXPECT_EQ(tabs->active_index(), 1);
  base::RunLoop pause;
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, pause.QuitClosure(), base::Milliseconds(800));
  pause.Run();
  EXPECT_FALSE(RecentSwitcherWidget(browser()));
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_TAB, ui::EF_CONTROL_DOWN)));
  EXPECT_EQ(tabs->active_index(), 2);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, LongSidebarReachesTemporaryTabs) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* add = NamedView(view, u"New folder in Pinned");
  ASSERT_TRUE(add);
  ui::AXActionData activate;
  activate.action = ax::mojom::Action::kDoDefault;
  for (int i = 0; i < 28; ++i) {
    ASSERT_TRUE(add->HandleAccessibleAction(activate));
    base::RunLoop().RunUntilIdle();
    auto* field = views::AsViewClass<views::Textfield>(
        view->GetFocusManager()->GetFocusedView());
    ASSERT_TRUE(field) << i;
    auto* row = views::AsViewClass<OrganizationRow>(field->parent());
    ASSERT_TRUE(row);
    row->HandleKeyEvent(field, ui::KeyEvent(ui::EventType::kKeyPressed,
                                            ui::VKEY_ESCAPE, ui::EF_NONE));
    base::RunLoop().RunUntilIdle();
  }
  view->DeprecatedLayoutImmediately();
  auto* temporary = NamedView(view, u"Temporary tabs");
  ASSERT_TRUE(temporary);
  views::ScrollView* scroll = nullptr;
  for (auto* v = temporary; v && !scroll; v = v->parent())
    scroll = views::AsViewClass<views::ScrollView>(v);
  ASSERT_TRUE(scroll);
  auto* new_tab = NamedView(view, u"＋ New tab");
  ASSERT_TRUE(new_tab);
  EXPECT_FALSE(new_tab->GetVisibleBounds().IsEmpty());
  auto* downloads = NamedView(new_tab->parent(), u"Downloads");
  ASSERT_TRUE(downloads);
  EXPECT_FALSE(downloads->GetVisibleBounds().IsEmpty());
  const auto download_bounds = downloads->GetBoundsInScreen();
  EXPECT_GT(scroll->contents()->height(), scroll->height());
  scroll->ScrollToPosition(scroll->vertical_scroll_bar(), 0);
  EXPECT_TRUE(temporary->GetVisibleBounds().IsEmpty());
  for (int i = 0; i < 30; ++i) {
    scroll->OnMouseWheel(ui::MouseWheelEvent(
        gfx::Vector2d(0, -120), gfx::PointF(20, 20), gfx::PointF(20, 20),
        base::TimeTicks::Now(), ui::EF_NONE, ui::EF_NONE));
  }
  base::RunLoop().RunUntilIdle();
  EXPECT_GT(scroll->GetVisibleRect().y(), 0);
  EXPECT_FALSE(temporary->GetVisibleBounds().IsEmpty());
  EXPECT_FALSE(new_tab->GetVisibleBounds().IsEmpty());
  EXPECT_EQ(download_bounds, downloads->GetBoundsInScreen());
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       NewFoldersGetDistinctDefaultNames) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* button = NamedView(view, u"New folder in Pinned");
  ASSERT_TRUE(button);
  ui::AXActionData activate;
  activate.action = ax::mojom::Action::kDoDefault;
  ASSERT_TRUE(button->HandleAccessibleAction(activate));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Rename New folder"); }));
  auto* first = views::AsViewClass<views::Textfield>(
      NamedView(view, u"Rename New folder"));
  ASSERT_TRUE(first);
  EXPECT_TRUE(first->HasFocus());
  EXPECT_EQ(first->GetText().size(), first->GetSelectedRange().length());
  auto* first_row = views::AsViewClass<OrganizationRow>(first->parent());
  ASSERT_TRUE(first_row);
  first_row->HandleKeyEvent(first, ui::KeyEvent(ui::EventType::kKeyPressed,
                                                ui::VKEY_ESCAPE, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"New folder"); }));
  ASSERT_TRUE(button->HandleAccessibleAction(activate));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Rename New folder 2"); }));
  auto* second = views::AsViewClass<views::Textfield>(
      NamedView(view, u"Rename New folder 2"));
  ASSERT_TRUE(second);
  EXPECT_TRUE(second->HasFocus());
  auto* second_row = views::AsViewClass<OrganizationRow>(second->parent());
  ASSERT_TRUE(second_row);
  second_row->HandleKeyEvent(second, ui::KeyEvent(ui::EventType::kKeyPressed,
                                                  ui::VKEY_ESCAPE, ui::EF_NONE));
  BrowserSpaceSnapshot snapshot;
  std::string error;
  ASSERT_TRUE(CaptureBrowserSpaceSnapshot(browser(), &snapshot, &error)) << error;
  ASSERT_EQ(2u, snapshot.folders.size());
  EXPECT_EQ("New folder", snapshot.folders[0].name);
  EXPECT_EQ("New folder 2", snapshot.folders[1].name);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       NativeRecentTabCommandUsesSidebarHistory) {
  auto* tabs = browser()->GetTabStripModel();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  tabs->ActivateTabAt(0);
  tabs->ActivateTabAt(1);
  tabs->ActivateTabAt(2);
  auto* commands = chrome::BrowserCommandController::From(browser());
  ASSERT_TRUE(commands);
  ASSERT_EQ(tabs->active_index(), 2);
  EXPECT_TRUE(commands->ExecuteCommand(IDC_CYCLE_TO_NEXT_TAB));
  EXPECT_EQ(tabs->active_index(), 1);
  commands->ExecuteCommand(IDC_CYCLE_TO_NEXT_TAB);
  EXPECT_EQ(tabs->active_index(), 0);
  commands->ExecuteCommand(IDC_CYCLE_TO_PREV_TAB);
  EXPECT_EQ(tabs->active_index(), 1);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       RecentTabDispatcherReachesSidebar) {
  auto* tabs = browser()->GetTabStripModel();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  tabs->ActivateTabAt(0);
  tabs->ActivateTabAt(1);
  tabs->ActivateTabAt(2);
  ASSERT_TRUE(CycleRecentTabIfRegistered(browser(), false));
  EXPECT_EQ(tabs->active_index(), 1);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       RecentTabShortcutDoesNotEnterSharedAccountSpace) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  WorkspaceController::Get().Create(browser(), "Research", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && VisibleSpace() != browser();
  }));
  auto* research = VisibleSpace();
  ASSERT_EQ(research->GetProfile(), browser()->GetProfile());
  auto* view = BrowserView::GetBrowserViewForBrowser(research);
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_TAB, ui::EF_CONTROL_DOWN)));
  EXPECT_EQ(VisibleSpace(), research);
  EXPECT_EQ(research->GetTabStripModel()->active_index(), 0);
  auto* commands = chrome::BrowserCommandController::From(research);
  ASSERT_TRUE(commands);
  EXPECT_TRUE(commands->ExecuteCommand(IDC_CYCLE_TO_NEXT_TAB));
  EXPECT_EQ(VisibleSpace(), research);
  EXPECT_EQ(research->GetTabStripModel()->active_index(), 0);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, SidebarDownloadsReusesManager) {
  auto* tabs = browser()->GetTabStripModel();
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* new_tab = NamedView(view, u"＋ New tab");
  ASSERT_TRUE(new_tab);
  auto* downloads = NamedView(new_tab->parent(), u"Downloads");
  ASSERT_TRUE(downloads);
  auto* original = tabs->GetActiveWebContents();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("chrome://version/")));
  const int count = tabs->count();
  ui::AXActionData activate;
  activate.action = ax::mojom::Action::kDoDefault;
  ASSERT_TRUE(downloads->HandleAccessibleAction(activate));
  ASSERT_TRUE(base::test::RunUntil([&] { return tabs->count() == count + 1; }));
  auto* manager = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(manager));
  EXPECT_EQ(GURL("chrome://downloads/"), manager->GetLastCommittedURL());
  EXPECT_EQ(browser()->GetProfile(), manager->GetBrowserContext());
  tabs->ActivateTabAt(tabs->GetIndexOfWebContents(original));
  ASSERT_TRUE(downloads->HandleAccessibleAction(activate));
  EXPECT_EQ(manager, tabs->GetActiveWebContents());
  EXPECT_EQ(count + 1, tabs->count());
  EXPECT_EQ(GURL("chrome://version/"), original->GetLastCommittedURL());
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, SidebarNewTabFocusesAddress) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* button = NamedView(view, u"＋ New tab");
  ASSERT_TRUE(button);
  const int before = browser()->GetTabStripModel()->count();
  ui::AXActionData activate;
  activate.action = ax::mojom::Action::kDoDefault;
  ASSERT_TRUE(button->HandleAccessibleAction(activate));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return browser()->GetTabStripModel()->count() == before + 1;
  }));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return ui_test_utils::IsViewFocused(browser(), VIEW_ID_OMNIBOX); }));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       CommandBarQueryUsesChromiumOmnibox) {
  auto* tabs = browser()->GetTabStripModel();
  const int count = tabs->count();
  ASSERT_TRUE(OpenCommandBarQuery(browser(), u"chrome://version"));
  ASSERT_TRUE(base::test::RunUntil([&] { return tabs->count() == count + 1; }));
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  EXPECT_EQ(tabs->GetActiveWebContents()->GetLastCommittedURL(),
            GURL("chrome://version/"));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, NewTabCommandOpensCommandBar) {
  auto* tabs = browser()->GetTabStripModel();
  const int count = tabs->count();
  chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
  EXPECT_EQ(tabs->count(), count);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, CommandBarRunsActionsAndURLs) {
  std::optional<CommandBarAction> selected;
  auto bar = CommandBar::Show(
      browser(), base::BindRepeating(
                     [](std::optional<CommandBarAction>* selected,
                        CommandBarAction action) { *selected = action; },
                     &selected));
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u">new folder");
  bar->SubmitForTesting();
  EXPECT_EQ(selected, CommandBarAction::kNewFolder);
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));

  selected.reset();
  bar = CommandBar::Show(
      browser(), base::BindRepeating(
                     [](std::optional<CommandBarAction>* selected,
                        CommandBarAction action) { *selected = action; },
                     &selected));
  ASSERT_TRUE(bar);
  bar->SubmitForTesting();
  EXPECT_EQ(selected, CommandBarAction::kNewTab);
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));

  const int count = browser()->GetTabStripModel()->count();
  bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"chrome://version");
  bar->SubmitForTesting();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return browser()->GetTabStripModel()->count() == count + 1;
  }));
  EXPECT_EQ(browser()->GetTabStripModel()->GetActiveWebContents()
                ->GetLastCommittedURL(),
            GURL("chrome://version/"));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       CommandBarFindsCurrentSpaceTabByAlias) {
  auto* tabs = browser()->GetTabStripModel();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto* target = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      target, GURL("data:text/html,%3Ctitle%3EProject%20Notes%3C/title%3E")));
  const std::string target_id = TabIdentity::GetId(target);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  const int count = tabs->count();
  ASSERT_NE(tabs->GetActiveWebContents(), target);
  OrganizationModel organization;
  std::string error;
  const auto space = SpaceIdentity::GetId(browser());
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(), space,
                               &organization, &error)) << error;
  ASSERT_TRUE(organization.AdoptTab(target_id, &error)) << error;
  ASSERT_TRUE(organization.Rename(target_id, "Planning Board", &error)) << error;
  const auto folder_id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  ASSERT_TRUE(organization.AddFolder(folder_id, "", "Projects", &error))
      << error;
  ASSERT_TRUE(organization.Move(target_id, folder_id, "", &error)) << error;
  ASSERT_TRUE(WriteOrganization(browser()->GetProfile()->GetPrefs(), space,
                                organization, &error)) << error;

  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"@tabs planning");
  ASSERT_TRUE(NamedView(bar.get(), u"Planning Board · data · Projects"));
  bar->SetQueryForTesting(u"projects");
  ASSERT_TRUE(NamedView(bar.get(), u"Planning Board · data · Projects"));
  bar->SetQueryForTesting(u"planning");
  EXPECT_EQ(tabs->count(), count);
  bar->SubmitForTesting();
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));
  EXPECT_EQ(tabs->GetActiveWebContents(), target);
  EXPECT_EQ(tabs->count(), count);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       CommandBarRanksRecentlyUsedMatchingTabs) {
  auto* tabs = browser()->GetTabStripModel();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto* alpha = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      alpha, GURL("data:text/html,%3Ctitle%3EReport%20Alpha%3C/title%3E")));
  const std::string alpha_id = TabIdentity::GetId(alpha);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto* beta = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      beta, GURL("data:text/html,%3Ctitle%3EReport%20Beta%3C/title%3E")));
  const std::string beta_id = TabIdentity::GetId(beta);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  const int count = tabs->count();
  auto bar = CommandBar::Show(browser(), {}, {beta_id, alpha_id});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"@tabs report");
  ASSERT_TRUE(NamedView(bar.get(), u"Report Alpha · data · Temporary"));
  ASSERT_TRUE(NamedView(bar.get(), u"Report Beta · data · Temporary"));
  bar->SubmitForTesting();
  ASSERT_TRUE(base::test::RunUntil([&] { return !bar; }));
  EXPECT_EQ(beta, tabs->GetActiveWebContents());
  EXPECT_EQ(count, tabs->count());
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       CommandBarDistinguishesPinnedAndTemporaryTabs) {
  auto* tabs = browser()->GetTabStripModel();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto* pinned = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      pinned, GURL("data:text/html,%3Ctitle%3EReport%20Pinned%3C/title%3E")));
  const auto pinned_id = TabIdentity::GetId(pinned);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(content::NavigateToURL(
      tabs->GetActiveWebContents(),
      GURL("data:text/html,%3Ctitle%3EReport%20Temporary%3C/title%3E")));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  OrganizationModel organization;
  std::string error;
  const auto space = SpaceIdentity::GetId(browser());
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(), space,
                               &organization, &error)) << error;
  ASSERT_TRUE(organization.AdoptTab(pinned_id, &error)) << error;
  ASSERT_TRUE(organization.SetSaved(pinned_id, true, &error)) << error;
  ASSERT_TRUE(WriteOrganization(browser()->GetProfile()->GetPrefs(), space,
                                organization, &error)) << error;
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"@tabs report");
  EXPECT_TRUE(NamedView(bar.get(), u"Report Pinned · data · Pinned"));
  EXPECT_TRUE(NamedView(bar.get(), u"Report Temporary · data · Temporary"));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       CommandBarDoesNotFindSharedProfileOtherSpaceTabs) {
  const auto original = SpaceIdentity::GetId(browser());
  WorkspaceController::Get().Create(browser(), "Research", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && VisibleSpace() != browser();
  }));
  auto* research = VisibleSpace();
  ASSERT_EQ(research->GetProfile(), browser()->GetProfile());
  auto* research_tab = research->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      research_tab,
      GURL("data:text/html,%3Ctitle%3EPrivate%20Research%20Tab%3C/title%3E")));
  WorkspaceController::Get().Select(original);
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == browser(); }));
  auto bar = CommandBar::Show(browser(), {});
  ASSERT_TRUE(bar);
  bar->SetQueryForTesting(u"@tabs private research");
  EXPECT_FALSE(NamedView(bar.get(), u"Private Research Tab · data"));
  bar->SetQueryForTesting(u"chrome://version");
  EXPECT_FALSE(NamedView(bar.get(), u"Private Research Tab · data"));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       SnapshotKeepsFolderAndProfileOwnership) {
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !TabIdentity::ExistingId(contents).empty(); }));
  const auto personal_tab = TabIdentity::ExistingId(contents);
  const auto personal_space = SpaceIdentity::GetId(browser());
  OrganizationModel organization;
  std::string error;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               personal_space, &organization, &error))
      << error;
  const auto folder = base::Uuid::GenerateRandomV4().AsLowercaseString();
  ASSERT_TRUE(organization.AddFolder(folder, "", "Read later", &error))
      << error;
  ASSERT_TRUE(organization.AdoptTab(personal_tab, &error)) << error;
  ASSERT_TRUE(organization.Move(personal_tab, folder, "", &error)) << error;
  ASSERT_TRUE(organization.Rename(personal_tab, "My reading list", &error))
      << error;
  ASSERT_TRUE(WriteOrganization(browser()->GetProfile()->GetPrefs(),
                                personal_space, organization, &error))
      << error;

  BrowserSpaceSnapshot personal;
  ASSERT_TRUE(CaptureBrowserSpaceSnapshot(browser(), &personal, &error))
      << error;
  EXPECT_EQ(personal_space, personal.space_id);
  ASSERT_EQ(1u, personal.folders.size());
  EXPECT_EQ(folder, personal.folders[0].id);
  EXPECT_EQ("Read later", personal.folders[0].name);
  ASSERT_EQ(1u, personal.tabs.size());
  EXPECT_EQ(personal_tab, personal.tabs[0].id);
  EXPECT_EQ("My reading list", personal.tabs[0].title);
  EXPECT_EQ(folder, personal.tabs[0].folder_id);
  EXPECT_TRUE(personal.tabs[0].saved);
  EXPECT_TRUE(personal.tabs[0].active);

  auto* incognito = CreateIncognitoBrowser();
  BrowserSpaceSnapshot rejected;
  rejected.space_name = "untouched";
  EXPECT_FALSE(CaptureBrowserSpaceSnapshot(incognito, &rejected, &error));
  EXPECT_EQ("untouched", rejected.space_name);
  CloseBrowserSynchronously(incognito);

  WorkspaceController::Get().Create(browser(), "Work", true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && VisibleSpace() != browser();
  }));
  auto* work_browser = VisibleSpace();
  EXPECT_NE(browser()->GetProfile(), work_browser->GetProfile());
  BrowserSpaceSnapshot work;
  ASSERT_TRUE(base::test::RunUntil([&] {
    return CaptureBrowserSpaceSnapshot(work_browser, &work, &error);
  })) << error;
  EXPECT_NE(personal.space_id, work.space_id);
  EXPECT_EQ("Work", work.space_name);
  for (const auto& tab : work.tabs)
    EXPECT_NE(personal_tab, tab.id);
  EXPECT_TRUE(work.folders.empty());

  auto* work_view = BrowserView::GetBrowserViewForBrowser(work_browser);
  auto* new_folder = NamedView(work_view, u"New folder in Pinned");
  ASSERT_TRUE(new_folder);
  ui::AXActionData activate;
  activate.action = ax::mojom::Action::kDoDefault;
  ASSERT_TRUE(new_folder->HandleAccessibleAction(activate));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(work_view, u"Rename New folder"); }));
  auto* field = views::AsViewClass<views::Textfield>(
      NamedView(work_view, u"Rename New folder"));
  ASSERT_TRUE(field);
  auto* folder_row = views::AsViewClass<OrganizationRow>(field->parent());
  ASSERT_TRUE(folder_row);
  field->SetText(u"Team");
  folder_row->HandleKeyEvent(field, ui::KeyEvent(ui::EventType::kKeyPressed,
                                                ui::VKEY_RETURN, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(work_view, u"Team"); }));
  ASSERT_TRUE(CaptureBrowserSpaceSnapshot(work_browser, &work, &error))
      << error;
  ASSERT_EQ(1u, work.folders.size());
  const auto work_folder = work.folders[0].id;
  WorkspaceController::Get().Create(work_browser, "Research", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && VisibleSpace() != work_browser;
  }));
  auto* research_browser = VisibleSpace();
  EXPECT_EQ(work_browser->GetProfile(), research_browser->GetProfile());
  BrowserSpaceSnapshot research;
  ASSERT_TRUE(base::test::RunUntil([&] {
    return CaptureBrowserSpaceSnapshot(research_browser, &research, &error);
  })) << error;
  EXPECT_NE(work.space_id, research.space_id);
  EXPECT_TRUE(research.folders.empty());
  ASSERT_TRUE(CaptureBrowserSpaceSnapshot(work_browser, &work, &error))
      << error;
  ASSERT_EQ(1u, work.folders.size());
  EXPECT_EQ(work_folder, work.folders[0].id);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       BookmarkSearchUsesOwningProfile) {
  auto* personal_model = BookmarkModelFactory::GetForBrowserContext(
      browser()->GetProfile());
  ASSERT_TRUE(personal_model);
  ASSERT_TRUE(base::test::RunUntil([&] { return personal_model->loaded(); }));
  personal_model->AddURL(personal_model->other_node(), 0,
                         u"Personal dandelionsnapshot",
                         GURL("https://personal.example/notes"));

  std::vector<SnapshotBookmark> matches;
  std::string error;
  ASSERT_TRUE(SearchBrowserBookmarks(browser(), u"dandelionsnapshot", 5,
                                     &matches, &error))
      << error;
  ASSERT_EQ(1u, matches.size());
  EXPECT_EQ("https://personal.example/notes", matches[0].url);
  EXPECT_FALSE(SearchBrowserBookmarks(browser(), u"", 5, &matches, &error));
  EXPECT_EQ(1u, matches.size());  // A rejected query leaves prior data intact.

  WorkspaceController::Get().Create(browser(), "Work", true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && VisibleSpace() != browser();
  }));
  auto* work_browser = VisibleSpace();
  auto* work_model = BookmarkModelFactory::GetForBrowserContext(
      work_browser->GetProfile());
  ASSERT_TRUE(work_model);
  ASSERT_TRUE(base::test::RunUntil([&] { return work_model->loaded(); }));
  ASSERT_TRUE(SearchBrowserBookmarks(work_browser, u"dandelionsnapshot", 5,
                                     &matches, &error))
      << error;
  EXPECT_TRUE(matches.empty());
  work_model->AddURL(work_model->other_node(), 0,
                     u"Work dandelionsnapshot",
                     GURL("https://work.example/notes"));
  ASSERT_TRUE(SearchBrowserBookmarks(work_browser, u"dandelionsnapshot", 5,
                                     &matches, &error))
      << error;
  ASSERT_EQ(1u, matches.size());
  EXPECT_EQ("https://work.example/notes", matches[0].url);

  WorkspaceController::Get().Create(work_browser, "Research", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && VisibleSpace() != work_browser;
  }));
  auto* research_browser = VisibleSpace();
  EXPECT_EQ(work_browser->GetProfile(), research_browser->GetProfile());
  ASSERT_TRUE(SearchBrowserBookmarks(research_browser,
                                     u"dandelionsnapshot", 5, &matches,
                                     &error))
      << error;
  ASSERT_EQ(1u, matches.size());
  EXPECT_EQ("https://work.example/notes", matches[0].url);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ActivePageTextIsBoundedToSelectedWebPage) {
  embedded_test_server()->ServeFilesFromSourceDirectory(
      "personal/tests/fixtures");
  ASSERT_TRUE(embedded_test_server()->Start());
  const auto url = embedded_test_server()->GetURL("/model_page.html");
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(contents, url));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !TabIdentity::ExistingId(contents).empty(); }));

  base::test::TestFuture<PageTextResult> future;
  CaptureActivePageText(browser(), future.GetCallback());
  ASSERT_TRUE(future.Wait());
  const auto result = future.Take();
  ASSERT_TRUE(result.page.has_value()) << result.error;
  EXPECT_EQ(TabIdentity::ExistingId(contents), result.page->tab_id);
  EXPECT_EQ(url.spec(), result.page->url);
  EXPECT_NE(std::string::npos, result.page->text.find("Model page ready"));
  EXPECT_NE(std::string::npos,
            result.page->text.find("Only this selected page"));
  EXPECT_EQ(std::string::npos,
            result.page->text.find("private-secret-sentinel"));
  EXPECT_FALSE(result.page->truncated);

  EXPECT_EQ(true, content::EvalJs(
                      contents,
                      "document.body.textContent = 'x'.repeat(20000); true"));
  base::test::TestFuture<PageTextResult> large;
  CaptureActivePageText(browser(), large.GetCallback());
  ASSERT_TRUE(large.Wait());
  ASSERT_TRUE(large.Get().page.has_value()) << large.Get().error;
  EXPECT_LE(large.Get().page->text.size(), 16u * 1024u);
  EXPECT_TRUE(large.Get().page->truncated);

  ASSERT_TRUE(content::NavigateToURL(contents, GURL("chrome://settings/")));
  base::test::TestFuture<PageTextResult> rejected;
  CaptureActivePageText(browser(), rejected.GetCallback());
  ASSERT_TRUE(rejected.Wait());
  EXPECT_FALSE(rejected.Get().page.has_value());
}

IN_PROC_BROWSER_TEST_F(ModelSnapshotBrowserTest,
                       ActivePageTextIncludesDynamicAndEmbeddedContent) {
  embedded_test_server()->ServeFilesFromSourceDirectory(
      "personal/tests/fixtures");
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  const auto host_url =
      embedded_test_server()->GetURL("a.test", "/model_frame_host.html");
  ASSERT_TRUE(content::NavigateToURL(contents, host_url));
  ASSERT_TRUE(
      content::ExecJs(contents, "document.body.append('Dynamic page context');"));
  ASSERT_TRUE(content::NavigateIframeToURL(
      contents, "child",
      embedded_test_server()->GetURL("b.test", "/model_frame.html")));

  base::test::TestFuture<PageTextResult> future;
  CaptureActivePageText(browser(), future.GetCallback());
  ASSERT_TRUE(future.Wait());
  const auto result = future.Take();
  ASSERT_TRUE(result.page.has_value()) << result.error;
  EXPECT_NE(std::string::npos, result.page->text.find("Main page context"));
  EXPECT_NE(std::string::npos, result.page->text.find("Dynamic page context"));
  EXPECT_NE(std::string::npos,
            result.page->text.find("Embedded cross-origin context"));
}

IN_PROC_BROWSER_TEST_F(ModelSnapshotBrowserTest,
                       ModelGrantScopesSpaceAndRevocation) {
  embedded_test_server()->ServeFilesFromSourceDirectory(
      "personal/tests/fixtures");
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      contents, embedded_test_server()->GetURL("/model_page.html")));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !TabIdentity::ExistingId(contents).empty(); }));

  auto* personal_bookmarks = BookmarkModelFactory::GetForBrowserContext(
      browser()->GetProfile());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return personal_bookmarks->loaded(); }));
  personal_bookmarks->AddURL(personal_bookmarks->other_node(), 0,
                             u"Grant scope bookmark",
                             GURL("https://personal.example/grant"));

  std::string error;
  auto grant = ModelQueryGrant::Create(
      browser(), "Local Codex", {.space_metadata = true,
                                  .bookmarks = true,
                                  .selected_page = true},
      &error);
  ASSERT_TRUE(grant) << error;
  BrowserSpaceSnapshot snapshot;
  ASSERT_TRUE(grant->ReadSpace(browser(), &snapshot, &error)) << error;
  EXPECT_EQ(SpaceIdentity::GetId(browser()), snapshot.space_id);
  std::vector<SnapshotBookmark> bookmarks;
  ASSERT_TRUE(grant->SearchBookmarks(browser(), u"Grant scope", 5,
                                     &bookmarks, &error)) << error;
  ASSERT_EQ(1u, bookmarks.size());
  base::test::TestFuture<PageTextResult> page;
  grant->ReadSelectedPage(browser(), page.GetCallback());
  ASSERT_TRUE(page.Wait());
  ASSERT_TRUE(page.Get().page.has_value()) << page.Get().error;

  WorkspaceController::Get().Create(browser(), "Work", true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && VisibleSpace() != browser();
  }));
  auto* work = VisibleSpace();
  EXPECT_FALSE(grant->ReadSpace(work, &snapshot, &error));
  EXPECT_FALSE(grant->SearchBookmarks(work, u"Grant scope", 5,
                                     &bookmarks, &error));
  base::test::TestFuture<PageTextResult> wrong_page;
  grant->ReadSelectedPage(work, wrong_page.GetCallback());
  ASSERT_TRUE(wrong_page.Wait());
  EXPECT_FALSE(wrong_page.Get().page.has_value());

  auto work_grant = ModelQueryGrant::Create(
      work, "Local Claude", {.space_metadata = true, .bookmarks = true},
      &error);
  ASSERT_TRUE(work_grant) << error;
  WorkspaceController::Get().Create(work, "Research", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && VisibleSpace() != work;
  }));
  auto* research = VisibleSpace();
  ASSERT_EQ(work->GetProfile(), research->GetProfile());
  EXPECT_FALSE(work_grant->ReadSpace(research, &snapshot, &error));
  EXPECT_FALSE(work_grant->SearchBookmarks(research, u"Grant scope", 5,
                                           &bookmarks, &error));
  EXPECT_FALSE(work_grant->ReadSpace(browser(), &snapshot, &error));

  EXPECT_TRUE(grant->ReadSpace(browser(), &snapshot, &error));
  grant->Revoke();
  EXPECT_FALSE(grant->ReadSpace(browser(), &snapshot, &error));
  EXPECT_FALSE(grant->SearchBookmarks(browser(), u"Grant scope", 5,
                                       &bookmarks, &error));
  base::test::TestFuture<PageTextResult> revoked_page;
  grant->ReadSelectedPage(browser(), revoked_page.GetCallback());
  ASSERT_TRUE(revoked_page.Wait());
  EXPECT_FALSE(revoked_page.Get().page.has_value());
}

IN_PROC_BROWSER_TEST_F(ModelSnapshotBrowserTest,
                       ModelGrantPinsDocumentAndRejectsPrivateWindow) {
  embedded_test_server()->ServeFilesFromSourceDirectory(
      "personal/tests/fixtures");
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  const auto url = embedded_test_server()->GetURL("/model_page.html");
  ASSERT_TRUE(content::NavigateToURL(contents, url));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !TabIdentity::ExistingId(contents).empty(); }));

  std::string error;
  EXPECT_FALSE(ModelQueryGrant::Create(browser(), "Nobody", {}, &error));
  EXPECT_FALSE(ModelQueryGrant::Create(
      browser(), "  ", {.space_metadata = true}, &error));
  EXPECT_FALSE(ModelQueryGrant::Create(
      browser(), "Other\nclient", {.space_metadata = true}, &error));
  auto* incognito = CreateIncognitoBrowser();
  EXPECT_FALSE(ModelQueryGrant::Create(
      incognito, "Nobody", {.space_metadata = true}, &error));
  CloseBrowserSynchronously(incognito);

  auto grant = ModelQueryGrant::Create(
      browser(), "Local Codex", {.selected_page = true}, &error);
  ASSERT_TRUE(grant) << error;
  ASSERT_TRUE(grant->CanReadSelectedPage(browser()));
  EXPECT_FALSE(grant->ReadSpace(browser(), nullptr, &error));
  std::vector<SnapshotBookmark> bookmarks;
  EXPECT_FALSE(grant->SearchBookmarks(browser(), u"anything", 5,
                                       &bookmarks, &error));

  ASSERT_TRUE(content::NavigateToURL(
      contents, embedded_test_server()->GetURL("/model_frame.html")));
  EXPECT_FALSE(grant->CanReadSelectedPage(browser()));
  ASSERT_TRUE(content::NavigateToURL(contents, url));
  EXPECT_FALSE(grant->CanReadSelectedPage(browser()));
  base::test::TestFuture<PageTextResult> changed;
  grant->ReadSelectedPage(browser(), changed.GetCallback());
  ASSERT_TRUE(changed.Wait());
  EXPECT_FALSE(changed.Get().page.has_value());

  auto fresh = ModelQueryGrant::Create(
      browser(), "Local Codex", {.selected_page = true}, &error);
  ASSERT_TRUE(fresh) << error;
  base::test::TestFuture<PageTextResult> revoked_during_capture;
  fresh->ReadSelectedPage(browser(), revoked_during_capture.GetCallback());
  fresh->Revoke();
  ASSERT_TRUE(revoked_during_capture.Wait());
  EXPECT_FALSE(revoked_during_capture.Get().page.has_value());
}

IN_PROC_BROWSER_TEST_F(ModelSnapshotBrowserTest,
                       ModelGrantCannotReviveAfterHistoryBack) {
  embedded_test_server()->ServeFilesFromSourceDirectory(
      "personal/tests/fixtures");
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  const auto original = embedded_test_server()->GetURL("/model_page.html");
  ASSERT_TRUE(content::NavigateToURL(contents, original));
  std::string error;
  auto grant = ModelQueryGrant::Create(
      browser(), "Local QA", {.space_metadata = true, .selected_page = true},
      &error);
  ASSERT_TRUE(grant) << error;
  ASSERT_TRUE(grant->CanReadSelectedPage(browser()));
  ASSERT_TRUE(content::NavigateToURL(
      contents, embedded_test_server()->GetURL("/model_frame.html")));
  EXPECT_FALSE(grant->CanReadSelectedPage(browser()));
  ASSERT_TRUE(content::HistoryGoBack(contents));
  ASSERT_EQ(contents->GetLastCommittedURL(), original);
  EXPECT_FALSE(grant->CanReadSelectedPage(browser()))
      << "Returning through a reused history entry must not revive a grant";
  base::test::TestFuture<PageTextResult> expired;
  grant->ReadSelectedPage(browser(), expired.GetCallback());
  ASSERT_TRUE(expired.Wait());
  EXPECT_FALSE(expired.Get().page);
  BrowserSpaceSnapshot snapshot;
  EXPECT_TRUE(grant->ReadSpace(browser(), &snapshot, &error))
      << "Document expiry must not revoke independently granted metadata";
}
IN_PROC_BROWSER_TEST_F(ModelSnapshotBrowserTest,
                       ModelGrantCannotSurviveSameUrlReload) {
  embedded_test_server()->ServeFilesFromSourceDirectory(
      "personal/tests/fixtures");
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  const auto original = embedded_test_server()->GetURL("/model_page.html");
  ASSERT_TRUE(content::NavigateToURL(contents, original));
  std::string error;
  auto grant = ModelQueryGrant::Create(browser(), "Local QA",
                                       {.selected_page = true}, &error);
  ASSERT_TRUE(grant) << error;
  ASSERT_TRUE(grant->CanReadSelectedPage(browser()));
  ASSERT_TRUE(content::ExecJs(
      contents, "document.body.appendChild(document.createElement('p'))"));
  EXPECT_TRUE(grant->CanReadSelectedPage(browser()))
      << "Ordinary DOM updates retain the selected document";
  content::TestNavigationObserver reloaded(contents);
  contents->GetController().Reload(content::ReloadType::NORMAL, false);
  reloaded.Wait();
  ASSERT_EQ(contents->GetLastCommittedURL(), original);
  EXPECT_FALSE(grant->CanReadSelectedPage(browser()))
      << "A reloaded document requires a fresh selected-page grant";
  auto fresh = ModelQueryGrant::Create(browser(), "Local QA",
                                       {.selected_page = true}, &error);
  ASSERT_TRUE(fresh) << error;
  EXPECT_TRUE(fresh->CanReadSelectedPage(browser()));
  base::test::TestFuture<PageTextResult> current;
  fresh->ReadSelectedPage(browser(), current.GetCallback());
  ASSERT_TRUE(current.Wait());
  EXPECT_TRUE(current.Get().page);
}

IN_PROC_BROWSER_TEST_F(ModelSnapshotBrowserTest,
                       PageReadScopeDoesNotOwnClosedContents) {
  auto* tabs = browser()->GetTabStripModel();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto scope = std::make_unique<PageReadScope>(tabs->GetActiveWebContents());
  ASSERT_TRUE(scope->unchanged());
  tabs->CloseWebContentsAt(tabs->active_index(),
                           TabCloseTypes::CLOSE_USER_GESTURE);
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(scope->unchanged());
  EXPECT_EQ(tabs->count(), 1);
}

IN_PROC_BROWSER_TEST_F(ModelSnapshotBrowserTest,
                       OversizedSpaceDoesNotReturnPartialSnapshot) {
  const auto space_id = SpaceIdentity::GetId(browser());
  std::string error;
  OrganizationModel organization;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(), space_id,
                               &organization, &error)) << error;
  for (int i = 0; i < 257; ++i) {
    ASSERT_TRUE(organization.AddFolder(
        base::Uuid::GenerateRandomV4().AsLowercaseString(), "", "Folder",
        &error)) << error;
  }
  ASSERT_TRUE(WriteOrganization(browser()->GetProfile()->GetPrefs(), space_id,
                                organization, &error)) << error;
  BrowserSpaceSnapshot snapshot;
  snapshot.space_name = "unchanged";
  EXPECT_FALSE(CaptureBrowserSpaceSnapshot(browser(), &snapshot, &error));
  EXPECT_EQ("unchanged", snapshot.space_name);
  EXPECT_EQ("This space is too large for one model snapshot.", error);
}

// Inline editing commits the alias to the current space, cancels without a
// write, and remains safe when the rows rebuild after the edit callback.
IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, InlineOrganizationRename) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return FirstRow(view); }));
  auto* row = FirstRow(view);
  ASSERT_TRUE(row->button()->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_F2, ui::EF_NONE)));
  auto* field =
      views::AsViewClass<views::Textfield>(NamedView(row, u"Rename New Tab"));
  // The initial tab title can vary with the upstream New Tab document.
  if (!field)
    for (auto child : row->children())
      if (auto* candidate = views::AsViewClass<views::Textfield>(child))
        field = candidate;
  ASSERT_TRUE(field);
  field->SetText(u"Inbox");
  row->HandleKeyEvent(field, ui::KeyEvent(ui::EventType::kKeyPressed,
                                          ui::VKEY_RETURN, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil([&] { return NamedView(view, u"Inbox"); }));
  OrganizationModel saved;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &saved,
                               nullptr));
  const auto id =
      TabIdentity::GetId(browser()->GetTabStripModel()->GetActiveWebContents());
  ASSERT_TRUE(saved.Find(id));
  EXPECT_EQ(saved.Find(id)->title, "Inbox");
  row = FirstRow(view);
  row->button()->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_F2, ui::EF_NONE));
  field = views::AsViewClass<views::Textfield>(NamedView(row, u"Rename Inbox"));
  ASSERT_TRUE(field);
  field->SetText(u"Discard this edit");
  row->HandleKeyEvent(field, ui::KeyEvent(ui::EventType::kKeyPressed,
                                          ui::VKEY_ESCAPE, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil([&] { return NamedView(view, u"Inbox"); }));
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &saved,
                               nullptr));
  EXPECT_EQ(saved.Find(id)->title, "Inbox");
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       OrganizationDropOwnershipAndOrder) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* new_folder = NamedView(view, u"New folder in Pinned");
  ASSERT_TRUE(new_folder);
  ui::AXActionData activate;
  activate.action = ax::mojom::Action::kDoDefault;
  ASSERT_TRUE(new_folder->HandleAccessibleAction(activate));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Rename New folder"); }));
  auto* field = views::AsViewClass<views::Textfield>(
      NamedView(view, u"Rename New folder"));
  ASSERT_TRUE(field);
  auto* folder = views::AsViewClass<OrganizationRow>(field->parent());
  ASSERT_TRUE(folder);
  field->SetText(u"Projects");
  folder->HandleKeyEvent(field, ui::KeyEvent(ui::EventType::kKeyPressed,
                                             ui::VKEY_RETURN, ui::EF_NONE));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return NamedView(view, u"Projects"); }));
  view->DeprecatedLayoutImmediately();
  // A new folder appears in Pinned above the temporary tab. Drag the tab,
  // rather than the folder, into Projects.
  auto* temporary = NamedView(view, u"Temporary tabs");
  ASSERT_TRUE(temporary);
  auto* temporary_row = FirstRow(temporary);
  ASSERT_TRUE(temporary_row);
  auto* source = temporary_row->button();
  ASSERT_TRUE(source->drag_controller());
  ui::OSExchangeData data;
  source->drag_controller()->WriteDragDataForView(source, gfx::Point(10, 10),
                                                  &data);
  EXPECT_FALSE(data.provider().GetDragImage().isNull());
  EXPECT_FALSE(data.HasString());
  EXPECT_FALSE(source->drag_controller()->CanStartDragForView(
      source, gfx::Point(10, 10), gfx::Point(11, 11)));
  EXPECT_TRUE(source->drag_controller()->CanStartDragForView(
      source, gfx::Point(10, 10), gfx::Point(30, 30)));
  views::View* target = source;
  while (target && !target->CanDrop(data))
    target = target->parent();
  ASSERT_TRUE(target)
      << "The native sidebar must be reachable as a drop target";
  ui::OSExchangeData foreign;
  foreign.SetString(u"A URL or page cannot forge a local organization move");
  EXPECT_FALSE(target->CanDrop(foreign));
  auto* destination = NamedView(view, u"Projects");
  gfx::Point point = destination->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToTarget(destination, target, &point);
  ui::DropTargetEvent event(data, gfx::PointF(point), gfx::PointF(point),
                            ui::DragDropTypes::DRAG_MOVE);
  source->drag_controller()->OnWillStartDragForView(source);
  EXPECT_EQ(target->OnDragUpdated(event), ui::DragDropTypes::DRAG_MOVE);
  auto drop = target->GetDropCallback(event);
  ASSERT_TRUE(drop);
  auto operation = ui::mojom::DragOperation::kNone;
  std::move(drop).Run(event, operation, nullptr);
  EXPECT_EQ(operation, ui::mojom::DragOperation::kMove);
  source->OnDragDone();
  OrganizationModel saved;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(),
                               SpaceIdentity::GetId(browser()), &saved,
                               nullptr));
  const auto id =
      TabIdentity::GetId(browser()->GetTabStripModel()->GetActiveWebContents());
  ASSERT_TRUE(saved.Find(id));
  EXPECT_FALSE(saved.Find(id)->parent.empty());
  EXPECT_TRUE(saved.Find(id)->saved);
  EXPECT_EQ(saved.Find(saved.Find(id)->parent)->title, "Projects");
  const auto original = SpaceIdentity::GetId(browser());
  WorkspaceController::Get().Create(browser(), "Research", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && SpaceIdentity::GetId(VisibleSpace()) != original;
  }));
  auto* other = FirstRow(BrowserView::GetBrowserViewForBrowser(VisibleSpace()));
  ASSERT_TRUE(other);
  for (auto* ancestor = other->button(); ancestor;
       ancestor = ancestor->parent())
    EXPECT_FALSE(ancestor->CanDrop(data))
        << "Cross-space drag must be rejected";
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       DragBlocksSpaceSwitchUntilFinished) {
  auto& controller = WorkspaceController::Get();
  const auto first = SpaceIdentity::GetId(browser());
  controller.Create(browser(), "Research", false);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return VisibleSpace() != browser(); }));
  auto* research = VisibleSpace();
  const auto before = controller.Spaces().size();
  auto hold = controller.PreventSwitchingDuringDrag();
  controller.Select(first);
  EXPECT_EQ(VisibleSpace(), research);
  controller.Create(research, "Do not create while dragging", false);
  EXPECT_EQ(controller.Spaces().size(), before);
  hold.RunAndReset();
  controller.Select(first);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return VisibleSpace() == browser(); }));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, SidebarPaletteContrast) {
  auto& controller = WorkspaceController::Get();
  for (const auto* theme : {"", "lavender", "mint", "sky", "rose", "sand"}) {
    SCOPED_TRACE(theme);
    controller.SetTheme(browser(), theme);
    ASSERT_EQ(controller.SpaceForBrowser(browser()).theme, theme);
    for (bool dark : {false, true}) {
      SCOPED_TRACE(dark);
      const auto palette = Palette(browser(), dark);
      for (auto background :
           {palette.surface, palette.hover, palette.selected}) {
        EXPECT_GE(color_utils::GetContrastRatio(palette.ink, background), 4.5f);
        EXPECT_GE(color_utils::GetContrastRatio(palette.muted, background),
                  4.5f);
        EXPECT_GE(color_utils::GetContrastRatio(palette.accent, background),
                  3.0f);
      }
    }
  }
}

// Exercise the setup users actually see, including the default isolation and
// explicit opt-in to shared logins. Dock positions must remain stable.
IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, NamedSpaceSetupAndAccountChoice) {
  auto& controller = WorkspaceController::Get();
  auto* personal = static_cast<BrowserWindowInterface*>(browser());
  const auto personal_id = SpaceIdentity::GetId(personal);
  auto* view = BrowserView::GetBrowserViewForBrowser(personal);
  view->DeprecatedLayoutImmediately();
  ASSERT_TRUE(NamedView(view, u"Personal profile"));
  ui::AXActionData activate;
  activate.action = ax::mojom::Action::kDoDefault;
  auto* add = NamedView(view, u"New space");
  ASSERT_TRUE(add);
  ASSERT_TRUE(add->HandleAccessibleAction(activate));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return NamedView(view, u"Space name"); }));
  auto* field =
      views::AsViewClass<views::Textfield>(NamedView(view, u"Space name"));
  ASSERT_TRUE(field);
  auto* editor = views::AsViewClass<SidebarEditor>(field->parent());
  ASSERT_TRUE(editor);
  auto* share = views::AsViewClass<views::Checkbox>(
      NamedView(editor, u"Use Personal accounts"));
  ASSERT_TRUE(share);
  EXPECT_FALSE(share->GetChecked());
  field->SetText(u"   ");
  editor->HandleKeyEvent(field, ui::KeyEvent(ui::EventType::kKeyPressed,
                                             ui::VKEY_RETURN, ui::EF_NONE));
  EXPECT_TRUE(editor->GetVisible());
  EXPECT_EQ(controller.Spaces().size(), 1u);
  field->SetText(u"Work");
  editor->HandleKeyEvent(field, ui::KeyEvent(ui::EventType::kKeyPressed,
                                             ui::VKEY_RETURN, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return VisibleSpace() && VisibleSpace() != personal; }));
  auto* work = VisibleSpace();
  const auto work_id = SpaceIdentity::GetId(work);
  EXPECT_NE(work->GetProfile(), personal->GetProfile());
  EXPECT_EQ(controller.SpaceForBrowser(work).name, "Work");
  EXPECT_EQ(controller.AccountName(work), "Work");
  EXPECT_EQ(controller.Spaces().front().id, personal_id);
  EXPECT_EQ(controller.Spaces().back().id, work_id);
  view = BrowserView::GetBrowserViewForBrowser(work);
  view->DeprecatedLayoutImmediately();
  ASSERT_TRUE(NamedView(view, u"Work profile"));
  for (bool dark : {false, true}) {
    EXPECT_NE(Palette(personal, dark).surface, Palette(work, dark).surface);
  }
  views::ViewTracker add_space(NamedView(view, u"New space"));
  ASSERT_TRUE(add_space.view());
  // A pending refresh must not replace the control between layout and click.
  controller.SetIcon(work, "work");
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(add_space.view(), NamedView(view, u"New space"));
  ASSERT_TRUE(add_space.view());
  ASSERT_FALSE(add_space.view()->GetLocalBounds().IsEmpty());
  ASSERT_TRUE(add_space.view()->HandleAccessibleAction(activate));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return NamedView(view, u"Space name"); }));
  field = views::AsViewClass<views::Textfield>(NamedView(view, u"Space name"));
  ASSERT_TRUE(field);
  editor = views::AsViewClass<SidebarEditor>(field->parent());
  ASSERT_TRUE(editor);
  share = views::AsViewClass<views::Checkbox>(
      NamedView(editor, u"Use Work accounts"));
  ASSERT_TRUE(share);
  EXPECT_FALSE(share->GetChecked());
  view->DeprecatedLayoutImmediately();
  ASSERT_TRUE(share->HandleAccessibleAction(activate));
  ASSERT_TRUE(share->GetChecked());
  field->SetText(u"Research");
  editor->HandleKeyEvent(field, ui::KeyEvent(ui::EventType::kKeyPressed,
                                             ui::VKEY_RETURN, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && SpaceIdentity::GetId(VisibleSpace()) != work_id;
  }));
  auto* research = VisibleSpace();
  EXPECT_EQ(research->GetProfile(), work->GetProfile());
  EXPECT_EQ(controller.SpaceForBrowser(research).name, "Research");
  EXPECT_EQ(controller.AccountName(research), "Work");
  view = BrowserView::GetBrowserViewForBrowser(research);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return NamedView(view, u"Uses Work accounts"); }));
  controller.SetTheme(research, "rose");
  controller.SetIcon(research, "code");
  EXPECT_EQ(controller.SpaceForBrowser(research).theme, "rose");
  EXPECT_EQ(controller.SpaceForBrowser(research).icon, "code");
  EXPECT_NE(Palette(research, false).surface, Palette(work, false).surface);
  controller.SetTheme(research, "invalid-theme");
  EXPECT_EQ(controller.SpaceForBrowser(research).theme, "rose");
  controller.Rename(work, "Office");
  const auto spaces = controller.Spaces();
  ASSERT_EQ(spaces.size(), 3u);
  EXPECT_EQ(spaces[0].id, personal_id);
  EXPECT_EQ(spaces[1].id, work_id);
  EXPECT_EQ(spaces[2].id, SpaceIdentity::GetId(research));
  EXPECT_EQ(spaces[2].theme, "rose");
  EXPECT_EQ(spaces[2].icon, "code");
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ExternalLinkOpensInChosenProfileOwnedSpace) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto& controller = WorkspaceController::Get();
  auto* personal = static_cast<BrowserWindowInterface*>(browser());
  const std::string personal_id = SpaceIdentity::GetId(personal);
  controller.Create(personal, "Work", true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return VisibleSpace() && VisibleSpace() != personal; }));
  auto* work = VisibleSpace();
  ASSERT_NE(work->GetProfile(), personal->GetProfile());
  const std::string work_id = SpaceIdentity::GetId(work);
  controller.Select(personal_id);
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == personal; }));

  BrowserWindowCreateParams params(BrowserWindowInterface::TYPE_POPUP,
                                   personal->GetProfile(), true);
  params.omit_from_session_restore = true;
  auto* preview = CreateBrowserWindow(std::move(params));
  ASSERT_TRUE(preview);
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  const int personal_before = personal->GetTabStripModel()->count();
  const int work_before = work->GetTabStripModel()->count();
  ASSERT_TRUE(content::SetCookie(personal->GetProfile(), url,
                                "external-account=personal; path=/"));
  ASSERT_TRUE(content::SetCookie(work->GetProfile(), url,
                                "external-account=work; path=/"));

  base::test::TestFuture<bool> same_profile;
  controller.OpenExternalURLInSpace(preview, personal_id, url,
                                    same_profile.GetCallback());
  ASSERT_TRUE(same_profile.Get());
  ASSERT_EQ(personal->GetTabStripModel()->count(), personal_before + 1);
  EXPECT_EQ(work->GetTabStripModel()->count(), work_before);
  content::WaitForLoadStop(personal->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(personal->GetTabStripModel()->GetActiveWebContents()
                ->GetLastCommittedURL(),
            url);
  EXPECT_EQ("external-account=personal",
            content::EvalJs(
                personal->GetTabStripModel()->GetActiveWebContents(),
                "document.cookie"));

  base::test::TestFuture<bool> other_profile;
  controller.OpenExternalURLInSpace(preview, work_id, url,
                                    other_profile.GetCallback());
  ASSERT_TRUE(other_profile.Get());
  ASSERT_EQ(work->GetTabStripModel()->count(), work_before + 1);
  content::WaitForLoadStop(work->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(work->GetTabStripModel()->GetActiveWebContents()
                ->GetLastCommittedURL(),
            url);
  EXPECT_EQ("external-account=work",
            content::EvalJs(work->GetTabStripModel()->GetActiveWebContents(),
                            "document.cookie"));
  EXPECT_EQ(personal->GetTabStripModel()->count(), personal_before + 1);
  EXPECT_EQ(preview->GetProfile(), personal->GetProfile());

  // A second preview of the identical link selects the existing document.
  auto* existing = work->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::ExecJs(existing, "window.unsent = 'keep'"));
  base::test::TestFuture<bool> repeated;
  controller.OpenExternalURLInSpace(preview, work_id, url,
                                    repeated.GetCallback());
  ASSERT_TRUE(repeated.Get());
  EXPECT_EQ(work_before + 1, work->GetTabStripModel()->count());
  EXPECT_EQ(existing, work->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ("keep", content::EvalJs(existing, "window.unsent"));

  base::test::TestFuture<bool> rejected;
  controller.OpenExternalURLInSpace(preview, work_id,
                                    GURL("chrome://settings/"),
                                    rejected.GetCallback());
  EXPECT_FALSE(rejected.Get());
  EXPECT_EQ(work->GetTabStripModel()->count(), work_before + 1);
  preview->GetWindow()->Close();
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, ExternalLinkPreviewIsTemporary) {
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  StartupTabs tabs;
  tabs.emplace_back(url, /*is_untrusted_launch=*/false);
  EXPECT_TRUE(MaybeOpenExternalLinkPreview(tabs, browser()->GetProfile()));
  BrowserWindowInterface* preview = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetType() == BrowserWindowInterface::TYPE_POPUP)
          preview = candidate;
        return true;
      });
  ASSERT_TRUE(preview);
  EXPECT_EQ(preview->GetProfile(), browser()->GetProfile());
  ASSERT_EQ(preview->GetTabStripModel()->count(), 1);
  content::WaitForLoadStop(preview->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(preview->GetTabStripModel()->GetActiveWebContents()
                ->GetLastCommittedURL(),
            url);
  EXPECT_EQ(VisibleSpace(), static_cast<BrowserWindowInterface*>(browser()));

  StartupTabs two_tabs = tabs;
  two_tabs.emplace_back(url, /*is_untrusted_launch=*/false);
  EXPECT_FALSE(MaybeOpenExternalLinkPreview(two_tabs, browser()->GetProfile()));
  StartupTabs untrusted;
  untrusted.emplace_back(url, /*is_untrusted_launch=*/true);
  EXPECT_FALSE(MaybeOpenExternalLinkPreview(untrusted, browser()->GetProfile()));
  StartupTabs internal;
  internal.emplace_back(GURL("chrome://settings/"),
                        /*is_untrusted_launch=*/false);
  EXPECT_FALSE(MaybeOpenExternalLinkPreview(internal, browser()->GetProfile()));
  preview->GetWindow()->Close();
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ExternalLinkPickerOpensInSelectedSpace) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto& controller = WorkspaceController::Get();
  auto* personal = static_cast<BrowserWindowInterface*>(browser());
  const std::string personal_id = SpaceIdentity::GetId(personal);
  controller.Create(personal, "Work", true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return VisibleSpace() && VisibleSpace() != personal; }));
  auto* work = VisibleSpace();
  const std::string work_id = SpaceIdentity::GetId(work);
  controller.Select(personal_id);
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == personal; }));

  const GURL url = embedded_test_server()->GetURL("/title1.html");
  StartupTabs tabs;
  tabs.emplace_back(url, /*is_untrusted_launch=*/false);
  ASSERT_TRUE(MaybeOpenExternalLinkPreview(tabs, personal->GetProfile()));
  BrowserWindowInterface* preview = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetType() == BrowserWindowInterface::TYPE_POPUP)
          preview = candidate;
        return true;
      });
  ASSERT_TRUE(preview);
  auto preview_weak = preview->GetWeakPtr();
  auto* preview_view = BrowserView::GetBrowserViewForBrowser(preview);
  EXPECT_FALSE(preview_view->IsToolbarVisible());
  EXPECT_EQ(preview_view->GetWindowTitle(),
            base::UTF8ToUTF16(url.host()));
  views::Widget* picker = nullptr;
  for (auto widget : views::Widget::GetAllOwnedWidgets(
           preview_view->GetWidget()->GetNativeView())) {
    if (NamedView(widget->GetContentsView(), u"Search spaces")) {
      picker = widget;
      break;
    }
  }
  ASSERT_TRUE(picker);
  EXPECT_FALSE(picker->IsVisible());
  picker->Show();
  auto* search = views::AsViewClass<views::Textfield>(
      NamedView(picker->GetContentsView(), u"Search spaces"));
  ASSERT_TRUE(search);
  const auto spaces = controller.Spaces();
  const auto work_it = std::ranges::find_if(
      spaces, [&](const Space& space) { return space.id == work_id; });
  ASSERT_NE(work_it, spaces.end());
  auto* open = views::AsViewClass<views::Button>(
      NamedView(picker->GetContentsView(), u"Open in Work"));
  ASSERT_TRUE(open);
  const int before = work->GetTabStripModel()->count();
  views::test::ButtonTestApi(open).NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil([&] { return !preview_weak; }));
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == work; }));
  ASSERT_EQ(work->GetTabStripModel()->count(), before + 1);
  content::WaitForLoadStop(work->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(work->GetTabStripModel()->GetActiveWebContents()
                ->GetLastCommittedURL(),
            url);
  EXPECT_NE(personal->GetProfile(), work->GetProfile());
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ExternalLinkPickerShortcutOpensCurrentSpace) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* personal = static_cast<BrowserWindowInterface*>(browser());
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  StartupTabs tabs;
  tabs.emplace_back(url, /*is_untrusted_launch=*/false);
  const int before = personal->GetTabStripModel()->count();
  ASSERT_TRUE(MaybeOpenExternalLinkPreview(tabs, personal->GetProfile()));
  BrowserWindowInterface* preview = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetType() == BrowserWindowInterface::TYPE_POPUP)
          preview = candidate;
        return true;
      });
  ASSERT_TRUE(preview);
  auto preview_weak = preview->GetWeakPtr();
  auto* view = BrowserView::GetBrowserViewForBrowser(preview);
  views::Widget* picker = nullptr;
  for (auto widget : views::Widget::GetAllOwnedWidgets(
           view->GetWidget()->GetNativeView())) {
    if (NamedView(widget->GetContentsView(), u"Search spaces")) {
      picker = widget;
      break;
    }
  }
  ASSERT_TRUE(picker);
  EXPECT_FALSE(picker->IsVisible());
  picker->Show();
  EXPECT_TRUE(picker->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_O, ui::EF_PLATFORM_ACCELERATOR)));
  ASSERT_TRUE(base::test::RunUntil([&] { return !preview_weak; }));
  ASSERT_EQ(personal->GetTabStripModel()->count(), before + 1);
  content::WaitForLoadStop(
      personal->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(personal->GetTabStripModel()
                ->GetActiveWebContents()->GetLastCommittedURL(), url);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ExternalLinkPickerOpensCurrentPreviewPage) {
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL original = embedded_test_server()->GetURL("/title1.html");
  const GURL current = embedded_test_server()->GetURL("/title2.html");
  StartupTabs tabs;
  tabs.emplace_back(original, /*is_untrusted_launch=*/false);
  ASSERT_TRUE(MaybeOpenExternalLinkPreview(tabs, browser()->GetProfile()));
  BrowserWindowInterface* preview = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetType() == BrowserWindowInterface::TYPE_POPUP)
          preview = candidate;
        return true;
      });
  ASSERT_TRUE(preview);
  auto preview_weak = preview->GetWeakPtr();
  ASSERT_TRUE(content::NavigateToURL(
      preview->GetTabStripModel()->GetActiveWebContents(), current));
  auto* preview_view = BrowserView::GetBrowserViewForBrowser(preview);
  views::Widget* picker = nullptr;
  for (auto widget : views::Widget::GetAllOwnedWidgets(
           preview_view->GetWidget()->GetNativeView())) {
    if (NamedView(widget->GetContentsView(), u"Search spaces")) {
      picker = widget;
      break;
    }
  }
  ASSERT_TRUE(picker);
  picker->Show();
  auto* open = views::AsViewClass<views::Button>(
      NamedView(picker->GetContentsView(), u"Open in Personal"));
  ASSERT_TRUE(open);
  const int before = browser()->GetTabStripModel()->count();
  views::test::ButtonTestApi(open).NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil([&] { return !preview_weak; }));
  ASSERT_EQ(before + 1, browser()->GetTabStripModel()->count());
  auto* opened = browser()->GetTabStripModel()->GetActiveWebContents();
  content::WaitForLoadStop(opened);
  EXPECT_EQ(current, opened->GetLastCommittedURL());
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       RepeatedExternalLinksKeepIndependentPreviews) {
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL first = embedded_test_server()->GetURL("/title1.html");
  const GURL second = embedded_test_server()->GetURL("/title2.html");
  StartupTabs first_tabs;
  first_tabs.emplace_back(first, /*is_untrusted_launch=*/false);
  StartupTabs second_tabs;
  second_tabs.emplace_back(second, /*is_untrusted_launch=*/false);
  ASSERT_TRUE(MaybeOpenExternalLinkPreview(first_tabs, browser()->GetProfile()));
  ASSERT_TRUE(MaybeOpenExternalLinkPreview(second_tabs, browser()->GetProfile()));
  std::vector<BrowserWindowInterface*> previews;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetType() == BrowserWindowInterface::TYPE_POPUP)
          previews.push_back(candidate);
        return true;
      });
  ASSERT_EQ(2u, previews.size());
  BrowserWindowInterface* first_preview = nullptr;
  BrowserWindowInterface* second_preview = nullptr;
  for (auto* preview : previews) {
    auto* contents = preview->GetTabStripModel()->GetActiveWebContents();
    content::WaitForLoadStop(contents);
    if (contents->GetLastCommittedURL() == first)
      first_preview = preview;
    if (contents->GetLastCommittedURL() == second)
      second_preview = preview;
  }
  ASSERT_TRUE(first_preview);
  ASSERT_TRUE(second_preview);
  const int before = browser()->GetTabStripModel()->count();
  auto closed = first_preview->GetWeakPtr();
  first_preview->GetWindow()->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !closed; }));
  EXPECT_EQ(before, browser()->GetTabStripModel()->count());
  EXPECT_EQ(second, second_preview->GetTabStripModel()
                        ->GetActiveWebContents()->GetLastCommittedURL());
  base::test::TestFuture<bool> opened;
  WorkspaceController::Get().OpenExternalURLInSpace(
      second_preview, SpaceIdentity::GetId(browser()), second,
      opened.GetCallback());
  ASSERT_TRUE(opened.Get());
  ASSERT_EQ(before + 1, browser()->GetTabStripModel()->count());
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  content::WaitForLoadStop(contents);
  EXPECT_EQ(second, contents->GetLastCommittedURL());
  second_preview->GetWindow()->Close();
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ClosingExternalPreviewCancelsPendingSpaceOpen) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto& controller = WorkspaceController::Get();
  auto* personal = static_cast<BrowserWindowInterface*>(browser());
  const std::string personal_id = SpaceIdentity::GetId(personal);
  controller.Create(personal, "Work", true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return VisibleSpace() && VisibleSpace() != personal; }));
  auto* work = VisibleSpace();
  const std::string work_id = SpaceIdentity::GetId(work);
  auto work_weak = work->GetWeakPtr();
  controller.Select(personal_id);
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == personal; }));
  work->GetWindow()->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !work_weak; }));

  BrowserWindowCreateParams params(BrowserWindowInterface::TYPE_POPUP,
                                   personal->GetProfile(), true);
  params.omit_from_session_restore = true;
  auto* preview = CreateBrowserWindow(std::move(params));
  ASSERT_TRUE(preview);
  base::test::TestFuture<bool> result;
  controller.OpenExternalURLInSpace(
      preview, work_id, embedded_test_server()->GetURL("/title1.html"),
      result.GetCallback());
  preview->GetWindow()->Close();
  EXPECT_FALSE(result.Get());
  bool reopened = false;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        reopened |= candidate->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
                    SpaceIdentity::GetId(candidate) == work_id;
        return true;
      });
  EXPECT_FALSE(reopened);
}

// Closing the request owner inside Chromium's synchronous restore loop must
// cancel the external URL, not just cancellation before the profile callback.
IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ClosingExternalPreviewDuringSynchronousRestore) {
  ASSERT_TRUE(embedded_test_server()->Start());
  auto& controller = WorkspaceController::Get();
  auto* personal = static_cast<BrowserWindowInterface*>(browser());
  const std::string personal_id = SpaceIdentity::GetId(personal);
  controller.Create(personal, "Work", true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return VisibleSpace() && VisibleSpace() != personal; }));
  auto* work = VisibleSpace();
  auto* profile = work->GetProfile();
  ScopedProfileKeepAlive keep_alive(profile,
                                    ProfileKeepAliveOrigin::kBrowserWindow);
  const std::string work_id = SpaceIdentity::GetId(work);
  controller.Select(personal_id);
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == personal; }));
  CloseBrowserSynchronously(work);
  profile->set_restored_last_session(false);

  BrowserWindowCreateParams params(BrowserWindowInterface::TYPE_POPUP,
                                   personal->GetProfile(), true);
  params.omit_from_session_restore = true;
  auto* preview = CreateBrowserWindow(std::move(params));
  ASSERT_TRUE(preview);
  auto preview_weak = preview->GetWeakPtr();
  class RestoreObserver final : public SessionRestoreObserver {
   public:
    explicit RestoreObserver(base::OnceClosure close)
        : close_(std::move(close)) {
      SessionRestore::AddObserver(this);
    }
    ~RestoreObserver() { SessionRestore::RemoveObserver(this); }
    void OnGotSession(
        Profile* profile,
        bool for_app,
        const std::vector<const sessions::SessionWindow*>& windows) override {
      if (!for_app && close_)
        std::move(close_).Run();
    }

   private:
    base::OnceClosure close_;
  } observer(base::BindLambdaForTesting([&] {
    EXPECT_TRUE(SessionRestore::IsRestoringSynchronously());
    preview->GetWindow()->Close();
    // Native deletion can wait for the outer macOS autorelease pool. Chromium
    // already considers the accepted close irreversible at this point.
    EXPECT_TRUE(!preview_weak || preview_weak->IsDeleteScheduled());
  }));
  const GURL url = embedded_test_server()->GetURL("/title1.html");
  base::test::TestFuture<bool> result;
  controller.OpenExternalURLInSpace(preview, work_id, url,
                                    result.GetCallback());
  EXPECT_FALSE(result.Get());
  EXPECT_TRUE(!preview_weak || preview_weak->IsDeleteScheduled());
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetProfile() == profile) {
          auto* strip = candidate->GetTabStripModel();
          for (int i = 0; i < strip->count(); ++i)
            EXPECT_NE(url, strip->GetWebContentsAt(i)->GetVisibleURL());
        }
        return true;
      });
  if (preview_weak)
    CloseBrowserSynchronously(preview_weak.get());
}

// The canonical address field must remain drawn, focusable and adjacent to
// page content, including when a native focus request reveals the collapsed shell.
IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, NativeShellControlPlacement) {
  ASSERT_TRUE(UseShell(browser()));
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  view->DeprecatedLayoutImmediately();
  auto* location = view->GetLocationBarView();
  ASSERT_TRUE(location);
  const auto page = view->multi_contents_view()->GetBoundsInScreen();
  const auto toolbar = view->toolbar()->GetBoundsInScreen();
  EXPECT_LE(toolbar.right(), page.x());
  EXPECT_LT(page.y(), toolbar.bottom());
  EXPECT_GE(location->width(), 180);
  EXPECT_TRUE(location->IsDrawn());
  SetShellCollapsed(view, true);
  view->DeprecatedLayoutImmediately();
  EXPECT_LT(view->multi_contents_view()->GetBoundsInScreen().x(), page.x());
  chrome::FocusLocationBar(browser());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !view->GetProperty(kShellCollapsedKey) && location->IsDrawn();
  }));
  EXPECT_EQ(view->multi_contents_view()->GetBoundsInScreen().x(), page.x());
}

// A permission-free MV3 fixture exercises the real action/popup path without
// signing into a vault or installing into user data.
IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, ExtensionPopupInSidebar) {
  extensions::TestExtensionDir directory;
  directory.WriteManifest(R"({"manifest_version":3,"name":"Shell popup fixture",
      "version":"1.0","action":{"default_popup":"popup.html"}})");
  directory.WriteFile(
      FILE_PATH_LITERAL("popup.html"),
      "<!doctype html><html><body style='width:180px;height:100px'>Shell "
      "popup</body></html>");
  extensions::ChromeTestExtensionLoader loader(browser()->GetProfile());
  auto extension = loader.LoadExtension(directory.UnpackedPath());
  ASSERT_TRUE(extension);
  auto* model = ToolbarActionsModel::Get(browser()->GetProfile());
  if (model->IsActionPinned(extension->id()))
    model->SetActionVisibility(extension->id(), false);
  auto helper = ExtensionActionTestHelper::Create(browser());
  ASSERT_TRUE(helper->HasAction(extension->id()));
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  view->DeprecatedLayoutImmediately();
  // The sidebar's extension toolbar is already drawn here. Its animating
  // layout can remain non-idle, so waiting for it does not establish popup
  // readiness. The popup assertions below exercise the actual action result.
  helper->Press(extension->id());
  ASSERT_TRUE(base::test::RunUntil([&] { return helper->HasPopup(); }));
  auto* popup =
      views::Widget::GetWidgetForNativeView(helper->GetPopupNativeView());
  ASSERT_TRUE(popup);
  ASSERT_TRUE(base::test::RunUntil([&] { return popup->IsVisible(); }));
  // The widget is shown at its minimum size before the extension document
  // loads and supplies its preferred popup dimensions.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return popup->GetWindowBoundsInScreen().width() >= 180; }));
  const auto bounds = popup->GetWindowBoundsInScreen();
  EXPECT_GT(bounds.width(), 100);
  EXPECT_LT(bounds.x(), view->multi_contents_view()->GetBoundsInScreen().x());
  EXPECT_TRUE(helper->HidePopup());
  ASSERT_TRUE(base::test::RunUntil([&] { return !helper->HasPopup(); }));
  if (!model->IsActionPinned(extension->id()))
    model->SetActionVisibility(extension->id(), true);
  helper->WaitForExtensionsContainerLayout();
  auto* container = view->toolbar()->extensions_container_for_testing();
  auto* action = container->GetViewForId(extension->id());
  ASSERT_TRUE(action);
  EXPECT_TRUE(action->GetVisible());
  EXPECT_TRUE(container->GetLocalBounds().Contains(action->bounds()))
      << "Pinned extension must fit its visible toolbar container";
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       UnshownWindowDoesNotRegisterSpace) {
  auto& controller = WorkspaceController::Get();
  const auto before = controller.Spaces().size();
  ASSERT_EQ(before, 1u);
  BrowserWindowCreateParams params(browser()->GetProfile(), false);
  params.should_trigger_session_restore = false;
  auto* created = CreateBrowserWindow(std::move(params));
  ASSERT_TRUE(created);
  ASSERT_FALSE(created->GetWindow()->IsVisible());
  EXPECT_EQ(controller.Spaces().size(), before);
  // A real presentation request must still register this new space.
  AddBlankTabAndShow(created);
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == created; }));
  EXPECT_EQ(controller.Spaces().size(), before + 1);
}

// Exercise the actual profile owner, storage partition, and extension registry
// while switching through the public workspace controller.
IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       StorageAndExtensionProfileOwnership) {
  ASSERT_TRUE(embedded_test_server()->Start());
  const auto url = embedded_test_server()->GetURL("/title1.html");
  auto* personal = browser();
  auto* personal_contents =
      personal->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(personal_contents, url));
  auto* personal_permissions =
      HostContentSettingsMapFactory::GetForProfile(personal->GetProfile());
  EXPECT_EQ(CONTENT_SETTING_ASK,
            personal_permissions->GetContentSetting(
                url, url, ContentSettingsType::NOTIFICATIONS));
  personal_permissions->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::NOTIFICATIONS, CONTENT_SETTING_BLOCK);
  ASSERT_TRUE(content::ExecJs(personal_contents,
                              "localStorage.setItem('shell-qa','personal'); "
                              "document.cookie='shell-qa=personal; path=/'"));

  auto& controller = WorkspaceController::Get();
  const auto personal_id = SpaceIdentity::GetId(personal);
  controller.Create(personal, "Separate QA", true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() &&
           VisibleSpace()->GetProfile() != personal->GetProfile();
  }));
  auto* work = VisibleSpace();
  const auto work_id = SpaceIdentity::GetId(work);
  auto* work_contents = work->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(work_contents, url));
  auto* work_permissions =
      HostContentSettingsMapFactory::GetForProfile(work->GetProfile());
  EXPECT_EQ(CONTENT_SETTING_ASK,
            work_permissions->GetContentSetting(
                url, url, ContentSettingsType::NOTIFICATIONS));
  work_permissions->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::MEDIASTREAM_MIC, CONTENT_SETTING_BLOCK);
  EXPECT_EQ("unset",
            content::EvalJs(work_contents,
                            "localStorage.getItem('shell-qa') || 'unset'"));
  EXPECT_EQ("", content::EvalJs(work_contents, "document.cookie"));
  ASSERT_TRUE(content::ExecJs(work_contents,
                              "localStorage.setItem('shell-qa','work'); "
                              "document.cookie='shell-qa=work; path=/'"));

  extensions::TestExtensionDir directory;
  directory.WriteManifest(
      R"({"manifest_version":3,"name":"Profile ownership fixture",
      "version":"1.0","action":{}})");
  extensions::ChromeTestExtensionLoader loader(work->GetProfile());
  auto extension = loader.LoadExtension(directory.UnpackedPath());
  ASSERT_TRUE(extension);
  ASSERT_TRUE(
      ExtensionActionTestHelper::Create(work)->HasAction(extension->id()));
  EXPECT_FALSE(
      ExtensionActionTestHelper::Create(personal)->HasAction(extension->id()));

  controller.Create(work, "Shared QA", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && SpaceIdentity::GetId(VisibleSpace()) != work_id;
  }));
  auto* shared = VisibleSpace();
  ASSERT_EQ(shared->GetProfile(), work->GetProfile());
  auto* shared_contents = shared->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(shared_contents, url));
  auto* shared_permissions =
      HostContentSettingsMapFactory::GetForProfile(shared->GetProfile());
  EXPECT_EQ(CONTENT_SETTING_ASK,
            shared_permissions->GetContentSetting(
                url, url, ContentSettingsType::NOTIFICATIONS));
  EXPECT_EQ(CONTENT_SETTING_BLOCK,
            shared_permissions->GetContentSetting(
                url, url, ContentSettingsType::MEDIASTREAM_MIC));
  EXPECT_EQ(CONTENT_SETTING_ASK,
            personal_permissions->GetContentSetting(
                url, url, ContentSettingsType::MEDIASTREAM_MIC));
  EXPECT_EQ("work", content::EvalJs(shared_contents,
                                    "localStorage.getItem('shell-qa')"));
  EXPECT_EQ("shell-qa=work",
            content::EvalJs(shared_contents, "document.cookie"));
  EXPECT_TRUE(
      ExtensionActionTestHelper::Create(shared)->HasAction(extension->id()));
  ASSERT_TRUE(content::ExecJs(shared_contents,
                              "localStorage.setItem('shell-qa','shared')"));
  EXPECT_EQ("shared",
            content::EvalJs(work_contents, "localStorage.getItem('shell-qa')"));

  controller.Select(personal_id);
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == personal; }));
  EXPECT_EQ("personal", content::EvalJs(personal_contents,
                                        "localStorage.getItem('shell-qa')"));
  EXPECT_EQ("shell-qa=personal",
            content::EvalJs(personal_contents, "document.cookie"));
  EXPECT_FALSE(
      ExtensionActionTestHelper::Create(personal)->HasAction(extension->id()));
}

// Two MV3 extensions must inject independently into the owning profile, wake a
// background worker, and remain available in a deliberately shared space.
// A separate profile must receive neither extension's page script or action.
IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       MultipleExtensionsAcrossProfileAndSharedSpace) {
  ASSERT_TRUE(embedded_test_server()->Start());
  const auto url = embedded_test_server()->GetURL("/title1.html");
  auto* personal = browser();
  const auto personal_id = SpaceIdentity::GetId(personal);
  auto& controller = WorkspaceController::Get();
  controller.Create(personal, "Extension Work QA", true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() &&
           VisibleSpace()->GetProfile() != personal->GetProfile();
  }));
  auto* work = VisibleSpace();
  const auto work_id = SpaceIdentity::GetId(work);

  extensions::TestExtensionDir first_dir;
  first_dir.WriteManifest(R"({"manifest_version":3,"name":"Worker fixture",
      "version":"1.0","permissions":["storage"],
      "background":{"service_worker":"worker.js"},
      "content_scripts":[{"matches":["http://*/*"],"js":["content.js"]}],
      "action":{}})");
  first_dir.WriteFile(FILE_PATH_LITERAL("worker.js"), R"(
      chrome.runtime.onMessage.addListener((message, sender, reply) => {
        if (message !== 'probe') return;
        chrome.storage.local.set({seen: true}, () => reply('worker-ready'));
        return true;
      });)");
  first_dir.WriteFile(FILE_PATH_LITERAL("content.js"), R"(
      chrome.runtime.sendMessage('probe', response => {
        document.documentElement.dataset.extensionAlpha = response || 'no-reply';
      });)");
  extensions::ChromeTestExtensionLoader first_loader(work->GetProfile());
  auto first = first_loader.LoadExtension(first_dir.UnpackedPath());
  ASSERT_TRUE(first);

  extensions::TestExtensionDir second_dir;
  second_dir.WriteManifest(R"({"manifest_version":3,"name":"Second fixture",
      "version":"1.0",
      "content_scripts":[{"matches":["http://*/*"],"js":["content.js"]}],
      "action":{"default_popup":"popup.html"}})");
  second_dir.WriteFile(FILE_PATH_LITERAL("content.js"),
                       "document.documentElement.dataset.extensionBeta = 'ready';");
  second_dir.WriteFile(FILE_PATH_LITERAL("popup.html"),
                       "<!doctype html><body>Second extension popup</body>");
  extensions::ChromeTestExtensionLoader second_loader(work->GetProfile());
  auto second = second_loader.LoadExtension(second_dir.UnpackedPath());
  ASSERT_TRUE(second);
  ASSERT_TRUE(ExtensionActionTestHelper::Create(work)->HasAction(first->id()));
  ASSERT_TRUE(ExtensionActionTestHelper::Create(work)->HasAction(second->id()));

  auto* work_contents = work->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(work_contents, url));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(work_contents,
                           "document.documentElement.dataset.extensionAlpha || ''")
               .ExtractString() == "worker-ready";
  }));
  EXPECT_EQ("ready", content::EvalJs(
                         work_contents,
                         "document.documentElement.dataset.extensionBeta || ''"));

  controller.Create(work, "Extension Research QA", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && SpaceIdentity::GetId(VisibleSpace()) != work_id;
  }));
  auto* shared = VisibleSpace();
  ASSERT_EQ(shared->GetProfile(), work->GetProfile());
  ASSERT_TRUE(ExtensionActionTestHelper::Create(shared)->HasAction(first->id()));
  ASSERT_TRUE(ExtensionActionTestHelper::Create(shared)->HasAction(second->id()));
  auto* shared_contents = shared->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(shared_contents, url));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(shared_contents,
                           "document.documentElement.dataset.extensionAlpha || ''")
               .ExtractString() == "worker-ready";
  }));
  EXPECT_EQ("ready", content::EvalJs(
                         shared_contents,
                         "document.documentElement.dataset.extensionBeta || ''"));

  controller.Select(personal_id);
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == personal; }));
  EXPECT_FALSE(
      ExtensionActionTestHelper::Create(personal)->HasAction(first->id()));
  EXPECT_FALSE(
      ExtensionActionTestHelper::Create(personal)->HasAction(second->id()));
  auto* personal_contents =
      personal->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(personal_contents, url));
  EXPECT_EQ("", content::EvalJs(
                    personal_contents,
                    "document.documentElement.dataset.extensionAlpha || ''"));
  EXPECT_EQ("", content::EvalJs(
                    personal_contents,
                    "document.documentElement.dataset.extensionBeta || ''"));

  controller.Select(work_id);
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == work; }));
  auto popup = ExtensionActionTestHelper::Create(work);
  popup->Press(second->id());
  ASSERT_TRUE(base::test::RunUntil([&] { return popup->HasPopup(); }));
  EXPECT_TRUE(popup->HidePopup());
}

// Uses the same accessibility setter as the native QA failure, with the real
// LocationBarView validation callback and native popup presenter installed.
IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, AccessibleInputAfterSpaceSwitch) {
  auto& controller = WorkspaceController::Get();
  const auto original = SpaceIdentity::GetId(browser());
  ASSERT_FALSE(original.empty());
  const auto before = controller.Spaces().size();
  ASSERT_EQ(before, 1u);
  controller.Create(browser(), "Other", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && SpaceIdentity::GetId(VisibleSpace()) != original;
  }));
  const auto other = SpaceIdentity::GetId(VisibleSpace());
  ASSERT_EQ(controller.Spaces().size(), before + 1);

  for (int cycle = 0; cycle < 20; ++cycle) {
    SCOPED_TRACE(cycle);
    const auto& target = cycle % 2 ? other : original;
    controller.Select(target);
    ASSERT_TRUE(base::test::RunUntil([&] {
      auto* visible = VisibleSpace();
      return visible && SpaceIdentity::GetId(visible) == target;
    }));
    auto* location = BrowserView::GetBrowserViewForBrowser(VisibleSpace())
                         ->GetLocationBarView();
    location->FocusLocation(/*is_user_initiated=*/true,
                            /*clear_focus_if_failed=*/true);
    // Let the production transition guard expire, so it cannot mask a stale
    // popup state during the next accessibility edit.
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return !location->in_popup_state_transition(); }));
    ui::AXActionData action;
    action.action = ax::mojom::Action::kSetValue;
    action.value = "https://example.invalid/";
    ASSERT_TRUE(static_cast<views::View*>(location->omnibox_view())
                    ->HandleAccessibleAction(action));
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return !location->in_popup_state_transition(); }));
    EXPECT_TRUE(location->GetOmniboxController()->IsPopupOpen());
  }
  EXPECT_EQ(controller.Spaces().size(), before + 1);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       AccessibleInputAfterExternalPopupHide) {
  auto* location =
      BrowserView::GetBrowserViewForBrowser(browser())->GetLocationBarView();
  location->FocusLocation(/*is_user_initiated=*/true,
                          /*clear_focus_if_failed=*/true);
  ui::AXActionData action;
  action.action = ax::mojom::Action::kSetValue;
  action.value = "example";
  auto* edit = static_cast<views::View*>(location->omnibox_view());
  ASSERT_TRUE(edit->HandleAccessibleAction(action));
  auto* popup = location->GetOmniboxPopupView();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return popup->popup_host() && popup->popup_host()->GetPopupWidget() &&
           popup->popup_host()->GetPopupWidget()->IsVisible() &&
           !location->in_popup_state_transition();
  }));
  ASSERT_TRUE(popup->popup_host());
  ASSERT_TRUE(popup->popup_host()->GetPopupWidget());
  // Native window management can hide a child popup without destroying it or
  // blurring the parent field. The next edit must not see stale kClassic state.
  popup->popup_host()->GetPopupWidget()->Hide();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !location->in_popup_state_transition(); }));
  ASSERT_FALSE(popup->IsOpen());
  EXPECT_EQ(
      location->GetOmniboxController()->popup_state_manager()->popup_state(),
      OmniboxPopupState::kNone);
  EXPECT_EQ(location->omnibox_view()->GetText(), u"example");
  ASSERT_TRUE(location->omnibox_view()->HasFocus());
  action.value = "example two";
  ASSERT_TRUE(edit->HandleAccessibleAction(action));
  EXPECT_TRUE(base::test::RunUntil([&] { return popup->IsOpen(); }));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       ExternalPopupCloseKeepsStateAndWidgetInSync) {
  auto* location =
      BrowserView::GetBrowserViewForBrowser(browser())->GetLocationBarView();
  location->FocusLocation(/*is_user_initiated=*/true,
                          /*clear_focus_if_failed=*/true);
  ui::AXActionData action;
  action.action = ax::mojom::Action::kSetValue;
  action.value = "example";
  auto* edit = static_cast<views::View*>(location->omnibox_view());
  ASSERT_TRUE(edit->HandleAccessibleAction(action));
  auto* popup = location->GetOmniboxPopupView();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return popup->popup_host() && popup->popup_host()->GetPopupWidget() &&
           popup->popup_host()->GetPopupWidget()->IsVisible() &&
           !location->in_popup_state_transition();
  }));
  auto old_widget = popup->popup_host()->GetPopupWidget()->GetWeakPtr();
  old_widget->CloseWithReason(views::Widget::ClosedReason::kUnspecified);
  // Native close callbacks can run before native visibility has changed.
  // Observers must see a closed presenter, even while its widget is retained.
  EXPECT_FALSE(popup->IsOpen());
  ASSERT_EQ(
      location->GetOmniboxController()->popup_state_manager()->popup_state(),
      OmniboxPopupState::kNone);
  ASSERT_TRUE(base::test::RunUntil([&] { return !old_widget; }));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !location->in_popup_state_transition(); }));
  // Exercise the same validation entry as a late autocomplete provider result.
  auto* controller = location->GetOmniboxController();
  controller->OnResultChanged(controller->autocomplete_controller(), false);
  EXPECT_EQ(controller->IsPopupOpen(), popup->IsOpen());
  action.value = "example two";
  ASSERT_TRUE(edit->HandleAccessibleAction(action));
  EXPECT_TRUE(base::test::RunUntil([&] { return popup->IsOpen(); }));
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest,
                       InterruptedPopupShowKeepsStateAndWidgetInSync) {
  auto* location =
      BrowserView::GetBrowserViewForBrowser(browser())->GetLocationBarView();
  auto* popup = location->GetOmniboxPopupView();
  bool interrupted = false;
  auto subscription =
      location->GetOmniboxController()
          ->popup_state_manager()
          ->AddPopupStateChangedCallback(base::BindLambdaForTesting(
              [&](OmniboxPopupState, OmniboxPopupState state) {
                if (state == OmniboxPopupState::kClassic)
                  EXPECT_TRUE(popup->IsOpen());
              }));
  views::AnyWidgetObserver observer(views::test::AnyWidgetTestPasskey{});
  observer.set_shown_callback(base::BindLambdaForTesting([&](views::Widget* w) {
    if (!interrupted && popup->popup_host() &&
        w == popup->popup_host()->GetPopupWidget()) {
      interrupted = true;
      // Simulate native window management hiding the popup before Show()
      // returns to the view that publishes its open state.
      w->Hide();
    }
  }));
  location->FocusLocation(/*is_user_initiated=*/true,
                          /*clear_focus_if_failed=*/true);
  auto* textfield = static_cast<OmniboxViewViews*>(location->omnibox_view());
  textfield->InsertText(
      u"example",
      ui::TextInputClient::InsertTextCursorBehavior::kMoveCursorAfterText);
  ASSERT_TRUE(base::test::RunUntil([&] { return interrupted; }));
  // A subsequent result may show a fresh popup. Every published state must
  // describe the actual presenter, including the interrupted first show.
  EXPECT_EQ(location->GetOmniboxController()->IsPopupOpen(), popup->IsOpen());
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, TextInputThenSpaceSwitch) {
  auto& controller = WorkspaceController::Get();
  const auto original = SpaceIdentity::GetId(browser());
  controller.Create(browser(), "Other", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && SpaceIdentity::GetId(VisibleSpace()) != original;
  }));
  const auto other = SpaceIdentity::GetId(VisibleSpace());
  controller.Select(original);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return VisibleSpace() == browser(); }));
  ASSERT_TRUE(ui_test_utils::BringBrowserWindowToFront(browser()));
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* location = view->GetLocationBarView();
  location->FocusLocation(/*is_user_initiated=*/true,
                          /*clear_focus_if_failed=*/true);
  auto* textfield = static_cast<OmniboxViewViews*>(location->omnibox_view());
  textfield->InsertText(
      u"example",
      ui::TextInputClient::InsertTextCursorBehavior::kMoveCursorAfterText);
  auto* popup = location->GetOmniboxPopupView();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return popup->IsOpen() && !location->in_popup_state_transition();
  }));
  EXPECT_EQ(location->omnibox_view()->GetText(), u"example");
  controller.Select(other);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && SpaceIdentity::GetId(VisibleSpace()) == other;
  }));
  EXPECT_FALSE(location->GetOmniboxController()->IsPopupOpen());
  controller.Select(original);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return VisibleSpace() == browser(); }));
  EXPECT_FALSE(location->GetOmniboxController()->IsPopupOpen());
}

class WorkspaceRestoreBrowserTest : public WorkspaceBrowserTest {
 public:
  WorkspaceRestoreBrowserTest() {
    set_open_about_blank_on_browser_launch(false);
  }
};

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, NewWindowMirrorsMain) {
  auto& controller = WorkspaceController::Get();
  auto* windows = GlobalBrowserCollection::GetInstance();
  const size_t before = windows->GetSize();
  const auto original = SpaceIdentity::GetId(browser());
  ASSERT_FALSE(original.empty());
  auto* tabs = browser()->GetTabStripModel();
  auto* page = tabs->GetActiveWebContents();
  const int tab_count = tabs->count();
  for (int i = 0; i < 3; ++i) {
    chrome::ExecuteCommand(browser(), IDC_NEW_WINDOW);
    EXPECT_EQ(before + 1, windows->GetSize());
    EXPECT_EQ(1u, controller.Spaces().size());
    auto* peer = controller.MirrorPeer(browser());
    ASSERT_TRUE(peer);
    EXPECT_EQ(original, SpaceIdentity::GetId(peer));
    EXPECT_NE(page, peer->GetTabStripModel()->GetActiveWebContents());
    EXPECT_TRUE(browser()->GetWindow()->IsVisible());
    EXPECT_EQ(original, SpaceIdentity::GetId(browser()));
    EXPECT_EQ(tab_count, tabs->count());
    EXPECT_EQ(page, tabs->GetActiveWebContents());
  }
}

BrowserWindowInterface* PrivateWindowFor(Profile* regular) {
  auto* profile = regular->GetPrimaryOTRProfile(/*create_if_needed=*/false);
  if (!profile)
    return nullptr;
  BrowserWindowInterface* result = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetProfile() == profile &&
            candidate->GetType() == BrowserWindowInterface::TYPE_NORMAL)
          result = candidate;
        return !result;
      });
  return result;
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, NewWindowReusesIncognito) {
  auto& controller = WorkspaceController::Get();
  auto* windows = GlobalBrowserCollection::GetInstance();
  const size_t before = windows->GetSize();
  chrome::ExecuteCommand(browser(), IDC_NEW_INCOGNITO_WINDOW);
  auto* incognito = PrivateWindowFor(browser()->GetProfile());
  ASSERT_TRUE(incognito);
  auto* page = incognito->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(page);
  chrome::ExecuteCommand(incognito, IDC_NEW_WINDOW);
  EXPECT_EQ(controller.presented_browser(), browser());
  EXPECT_EQ(before + 1, windows->GetSize());
  chrome::ExecuteCommand(browser(), IDC_NEW_INCOGNITO_WINDOW);
  chrome::ExecuteCommand(incognito, IDC_NEW_INCOGNITO_WINDOW);
  EXPECT_EQ(before + 1, windows->GetSize());
  EXPECT_EQ(1u, controller.Spaces().size());
  EXPECT_EQ(incognito->GetTabStripModel()->count(), 1);
  EXPECT_EQ(incognito->GetTabStripModel()->GetActiveWebContents(), page);
  EXPECT_TRUE(incognito->GetWindow()->IsVisible());
  CloseBrowserSynchronously(incognito);
  EXPECT_EQ(before, windows->GetSize());
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, NewWindowKeepsPrivateProfilesApart) {
  auto& controller = WorkspaceController::Get();
  auto* windows = GlobalBrowserCollection::GetInstance();
  const auto personal_id = SpaceIdentity::GetId(browser());
  controller.Create(browser(), "Work", true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && VisibleSpace() != browser();
  }));
  auto* work = controller.presented_browser();
  const size_t regular_count = windows->GetSize();
  chrome::ExecuteCommand(work, IDC_NEW_INCOGNITO_WINDOW);
  auto* work_private = PrivateWindowFor(work->GetProfile());
  ASSERT_TRUE(work_private);
  EXPECT_FALSE(PrivateWindowFor(browser()->GetProfile()));
  controller.Select(personal_id);
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == browser(); }));
  chrome::ExecuteCommand(browser(), IDC_NEW_INCOGNITO_WINDOW);
  auto* personal_private = PrivateWindowFor(browser()->GetProfile());
  ASSERT_TRUE(personal_private);
  ASSERT_NE(work_private, personal_private);
  chrome::ExecuteCommand(work_private, IDC_NEW_WINDOW);
  EXPECT_EQ(controller.presented_browser(), browser());
  chrome::ExecuteCommand(browser(), IDC_NEW_INCOGNITO_WINDOW);
  EXPECT_EQ(regular_count + 2, windows->GetSize());
  EXPECT_EQ(controller.Spaces().size(), 2u);
  EXPECT_EQ(PrivateWindowFor(work->GetProfile()), work_private);
  EXPECT_EQ(PrivateWindowFor(browser()->GetProfile()), personal_private);
  CloseBrowserSynchronously(personal_private);
  CloseBrowserSynchronously(work_private);
}

IN_PROC_BROWSER_TEST_F(WorkspaceBrowserTest, NewWindowInIsolatedProfile) {
  auto& controller = WorkspaceController::Get();
  controller.Create(browser(), "Work", true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* current = VisibleSpace();
    return current && current->GetProfile() != browser()->GetProfile();
  }));
  auto* work = VisibleSpace();
  auto* profile = work->GetProfile();
  auto* windows = GlobalBrowserCollection::GetInstance();
  const size_t before = windows->GetSize();
  chrome::ExecuteCommand(work, IDC_NEW_WINDOW);
  EXPECT_EQ(windows->GetSize(), before + 1);
  auto* peer = controller.MirrorPeer(work);
  ASSERT_TRUE(peer);
  EXPECT_EQ(peer->GetProfile(), profile);
  auto closing = peer->GetWeakPtr();
  peer->GetWindow()->Close();
  ASSERT_TRUE(base::test::RunUntil([&] { return !closing; }));
  EXPECT_EQ(controller.presented_browser(), work);

  // Callers explicitly requesting a separate window still get one.
  auto* window = chrome::OpenEmptyWindow(profile);
  ASSERT_TRUE(window);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return window->GetWindow()->IsVisible(); }));
  chrome::ExecuteCommand(window, IDC_NEW_WINDOW);
  EXPECT_EQ(windows->GetSize(), before + 1);
  EXPECT_EQ(window->GetProfile(), profile);
  EXPECT_TRUE(SpaceIdentity::GetId(window).empty());
  EXPECT_EQ(controller.Spaces().size(), 2u);
  EXPECT_EQ(controller.presented_browser(), work);
  EXPECT_FALSE(browser()->GetWindow()->IsVisible());
  EXPECT_TRUE(work->GetWindow()->IsVisible());
  EXPECT_EQ(profile->GetPrefs()->GetString("personal.last_active_space"),
            SpaceIdentity::GetId(work));
  CloseBrowserSynchronously(window);
  EXPECT_EQ(controller.Spaces().size(), 2u);
}

IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest, PRE_QuickLookup) {
  auto& controller = WorkspaceController::Get();
  auto* profile = browser()->GetProfile();
  SessionStartupPref::SetStartupPref(profile,
                                     SessionStartupPref(SessionStartupPref::LAST));
  controller.Create(browser(), "Lookup", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && VisibleSpace() != browser();
  }));
  auto* active = controller.presented_browser();
  ASSERT_EQ(profile, active->GetProfile());
  ASSERT_TRUE(OpenQuickWindow(active));
  BrowserWindowInterface* lookup = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetType() == BrowserWindowInterface::TYPE_POPUP)
          lookup = candidate;
        return true;
      });
  ASSERT_TRUE(lookup);
  EXPECT_EQ(active->GetProfile(), lookup->GetProfile());
  EXPECT_TRUE(SpaceIdentity::GetId(lookup).empty());
  ASSERT_TRUE(embedded_test_server()->Start());
  ASSERT_TRUE(content::NavigateToURL(
      lookup->GetTabStripModel()->GetActiveWebContents(),
      embedded_test_server()->GetURL("/title1.html?temporary-lookup")));
}

IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest, QuickLookup) {
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !SessionRestore::IsRestoring(browser()->GetProfile()) &&
           WorkspaceController::Get().presented_browser();
  }));
  EXPECT_EQ(WorkspaceController::Get().Spaces().size(), 2u);
  GlobalBrowserCollection::GetInstance()->ForEach(
      [](BrowserWindowInterface* candidate) {
        EXPECT_NE(candidate->GetType(), BrowserWindowInterface::TYPE_POPUP);
        auto* tabs = candidate->GetTabStripModel();
        for (int i = 0; i < tabs->count(); ++i) {
          EXPECT_NE(tabs->GetWebContentsAt(i)->GetVisibleURL().query(),
                    "temporary-lookup");
        }
        return true;
      });
}

IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest, PRE_StandaloneWindow) {
  auto& controller = WorkspaceController::Get();
  SessionStartupPref::SetStartupPref(
      browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  controller.Rename(browser(), "Main");
  controller.Create(browser(), "Space", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() && VisibleSpace() != browser();
  }));
  auto* active = controller.presented_browser();
  auto* other = chrome::OpenEmptyWindow(active->GetProfile());
  ASSERT_TRUE(other);
  ASSERT_TRUE(content::NavigateToURL(
      other->GetTabStripModel()->GetActiveWebContents(),
      GURL("chrome://version/")));
  EXPECT_EQ(controller.Spaces().size(), 2u);
  EXPECT_EQ(controller.presented_browser(), active);
}

IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest, StandaloneWindow) {
  auto& controller = WorkspaceController::Get();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !SessionRestore::IsRestoring(browser()->GetProfile()) &&
           controller.presented_browser();
  }));
  EXPECT_EQ(controller.Spaces().size(), 2u);
  EXPECT_EQ(controller.SpaceForBrowser(controller.presented_browser()).name,
            "Space");
  int standalone = 0;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
            candidate->GetProfile() == browser()->GetProfile() &&
            SpaceIdentity::GetId(candidate).empty()) {
          ++standalone;
          EXPECT_TRUE(candidate->GetWindow()->IsVisible());
          EXPECT_FALSE(UseShell(candidate));
          auto* tab = candidate->GetTabStripModel()->GetActiveWebContents();
          EXPECT_EQ(tab->GetVisibleURL(), GURL("chrome://version/"));
        }
        return true;
      });
  EXPECT_EQ(standalone, 1);
  auto* selected = controller.presented_browser();
  auto* windows = GlobalBrowserCollection::GetInstance();
  const size_t before = windows->GetSize();
  chrome::ExecuteCommand(selected, IDC_NEW_WINDOW);
  EXPECT_EQ(windows->GetSize(), before + 1);
  EXPECT_TRUE(controller.MirrorPeer(selected));
  EXPECT_EQ(controller.Spaces().size(), 2u);
}

IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest, PRE_DeletedSpaceStaysGone) {
  auto& controller = WorkspaceController::Get();
  SessionStartupPref::SetStartupPref(
      browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  controller.Rename(browser(), "Keep me");
  controller.Create(browser(), "Discard me", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* current = VisibleSpace();
    return current && current != browser() &&
           current->GetTabStripModel()->GetActiveWebContents() &&
           !current->GetTabStripModel()->GetActiveWebContents()->IsLoading();
  }));
  auto* second = VisibleSpace();
  ASSERT_EQ("",
            controller.DeleteEmptySpace(second, SpaceIdentity::GetId(second)));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleSpace() == browser() && controller.Spaces().size() == 1;
  }));
}
IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest, DeletedSpaceStaysGone) {
  auto& controller = WorkspaceController::Get();
  ASSERT_EQ(1u, controller.Spaces().size());
  EXPECT_EQ("Keep me", controller.SpaceForBrowser(browser()).name);
}

IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest, PRE_MirrorSharedRestore) {
  SessionStartupPref::SetStartupPref(
      browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  ASSERT_TRUE(embedded_test_server()->Start());
  auto* tabs = browser()->GetTabStripModel();
  const auto url = embedded_test_server()->GetURL("/title1.html");
  ASSERT_TRUE(content::NavigateToURL(tabs->GetActiveWebContents(), url));
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  auto* page = tabs->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(page, url));
  auto& ws = WorkspaceController::Get();
  const auto id = TabIdentity::GetId(page);
  ASSERT_TRUE(ws.OpenMirror(browser()));
  auto* peer = ws.MirrorPeer(browser());
  ASSERT_TRUE(peer);
  ASSERT_TRUE(ws.SelectMirrorTab(peer, id));
  auto* copy = peer->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(copy));
  EXPECT_EQ(id, TabIdentity::GetId(copy));
  EXPECT_EQ(3, tabs->count() + peer->GetTabStripModel()->count());
}

IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest, MirrorSharedRestore) {
  auto* profile = browser()->GetProfile();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !SessionRestore::IsRestoring(profile); }));
  auto& ws = WorkspaceController::Get();
  ASSERT_TRUE(ws.presented_browser());
  EXPECT_FALSE(ws.other_window());
  auto* tabs = ws.presented_browser()->GetTabStripModel();
  // Two deliberate tabs at the same URL, plus one temporary view at quit.
  ASSERT_EQ(2, tabs->count());
  EXPECT_EQ(tabs->GetWebContentsAt(0)->GetVisibleURL(),
            tabs->GetWebContentsAt(1)->GetVisibleURL());
  EXPECT_NE(TabIdentity::GetId(tabs->GetWebContentsAt(0)),
            TabIdentity::GetId(tabs->GetWebContentsAt(1)));
}

IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest, PRE_MirrorRestoreOnce) {
  auto& ws = WorkspaceController::Get();
  auto* first = browser();
  SessionStartupPref::SetStartupPref(
      first->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  auto* tabs = first->GetTabStripModel();
  for (const char* page : {"A", "B", "C"}) {
    if (*page != 'A') {
      chrome::NewTab(first, NewTabTypes::kNewTabCommand);
    }
    ASSERT_TRUE(
        content::NavigateToURL(tabs->GetActiveWebContents(),
                               GURL(std::string("data:text/html,") + page)));
  }
  ASSERT_TRUE(ws.OpenMirror(first));
  auto* second = ws.MirrorPeer(first);
  ASSERT_TRUE(second);
  EXPECT_EQ(1u, ws.Spaces().size());
  EXPECT_EQ(2, tabs->count());
  EXPECT_EQ(1, second->GetTabStripModel()->count());
  ASSERT_TRUE(RunSplitAction(first,
                             TabIdentity::GetId(tabs->GetWebContentsAt(0)),
                             SplitAction::kBesideCurrent));
  base::ScopedAllowBlockingForTesting allow;
  ASSERT_TRUE(
      base::WriteFile(first->GetProfile()->GetPath().AppendASCII("mirror-id"),
                      SpaceIdentity::GetId(first)));
}
IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest, MirrorRestoreOnce) {
  auto* profile = browser()->GetProfile();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !SessionRestore::IsRestoring(profile); }));
  auto& ws = WorkspaceController::Get();
  std::string id;
  {
    base::ScopedAllowBlockingForTesting allow;
    ASSERT_TRUE(base::ReadFileToString(
        profile->GetPath().AppendASCII("mirror-id"), &id));
  }
  EXPECT_EQ(1u, ws.Spaces().size());
  EXPECT_FALSE(ws.other_window());
  ASSERT_TRUE(ws.presented_browser());
  EXPECT_EQ(id, SpaceIdentity::GetId(ws.presented_browser()));
  auto* tabs = ws.presented_browser()->GetTabStripModel();
  ASSERT_EQ(3, tabs->count());
  int pairs = 0;
  std::set<std::string> pages;
  for (int i = 0; i < 3; i++) {
    pages.insert(tabs->GetWebContentsAt(i)->GetVisibleURL().spec());
    if (tabs->GetSplitForTab(i)) {
      ++pairs;
    }
  }
  EXPECT_EQ(2, pairs);
  EXPECT_EQ((std::set<std::string>{"data:text/html,A", "data:text/html,B",
                                   "data:text/html,C"}),
            pages);
}

IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest,
                       PRE_SpaceWindowsRestoreOnce) {
  auto& workspace = WorkspaceController::Get();
  auto* first = browser();
  SessionStartupPref::SetStartupPref(
      first->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  auto* strip = first->GetTabStripModel();
  ASSERT_TRUE(
      content::NavigateToURL(strip->GetActiveWebContents(),
                             GURL("data:text/html,<title>Left</title>left")));
  const auto id = TabIdentity::GetId(strip->GetActiveWebContents());
  chrome::NewTab(first, NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(
      content::NavigateToURL(strip->GetActiveWebContents(),
                             GURL("data:text/html,<title>Right</title>right")));
  ASSERT_TRUE(RunSplitAction(first, id, SplitAction::kBesideCurrent));
  workspace.Create(first, "Reading", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return workspace.presented_browser() && !first->GetWindow()->IsVisible();
  }));
  auto* reading = workspace.presented_browser();
  ASSERT_TRUE(content::NavigateToURL(
      reading->GetTabStripModel()->GetActiveWebContents(),
      GURL("data:text/html,<title>Reading</title>reading")));
  workspace.OpenAlongside(reading, SpaceIdentity::GetId(first));
  ASSERT_EQ(reading, workspace.other_window());
  ASSERT_EQ(first, workspace.presented_browser());
  base::RunLoop().RunUntilIdle();
  ASSERT_EQ(
      SpaceIdentity::GetId(first),
      first->GetProfile()->GetPrefs()->GetString("personal.last_active_space"));
  base::ScopedAllowBlockingForTesting allow;
  ASSERT_TRUE(
      base::WriteFile(first->GetProfile()->GetPath().AppendASCII("pair-owner"),
                      SpaceIdentity::GetId(first)));
}
IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest, SpaceWindowsRestoreOnce) {
  auto* profile = browser()->GetProfile();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !SessionRestore::IsRestoring(profile); }));
  auto& workspace = WorkspaceController::Get();
  std::string owner;
  {
    base::ScopedAllowBlockingForTesting allow;
    ASSERT_TRUE(base::ReadFileToString(
        profile->GetPath().AppendASCII("pair-owner"), &owner));
  }
  ASSERT_EQ(2u, workspace.Spaces().size());
  ASSERT_TRUE(workspace.presented_browser());
  EXPECT_EQ(owner, SpaceIdentity::GetId(workspace.presented_browser()));
  EXPECT_FALSE(workspace.other_window());
  int visible = 0, windows = 0, pairs = 0;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* window) {
        if (window->GetProfile() != profile ||
            window->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
          return true;
        }
        ++windows;
        visible += window->GetWindow()->IsVisible();
        auto* strip = window->GetTabStripModel();
        if (SpaceIdentity::GetId(window) == owner) {
          ++pairs;
          EXPECT_EQ(2, strip->count());
          if (strip->count() == 2) {
            EXPECT_TRUE(strip->GetSplitForTab(0));
            EXPECT_EQ(strip->GetSplitForTab(0), strip->GetSplitForTab(1));
          }
        } else {
          EXPECT_EQ(1, strip->count());
          EXPECT_EQ(GURL("data:text/html,<title>Reading</title>reading"),
                    strip->GetActiveWebContents()->GetVisibleURL());
        }
        return true;
      });
  EXPECT_EQ(2, windows);
  EXPECT_EQ(1, visible);
  EXPECT_EQ(1, pairs);
}

IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest, PRE_RestoresSelectedSpace) {
  auto& controller = WorkspaceController::Get();
  const auto original = SpaceIdentity::GetId(browser());
  ASSERT_EQ(controller.Spaces().size(), 1u);
  SessionStartupPref::SetStartupPref(
      browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  controller.Create(browser(), "Other", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* visible = VisibleSpace();
    return visible && SpaceIdentity::GetId(visible) != original;
  }));
  controller.Select(original);
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* visible = VisibleSpace();
    return visible && SpaceIdentity::GetId(visible) == original;
  }));
  base::ScopedAllowBlockingForTesting allow_file_fixture;
  ASSERT_TRUE(base::WriteFile(
      browser()->GetProfile()->GetPath().AppendASCII("expected-space"),
      original));
}

IN_PROC_BROWSER_TEST_F(WorkspaceRestoreBrowserTest, RestoresSelectedSpace) {
  auto* profile = browser()->GetProfile();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !SessionRestore::IsRestoring(profile); }));
  std::string expected;
  base::ScopedAllowBlockingForTesting allow_file_fixture;
  ASSERT_TRUE(base::ReadFileToString(
      profile->GetPath().AppendASCII("expected-space"), &expected));
  ASSERT_FALSE(expected.empty());
  ASSERT_TRUE(VisibleSpace());
  EXPECT_EQ(SpaceIdentity::GetId(VisibleSpace()), expected);
  EXPECT_EQ(WorkspaceController::Get().Spaces().size(), 2u);
}
}  // namespace
}  // namespace personal
