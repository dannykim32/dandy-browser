// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/workspace.h"

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>

#include "base/auto_reset.h"
#include "base/check_op.h"
#include "base/command_line.h"
#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/no_destructor.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/lifetime/application_lifetime_desktop.h"
#include "chrome/browser/lifetime/termination_notification.h"
#include "chrome/browser/prefs/incognito_mode_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_attributes_entry.h"
#include "chrome/browser/profiles/profile_attributes_storage.h"
#include "chrome/browser/profiles/profile_avatar_icon_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/extensions/extensions_container.h"
#include "chrome/browser/ui/location_bar/location_bar.h"
#include "chrome/browser/ui/startup/startup_tab.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_controller.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/grit/branded_strings.h"
#include "components/performance_manager/public/graph/page_node.h"
#include "components/performance_manager/public/performance_manager.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/tabs/public/tab_interface.h"
#include "components/web_modal/web_modal_utils.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/web_contents.h"
#include "personal/github_folder.h"
#include "personal/identity.h"
#include "personal/model_frame_snapshot.h"
#include "personal/profile_directory.h"
#include "ui/base/base_window.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/display/screen.h"
#include "ui/views/widget/widget.h"

namespace personal {
namespace {
size_t organization_drag_holds = 0;

// AppKit orders a window before Chromium receives the compositor frame for
// its new size. IsVisible() can be true with zero alpha. Wait asynchronously
// for that frame before hiding or deleting the window underneath. Follow the
// latest selection so A → B → C does not drop A while both B and C are clear.
// Callers revalidate ownership and visibility before changing either window.
void WaitForSpaceFrame(base::OnceClosure ready,
                       base::TimeTicks deadline = base::TimeTicks::Now() +
                                                  base::Seconds(2)) {
  auto* target = WorkspaceController::Get().presented_browser();
  if (!target || target->IsDeleteScheduled() ||
      !target->GetWindow()->IsVisible() ||
      !NativeWindowWaitingForFrame(target) ||
      base::TimeTicks::Now() >= deadline) {
    std::move(ready).Run();
    return;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, base::BindOnce(&WaitForSpaceFrame, std::move(ready), deadline),
      base::Milliseconds(8));
}

void AfterWindowOrder(base::ScopedClosureRunner animation,
                      base::OnceClosure finish) {
  animation.RunAndReset();
  WaitForSpaceFrame(std::move(finish));
}

void AfterSpaceSelection(base::OnceCallback<void(bool)> finish, bool switched) {
  if (!switched) {
    std::move(finish).Run(false);
    return;
  }
  WaitForSpaceFrame(base::BindOnce(std::move(finish), true));
}

bool PreviewIsOpen(const base::WeakPtr<BrowserWindowInterface>& preview) {
  // Native destruction can lag an irreversible close, notably on macOS.
  return preview && !preview->IsDeleteScheduled();
}
bool Eligible(BrowserWindowInterface* browser) {
  return browser && browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         browser->GetProfile()->IsRegularProfile() &&
         !SpaceIdentity::IsStandalone(browser);
}
bool SafeToLeave(BrowserWindowInterface* browser) {
  if (organization_drag_holds)
    return false;
  if (!browser || !browser->GetWindow())
    return true;
  if (auto* vertical = tabs::VerticalTabStripStateController::From(browser);
      vertical && vertical->IsResizing())
    return false;
  if (browser->GetWindow()->IsFullscreen() || TabDragController::IsActive() ||
      NativeWindowIsBusy(browser))
    return false;
  for (auto* tab : browser->GetAllTabInterfaces()) {
    if (!tab->CanShowModalUI() ||
        web_modal::WebContentsHasActiveWebModal(tab->GetContents()))
      return false;
  }
  return true;
}
std::string EmptySpaceError(BrowserWindowInterface* browser,
                            const std::string& id) {
  if (WorkspaceController::Get().MirrorPeer(browser)) {
    return "Return to one window before deleting this Space.";
  }
  if (!Eligible(browser) || id.empty() || SpaceIdentity::GetId(browser) != id ||
      browser->IsDeleteScheduled() || !SafeToLeave(browser))
    return "Finish switching Spaces or close any dialogs, then try again.";
  auto* tabs = browser->GetTabStripModel();
  if (tabs->count() != 1 || tabs->IsTabPinned(0) || tabs->GetTabGroupForTab(0))
    return "Close your tabs first. Leave just one blank New Tab.";
  auto* page = tabs->GetWebContentsAt(0);
  const auto& url = page->GetLastCommittedURL();
  if ((!url.IsAboutBlank() && url != GURL("chrome://newtab/") &&
       url != GURL("chrome://new-tab-page/")) ||
      page->GetController().GetEntryCount() > 1 ||
      page->GetController().GetPendingEntry() || page->IsBeingCaptured() ||
      page->NeedToFireBeforeUnload())
    return "Open a new tab and close the other tabs first.";
  auto* profile = browser->GetProfile();
  OrganizationModel model;
  std::string error;
  if (!ReadOrganization(profile->GetPrefs(), id, &model, &error))
    return "Couldn’t verify this Space’s saved items.";
  for (const auto& node : model.snapshot())
    if (node.kind == Node::Kind::kFolder || node.saved || node.favorite ||
        !node.saved_url.empty())
      return "Remove your folders, pins and Favorites first.";
  if (const auto* spaces =
          profile->GetPrefs()->GetDict(kGitHubPref).FindDict("spaces");
      spaces && spaces->FindBool(id).value_or(false))
    return "Hide the GitHub PR folder first.";
  return {};
}
bool ValidTheme(std::string_view theme) {
  return theme.empty() || theme == "lavender" || theme == "mint" ||
         theme == "sky" || theme == "rose" || theme == "sand";
}
bool ValidIcon(std::string_view icon) {
  return icon.empty() || icon == "work" || icon == "globe" ||
         icon == "book" || icon == "home" || icon == "code";
}
bool OpenExternalTab(BrowserWindowInterface* browser, const GURL& url) {
  if (!browser || !url.is_valid() || !url.SchemeIsHTTPOrHTTPS())
    return false;
  if (ActivateMatchingWebTab(browser, url))
    return true;
  content::OpenURLParams params(url, content::Referrer(),
                                WindowOpenDisposition::kNewForegroundTab,
                                ui::PAGE_TRANSITION_AUTO_TOPLEVEL, false);
  return browser->OpenURL(params, {}) != nullptr;
}
void SaveSpaces(base::span<const Space> spaces) {
  const auto& saved = g_browser_process->local_state()->GetDict(kSpacesPref);
  auto dict = saved.Clone();
  // Normalize existing ordering in one transaction. Legacy entries retain
  // their old catalog order; new spaces append instead of reshuffling the dock
  // according to their random UUIDs. Preserve unknown per-space fields.
  std::vector<std::pair<int, std::string>> ordered;
  for (const auto [id, value] : saved) {
    const auto* entry = value.GetIfDict();
    const auto order = entry ? entry->FindInt("order") : std::nullopt;
    ordered.emplace_back(
        order && *order >= 0 ? *order : std::numeric_limits<int>::max(), id);
  }
  std::ranges::sort(ordered);
  int next = 0;
  for (const auto& [order, id] : ordered) {
    if (auto* entry = dict.FindDict(id))
      entry->Set("order", next++);
  }
  for (const Space& space : spaces) {
    const auto* previous = dict.FindDict(space.id);
    auto value = previous ? previous->Clone() : base::DictValue();
    value.Set("name", space.name);
    value.Set("profile", space.profile_directory);
    value.Set("theme", space.theme);
    value.Set("icon", space.icon);
    if (space.fetch_site_icons)
      value.Set("fetch_site_icons", true);
    else
      value.Remove("fetch_site_icons");
    if (space.smart_tab_names)
      value.Set("smart_tab_names", true);
    else
      value.Remove("smart_tab_names");
    if (!value.FindInt("order"))
      value.Set("order", next++);
    dict.Set(space.id, std::move(value));
  }
  if (dict != saved)
    g_browser_process->local_state()->SetDict(kSpacesPref, std::move(dict));
}
void SaveSpace(const Space& space) {
  SaveSpaces(base::span_from_ref(space));
}
}  // namespace

bool WorkspaceController::PublishImportedSpaces(
    Profile* profile,
    const std::vector<Space>& spaces) {
  if (shutting_down_ || !profile || !profile->IsRegularProfile() ||
      spaces.empty())
    return false;
  auto directory = profile->GetPath().BaseName().AsUTF8Unsafe();
  const auto& catalog = g_browser_process->local_state()->GetDict(kSpacesPref);
  for (const auto [id, entry] : catalog) {
    if (entry.is_dict() && entry.GetDict().FindString("profile") &&
        *entry.GetDict().FindString("profile") == directory)
      return false;
  }
  std::set<std::string> ids;
  for (const auto& space : spaces) {
    if (space.profile_directory != directory || !IsValidSpaceName(space.name) ||
        !ValidTheme(space.theme) || !ValidIcon(space.icon) ||
        !base::Uuid::ParseLowercase(space.id).is_valid() ||
        catalog.contains(space.id) || !ids.insert(space.id).second ||
        !profile->GetPrefs()->GetDict(kOrganizationPref).contains(space.id))
      return false;
  }
  SaveSpaces(spaces);
  changed_.Notify();
  return true;
}

bool CanChangeTabLayout(BrowserWindowInterface* browser) {
  return Eligible(browser) && browser->GetWindow() &&
         browser->GetWindow()->IsVisible() && SafeToLeave(browser);
}

bool WorkspaceController::CanChangeAssistantTabs(
    BrowserWindowInterface* browser) const {
  return !shutting_down_ && !closing_all_ && !joining_ && closing_id_.empty() &&
         Eligible(browser) && !browser->IsDeleteScheduled() &&
         browser->GetWindow() &&
         browser->GetTabStripModel()->GetActiveWebContents() &&
         SafeToLeave(browser);
}

bool ActivateMatchingWebTab(BrowserWindowInterface* browser, const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.has_username() ||
      url.has_password() || !Eligible(browser) || browser->IsDeleteScheduled())
    return false;

  // Check the local strip first. A mirror may own the other live pages.
  // Match the complete canonical URL, including query and fragment. Never
  // expose an assistant's scratch page or revive an error/POST response.
  auto match_in = [&](TabStripModel* tabs) -> int {
    const int active = tabs->active_index();
    int match = TabStripModel::kNoTab;
    for (int i = 0; i < tabs->count(); ++i) {
      auto* page = tabs->GetWebContentsAt(i);
      if (page->GetVisibleURL() != url || page->IsCrashed() ||
          page->IsBeingDestroyed() || IsModelTaskTab(page)) {
        continue;
      }
      auto& controller = page->GetController();
      auto* pending = controller.GetPendingEntry();
      auto* entry = pending ? pending : controller.GetLastCommittedEntry();
      if (!entry || entry->GetURL() != url || entry->GetHasPostData() ||
          entry->GetPageType() != content::PAGE_TYPE_NORMAL) {
        continue;
      }
      if (active == i) {
        return i;
      }
      if (match == TabStripModel::kNoTab) {
        match = i;
      }
    }
    return match;
  };
  auto* tabs = browser->GetTabStripModel();
  const int local = match_in(tabs);
  if (local >= 0) {
    if (local != tabs->active_index()) {
      tabs->ActivateTabAt(local);
    }
    return true;
  }
  auto& ws = WorkspaceController::Get();
  auto* peer = ws.MirrorPeer(browser);
  if (!peer) {
    return false;
  }
  auto* remote = peer->GetTabStripModel();
  const int match = match_in(remote);
  return match >= 0 &&
         ws.SelectMirrorTab(
             browser, TabIdentity::GetId(remote->GetWebContentsAt(match)));
}

bool ReuseUserLink(BrowserWindowInterface* browser,
                   content::WebContents* source,
                   const content::OpenURLParams& params) {
  // Blink adds its standard upgrade preference even to an ordinary
  // Command-click. Do not coalesce requests with other custom headers.
  if (!source || !params.user_gesture || params.post_data ||
      (params.is_renderer_initiated && !params.started_from_context_menu &&
       params.triggering_event_info !=
           blink::mojom::TriggeringEventInfo::kFromTrustedEvent) ||
      (!params.extra_headers.empty() &&
       !base::EqualsCaseInsensitiveASCII(params.extra_headers,
                                         "Upgrade-Insecure-Requests: 1")) ||
      !params.redirect_chain.empty() || params.has_rel_opener ||
      params.is_service_worker_open_window || params.started_by_ad ||
      params.should_replace_current_entry ||
      params.internal_scroll_to_text_fragment ||
      !params.href_translate.empty() ||
      (params.disposition != WindowOpenDisposition::kNewForegroundTab &&
       params.disposition != WindowOpenDisposition::kNewBackgroundTab) ||
      !ui::PageTransitionCoreTypeIs(params.transition,
                                    ui::PAGE_TRANSITION_LINK) ||
      IsModelTaskTab(source) || !CanChangeTabLayout(browser) ||
      source != browser->GetTabStripModel()->GetActiveWebContents())
    return false;
  return ActivateMatchingWebTab(browser, params.url);
}

bool IsValidSpaceName(std::string_view name) {
  return !base::TrimWhitespaceASCII(name, base::TRIM_ALL).empty() &&
         name.size() <= 200 && base::IsStringUTF8(name) &&
         name.find_first_of("\r\n\t") == std::string::npos;
}

WorkspaceController::WorkspaceController() {
  observation_.Observe(GlobalBrowserCollection::GetInstance());
  closing_subscription_ =
      chrome::AddClosingAllBrowsersCallback(base::BindRepeating(
          [](WorkspaceController* self, bool closing) {
            self->closing_all_ = closing;
            if (!closing) {
              self->RememberPresentedSpace();
            }
          },
          base::Unretained(this)));
  termination_subscription_ =
      browser_shutdown::AddAppTerminatingCallback(base::BindOnce(
          &WorkspaceController::OnAppTerminating, base::Unretained(this)));
}
WorkspaceController::~WorkspaceController() = default;
base::ScopedClosureRunner WorkspaceController::PreventSwitchingDuringDrag() {
  ++organization_drag_holds;
  return base::ScopedClosureRunner(base::BindOnce([] {
    CHECK_GT(organization_drag_holds, 0u);
    --organization_drag_holds;
  }));
}
void WorkspaceController::RememberPresentedSpace() {
  // macOS can focus the other window while closing the app. That is not a
  // Space selection. If a beforeunload dialog cancels quit, resume recording.
  if (!closing_all_ && !shutting_down_ && presented_ &&
      !presented_->IsDeleteScheduled()) {
    presented_->GetProfile()->GetPrefs()->SetString(
        "personal.last_active_space", SpaceIdentity::GetId(presented_));
  }
}
void WorkspaceController::OnAppTerminating() {
  shutting_down_ = true;
  ++operation_;  // Invalidate pending asynchronous profile loads.
  presented_ = nullptr;
  other_window_.reset();
  window_request_.reset();
  // The process-lifetime controller must release this reference before
  // GlobalFeatures destroys the browser collection.
  observation_.Reset();
}
base::CallbackListSubscription WorkspaceController::Observe(
    base::RepeatingClosure callback) {
  return changed_.Add(std::move(callback));
}
WorkspaceController& WorkspaceController::Get() {
  static auto* instance = new WorkspaceController;
  return *instance;
}
bool WorkspaceController::FocusWindowForCommand(Profile* target) {
  if (shutting_down_ || target->ShutdownStarted())
    return false;

  const bool regular = target->IsRegularProfile();
  if (regular) {
    if (IncognitoModePrefs::ShouldOpenSubsequentBrowsersInIncognito(
            *base::CommandLine::ForCurrentProcess(), target))
      return false;
  } else if (!target->IsIncognitoProfile() || !target->IsPrimaryOTRProfile() ||
             !IncognitoModePrefs::IsIncognitoAllowed(target)) {
    return false;
  }

  // A regular command reveals the selected Space, even from a private
  // window. It carries no navigation or tab data across profile boundaries.
  // A private command must match the exact off-the-record context.
  auto usable = [](BrowserWindowInterface* browser) {
    return browser && !browser->IsDeleteScheduled() &&
           !browser->GetProfile()->ShutdownStarted() &&
           browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
           !browser->GetTabStripModel()->empty();
  };
  BrowserWindowInterface* window = nullptr;
  if (regular && usable(presented_)) {
    window = presented_;
  } else {
    // A closed main window can leave other Spaces parked. Prefer the most
    // recently used one from this profile before creating another window.
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* candidate) {
          if (!usable(candidate) || candidate->GetProfile() != target ||
              (regular && SpaceIdentity::GetId(candidate).empty()))
            return true;
          window = candidate;
          return false;
        },
        BrowserCollection::Order::kActivation);
  }
  if (!window)
    return false;

  // Show activates a hidden window through the normal presentation guard.
  // Avoid ordering the already-active window again on every key repeat.
  auto* native = window->GetWindow();
  if (native->IsMinimized())
    native->Restore();
  else if (!native->IsVisible())
    native->Show();
  else if (!native->IsActive())
    native->Activate();
  return true;
}

std::vector<Space> WorkspaceController::Spaces() {
  std::vector<Space> spaces;
  auto* manager = g_browser_process->profile_manager();
  for (const auto [id, value] :
       g_browser_process->local_state()->GetDict(kSpacesPref)) {
    const auto* dict = value.GetIfDict();
    if (!dict || !base::Uuid::ParseLowercase(id).is_valid())
      continue;
    const auto* name = dict->FindString("name");
    const auto* directory = dict->FindString("profile");
    if (!name || !directory || !IsValidSpaceName(*name))
      continue;
    if (!IsProfileDirectoryComponent(*directory) ||
        !base::IsStringUTF8(*directory))
      continue;
    const auto relative = base::FilePath::FromUTF8Unsafe(*directory);
    if (relative.IsAbsolute() || relative.ReferencesParent() ||
        relative.BaseName() != relative)
      continue;
    auto path = manager->user_data_dir().Append(relative);
    if (!manager->GetProfileAttributesStorage().GetProfileAttributesWithPath(
            path))
      continue;
    const auto* theme = dict->FindString("theme");
    const auto* icon = dict->FindString("icon");
    spaces.push_back({id, *name, *directory,
                      theme && ValidTheme(*theme) ? *theme : "",
                      icon && ValidIcon(*icon) ? *icon : ""});
    spaces.back().fetch_site_icons =
        dict->FindBool("fetch_site_icons").value_or(false);
    spaces.back().smart_tab_names =
        dict->FindBool("smart_tab_names").value_or(false);
  }
  const auto& catalog = g_browser_process->local_state()->GetDict(kSpacesPref);
  const auto order = [&](const Space& space) {
    const auto* entry = catalog.FindDict(space.id);
    const auto position = entry ? entry->FindInt("order") : std::nullopt;
    return position && *position >= 0 ? *position
                                      : std::numeric_limits<int>::max();
  };
  std::stable_sort(
      spaces.begin(), spaces.end(),
      [&](const Space& a, const Space& b) { return order(a) < order(b); });
  // Reserve deliberate choices before assigning unused dock glyphs to
  // imported Spaces. Keep the catalog (and the rename field) untouched.
  std::set<std::string> used;
  std::map<std::string, int> counts;
  for (auto& space : spaces) {
    ++counts[space.name];
    if (!space.icon.empty()) {
      used.insert(space.icon);
    } else if (space.name == "Personal" || space.name == "Work") {
      space.automatic_icon = space.name == "Personal" ? "globe" : "work";
      used.insert(space.automatic_icon);
    }
  }
  std::map<std::string, int> seen;
  for (auto& space : spaces) {
    if (counts[space.name] > 1)
      space.duplicate_number = ++seen[space.name];
    if (!space.icon.empty() || !space.automatic_icon.empty())
      continue;
    const auto name = base::ToLowerASCII(space.name);
    const char* preferred = name == "engineering" || name == "development"
                                ? "code"
                            : name == "admin" ? "work"
                                              : "book";
    for (const char* glyph :
         {preferred, "book", "home", "code", "work", "globe"}) {
      if (used.insert(glyph).second) {
        space.automatic_icon = glyph;
        break;
      }
    }
  }
  return spaces;
}
Space WorkspaceController::SpaceForBrowser(BrowserWindowInterface* browser) {
  const auto id = SpaceIdentity::GetId(browser);
  const auto directory =
      browser->GetProfile()->GetPath().BaseName().AsUTF8Unsafe();
  for (const auto& space : Spaces())
    if (space.id == id && space.profile_directory == directory)
      return space;
  return {id, directory == "Default" ? "Personal" : "Space", directory,
          "", ""};
}
std::string WorkspaceController::AccountName(BrowserWindowInterface* browser) {
  if (browser->GetProfile()->GetPath().BaseName().AsUTF8Unsafe() == "Default")
    return "Personal";
  auto* entry =
      g_browser_process->profile_manager()
          ->GetProfileAttributesStorage()
          .GetProfileAttributesWithPath(browser->GetProfile()->GetPath());
  return entry ? base::UTF16ToUTF8(entry->GetName())
               : SpaceForBrowser(browser).name;
}
std::u16string SpaceWindowTitle(BrowserWindowInterface* browser,
                                std::u16string page_title) {
  return base::StrCat(
      {page_title, u" · ",
       base::UTF8ToUTF16(
           WorkspaceController::Get().SpaceForBrowser(browser).DisplayName()),
       u" · ", l10n_util::GetStringUTF16(IDS_PRODUCT_NAME)});
}
std::optional<base::ScopedClosureRunner> WorkspaceController::BeginPresentation(
    BrowserWindowInterface* browser,
    bool activate) {
  if (shutting_down_)
    return std::nullopt;
  if (!Eligible(browser))
    return base::ScopedClosureRunner();
  // Describing the sidebar must not register a provisional window. Register
  // only when Chromium actually
  // requests presentation, or when the user explicitly creates a space.
  const auto space = SpaceForBrowser(browser);
  if (!space.id.empty())
    SaveSpace(space);
  if (presented_ == browser)
    return base::ScopedClosureRunner();
  const bool alongside =
      window_request_ && window_request_->operation == operation_ &&
      presented_ && window_request_->source.get() == presented_ &&
      !other_window_ && window_request_->target == space.id;
  base::ScopedClosureRunner handoff;
  if (presented_) {
    if (!activate)
      return std::nullopt;
    if (!SafeToLeave(presented_)) {
      error_ =
          "Finish dragging, close the dialog, or leave fullscreen to switch "
          "spaces.";
      return std::nullopt;
    }
    if (browser != other_window_.get() && MirrorPeer(presented_) &&
        !JoinMirror(presented_)) {
      return std::nullopt;
    }
    auto bounds = presented_->GetWindow()->GetBounds();
    if (auto* window = BrowserWindow::FromBrowser(presented_)) {
      if (auto* location_bar = window->GetLocationBar())
        location_bar->Revert();
    }
    if (auto* extensions = ExtensionsContainer::From(*presented_)) {
      extensions->HideActivePopup();
      extensions->CloseExtensionsMenuIfOpen();
    }
    if (alongside || browser == other_window_.get()) {
      // Switching focus must never exchange bounds, transfer tabs, or park
      // either of these two live windows. An ordinary third Space will
      // replace just the focused one through the normal handoff below.
      if (alongside) {
        window_request_.reset();
        // Cascade within the same display. Never resize the user's original.
        const auto work =
            display::Screen::Get()->GetDisplayMatching(bounds).work_area();
        bounds.Offset(42, 36);
        bounds.AdjustToFit(work);
        if (bounds == presented_->GetWindow()->GetBounds()) {
          bounds.Inset(gfx::Insets::TLBR(36, 42, 0, 0));
        }
      }
      other_window_ = presented_->GetWeakPtr();
      presented_ = browser;
      SetWindowParked(browser, false);
      RememberPresentedSpace();
      error_.clear();
      if (alongside) {
        browser->GetWindow()->SetBounds(bounds);
      }
      return handoff;
    }
    // Calling Hide here used to leave macOS without a visible Dandy window
    // and let another app take focus. Both windows keep their own profiles.
    handoff.ReplaceClosure(base::BindOnce(
        &AfterWindowOrder, PauseSpaceWindowAnimation(browser),
        base::BindOnce(&WorkspaceController::FinishPresentation,
                       base::Unretained(this), presented_->GetWeakPtr(),
                       browser->GetWeakPtr())));
    if (!browser->GetWindow()->IsFullscreen() &&
        browser->GetWindow()->GetBounds() != bounds)
      browser->GetWindow()->SetBounds(bounds);
  }
  presented_ = browser;
  SetWindowParked(browser, false);
  RememberPresentedSpace();
  error_.clear();
  return handoff;
}

void WorkspaceController::FinishPresentation(
    base::WeakPtr<BrowserWindowInterface> previous,
    base::WeakPtr<BrowserWindowInterface> destination) {
  if (shutting_down_ || !previous || previous->IsDeleteScheduled() ||
      presented_ == previous.get() || other_window_.get() == previous.get()) {
    return;
  }

  // Native callbacks can close the target or start another switch. Never
  // park the last visible window or overwrite a newer selection.
  const bool stalled = destination && presented_ == destination.get() &&
                       !destination->IsDeleteScheduled() &&
                       destination->GetWindow()->IsVisible() &&
                       NativeWindowWaitingForFrame(destination.get());
  if (!presented_ || stalled ||
      (presented_ == destination.get() &&
       (destination->IsDeleteScheduled() ||
        !destination->GetWindow()->IsVisible()))) {
    if (destination && !destination->IsDeleteScheduled()) {
      SetWindowParked(destination.get(), true);
    }
    presented_ = previous.get();
    SetWindowParked(presented_, false);
    RememberPresentedSpace();
    if (stalled) {
      // A compositor stall must not turn a delayed switch into a blank desktop.
      error_ = "That Space isn’t ready. Try switching again.";
      auto animation = PauseSpaceWindowAnimation(destination.get());
      destination->GetWindow()->Hide();
      changed_.Notify();
    }
    return;
  }
  SetWindowParked(previous.get(), true);
  auto animation = PauseSpaceWindowAnimation(previous.get());
  previous->GetWindow()->Hide();
}

void WorkspaceController::Select(const std::string& id) {
  SelectInternal(id, std::nullopt, {}, {});
}
BrowserWindowInterface* WorkspaceController::MirrorPeer(
    BrowserWindowInterface* browser) const {
  auto* other = other_window_.get();
  if (!browser || !other || !presented_ || joining_ ||
      (browser != presented_ && browser != other) ||
      other->IsDeleteScheduled() || presented_->IsDeleteScheduled() ||
      other->GetProfile() != presented_->GetProfile() ||
      SpaceIdentity::GetId(other) != SpaceIdentity::GetId(presented_)) {
    return nullptr;
  }
  return browser == presented_ ? other : presented_.get();
}

namespace {
bool MovablePage(TabStripModel* strip, int i) {
  return !strip->closing_all() && !strip->IsTabBlocked(i) &&
         !strip->GetTabGroupForTab(i) && !strip->GetSplitForTab(i) &&
         !IsModelTaskTab(strip->GetWebContentsAt(i));
}

void MoveLivePage(TabStripModel* from,
                  int index,
                  TabStripModel* to,
                  bool activate) {
  const bool pin = from->IsTabPinned(index);
  auto page = from->DetachTabAtForInsertion(index);
  to->InsertDetachedTabAt(
      pin ? to->IndexOfFirstNonPinnedTab() : to->count(), std::move(page),
      (activate ? ADD_ACTIVE : ADD_NONE) | (pin ? ADD_PINNED : ADD_NONE));
}
}  // namespace

bool WorkspaceController::OpenMirror(BrowserWindowInterface* source,
                                     std::string tab_id) {
  if (!source || source != presented_ || other_window_ || joining_ ||
      closing_all_ || shutting_down_ || !CanChangeTabLayout(source)) {
    return false;
  }
  auto* from = source->GetTabStripModel();
  if (from->empty() || from->closing_all()) {
    return false;
  }
  // Prefer another live tab. With a single page, make one actual New Tab.
  // Never synthesize a copy by loading the current URL.
  int candidate = -1;
  for (int offset = 1; offset < from->count(); ++offset) {
    int i = (from->active_index() + offset) % from->count();
    if (MovablePage(from, i) &&
        (tab_id.empty() ||
         TabIdentity::GetId(from->GetWebContentsAt(i)) == tab_id)) {
      candidate = i;
      break;
    }
  }
  if (candidate < 0 && !tab_id.empty()) {
    return false;
  }
  const auto selected = candidate < 0
                            ? base::WeakPtr<content::WebContents>()
                            : from->GetWebContentsAt(candidate)->GetWeakPtr();
  auto owner = source->GetWeakPtr();
  const auto space = SpaceIdentity::GetId(source);
  const auto operation = ++operation_;
  BrowserWindowCreateParams params(source->GetProfile(), true);
  params.personal_space_id = SpaceIdentity::MirrorToken(source);
  params.should_trigger_session_restore = false;
  auto* view = CreateBrowserWindow(std::move(params));
  if (!view) {
    return false;
  }
  if (!owner || owner.get() != presented_ || operation != operation_ ||
      view->GetProfile() != owner->GetProfile() ||
      SpaceIdentity::GetId(view) != space || !CanChangeTabLayout(owner.get()) ||
      other_window_) {
    view->GetWindow()->Close();
    return false;
  }
  window_request_ = WindowRequest{owner, space, operation};
  const int index = selected ? from->GetIndexOfWebContents(selected.get()) : -1;
  auto dest = view->GetWeakPtr();
  if (index >= 0 && from->active_index() != index && MovablePage(from, index)) {
    MoveLivePage(from, index, view->GetTabStripModel(), true);
  } else {
    content::OpenURLParams url(GURL("chrome://newtab/"), content::Referrer(),
                               WindowOpenDisposition::kNewForegroundTab,
                               ui::PAGE_TRANSITION_AUTO_TOPLEVEL, false);
    view->OpenURL(url, {});
  }
  if (dest && !dest->IsDeleteScheduled()) {
    dest->GetWindow()->Show();
  }
  if (window_request_ && window_request_->operation == operation) {
    window_request_.reset();
  }
  changed_.Notify();
  return owner && dest && MirrorPeer(owner.get()) == dest.get();
}

bool WorkspaceController::SharesPage(content::WebContents* page) const {
  return page && shared_page_ &&
         (shared_page_->original.get() == page ||
          shared_page_->copy.get() == page);
}

void WorkspaceController::ScheduleSharedPageCheck() {
  if (!shared_page_ || shared_check_pending_ || shutting_down_) {
    return;
  }
  // A selection notification runs inside a native tab-strip mutation.
  // Wait until detach/insert and any nested selection changes have settled.
  shared_check_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
      FROM_HERE, base::BindOnce(&WorkspaceController::CheckSharedPage,
                                base::Unretained(this)));
}

void WorkspaceController::CheckSharedPage() {
  shared_check_pending_ = false;
  ReconcileSharedPage();
}

namespace {
// Many editors never install beforeunload. Check only Chromium's edit state,
// never field contents. Keep a focused editor too, since a tab switch can
// race the renderer's first notification. Missing state keeps both views.
bool CanReleaseView(content::WebContents* contents) {
  auto page = performance_manager::PerformanceManager::
      GetPrimaryPageNodeForWebContents(contents);
  return page && !page->HadUserEdits() && !contents->IsFocusedElementEditable();
}
}  // namespace

void WorkspaceController::ReconcileSharedPage(BrowserWindowInterface* closing) {
  if (!shared_page_ || shutting_down_ || closing_all_) {
    return;
  }
  auto pair = *shared_page_;
  auto* a = pair.original.get();
  auto* b = pair.copy.get();
  auto* left = pair.owner && !pair.owner->IsDeleteScheduled()
                   ? pair.owner->GetTabStripModel()
                   : nullptr;
  auto* right = pair.viewer && !pair.viewer->IsDeleteScheduled()
                    ? pair.viewer->GetTabStripModel()
                    : nullptr;
  const int x = left && a ? left->GetIndexOfWebContents(a) : -1;
  const int y = right && b ? right->GetIndexOfWebContents(b) : -1;
  const bool both = x >= 0 && y >= 0;
  const bool together = both && a->GetVisibleURL() == pair.url &&
                        b->GetVisibleURL() == pair.url &&
                        MovablePage(left, x) && MovablePage(right, y) &&
                        left->IsTabPinned(x) == right->IsTabPinned(y);
  const bool first = both && left->active_index() == x;
  const bool second = both && right->active_index() == y;
  if (together && first && second && !closing &&
      MirrorPeer(pair.owner.get()) == pair.viewer.get()) {
    return;
  }
  shared_page_.reset();
  if (!b) {
    return;
  }
  const bool keep_copy =
      closing ? closing == pair.owner.get() : second && !first;
  auto* retire = keep_copy ? a : b;
  auto* strip = keep_copy ? left : right;
  const int index = keep_copy ? x : y;
  // A divergent navigation or protected page becomes an independent tab.
  // Never close a dialog, discard a call or suppress an unload warning.
  const bool release =
      together && (!first || !second || closing) && CanReleaseView(retire) &&
      !retire->NeedToFireBeforeUnload() && !retire->IsCurrentlyAudible() &&
      !retire->IsBeingCaptured() && !retire->HasPictureInPictureVideo();
  TabIdentity::Unshare(a, b, !a || (release && keep_copy));
  if (release) {
    strip->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
  } else if (y >= 0 && a) {
    if (auto* service = SessionServiceFactory::GetForProfileIfExisting(
            pair.viewer->GetProfile())) {
      service->AddTabExtraData(pair.viewer->GetSessionID(),
                               sessions::SessionTabHelper::IdForTab(b),
                               kTabIdKey, TabIdentity::GetId(b));
    }
  }
  if (!joining_) {
    changed_.Notify();
  }
}

bool WorkspaceController::SelectMirrorTab(BrowserWindowInterface* source,
                                          const std::string& id) {
  auto* peer = MirrorPeer(source);
  if (!peer || id.empty() || shutting_down_ || closing_all_ ||
      !CanChangeTabLayout(source) || !SafeToLeave(peer)) {
    return false;
  }
  auto* from = peer->GetTabStripModel();
  auto* here = source->GetTabStripModel();
  for (int i = 0; i < from->count(); ++i) {
    auto* page = from->GetWebContentsAt(i);
    if (TabIdentity::ExistingId(page) != id) {
      continue;
    }
    if (SharesPage(page)) {
      for (int j = 0; j < here->count(); ++j) {
        if (SharesPage(here->GetWebContentsAt(j))) {
          here->ActivateTabAt(j);
          return true;
        }
      }
      return false;
    }
    if (MovablePage(from, i)) {
      if (i != from->active_index()) {
        MoveLivePage(from, i, here, true);
        return true;
      }
      auto* entry = page->GetController().GetLastCommittedEntry();
      const auto url = page->GetLastCommittedURL();
      if (!shared_page_ && !page->IsCrashed() && !page->IsBeingDestroyed() &&
          (url.SchemeIsHTTPOrHTTPS() || url.SchemeIsFile()) && entry &&
          !entry->GetHasPostData() &&
          !page->GetController().GetPendingEntry()) {
        auto copy = page->Clone();
        TabIdentity::Share(page, copy.get());
        shared_page_ = SharedPage{peer->GetWeakPtr(), source->GetWeakPtr(),
                                  page->GetWeakPtr(), copy->GetWeakPtr(), url};
        here->InsertWebContentsAt(
            here->count(), std::move(copy),
            ADD_ACTIVE | (from->IsTabPinned(i) ? ADD_PINNED : ADD_NONE));
        ScheduleSharedPageCheck();
        return true;
      }
    }
    // Preserve collections, assistant grants and non-replayable pages.
    from->ActivateTabAt(i);
    peer->GetWindow()->Show();
    peer->GetWindow()->Activate();
    return true;
  }
  return false;
}

bool WorkspaceController::JoinMirror(BrowserWindowInterface* keep) {
  auto* closing = MirrorPeer(keep);
  if (!closing || !SafeToLeave(keep) || !SafeToLeave(closing) || closing_all_ ||
      shutting_down_) {
    return false;
  }
  auto* from = closing->GetTabStripModel();
  auto* to = keep->GetTabStripModel();
  if (from->closing_all() || to->closing_all() || to->empty()) {
    return false;
  }
  // Validate the whole move before detaching any page. A grant never follows
  // an assistant tab to a different native owner.
  for (int i = 0; i < from->count(); ++i) {
    if (from->IsTabBlocked(i) || IsModelTaskTab(from->GetWebContentsAt(i))) {
      error_ =
          "Finish the assistant task or close the dialog in that window first.";
      changed_.Notify();
      return false;
    }
  }
  base::AutoReset<bool> guard(&joining_, true);
  presented_ = keep;
  auto source = closing->GetWeakPtr();
  ReconcileSharedPage(closing);
  other_window_.reset();
  while (source && !from->empty()) {
    // The final detach lets Chromium close the empty frame normally.
    const bool last = from->count() == 1;
    if (auto group = from->GetTabGroupForTab(0)) {
      auto collection = from->DetachTabGroupForInsertion(*group);
      to->InsertDetachedTabGroupAt(std::move(collection), to->count());
    } else if (auto split = from->GetSplitForTab(0)) {
      bool pin = from->IsTabPinned(0);
      auto collection = from->DetachSplitTabForInsertion(*split);
      to->InsertDetachedSplitTabAt(
          std::move(collection),
          pin ? to->IndexOfFirstNonPinnedTab() : to->count(), pin);
    } else {
      MoveLivePage(from, 0, to, false);
    }
    if (last) {
      break;
    }
  }
  RememberPresentedSpace();
  changed_.Notify();
  return true;
}

bool WorkspaceController::HandleMirrorClose(BrowserWindowInterface* source) {
  if (closing_all_ || shutting_down_ || joining_ || !other_window_) {
    return false;
  }
  auto* keep = MirrorPeer(source);
  if (!keep || source->GetTabStripModel()->empty()) {
    return false;
  }
  // Never recursively destroy the frame inside OnWindowCloseRequested.
  base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
      FROM_HERE, base::BindOnce(&WorkspaceController::CloseMirrorSoon,
                                base::Unretained(this), source->GetWeakPtr(),
                                keep->GetWeakPtr()));
  return true;
}

void WorkspaceController::CloseMirrorSoon(
    base::WeakPtr<BrowserWindowInterface> closing,
    base::WeakPtr<BrowserWindowInterface> keep) {
  if (!closing || !keep || MirrorPeer(closing.get()) != keep.get()) {
    return;
  }
  if (JoinMirror(keep.get()) && keep) {
    keep->GetWindow()->Show();
    keep->GetWindow()->Activate();
  }
}

void WorkspaceController::OpenAlongside(BrowserWindowInterface* source,
                                        const std::string& id) {
  if (shutting_down_ || !source || source != presented_ || other_window_ ||
      !CanChangeTabLayout(source) || id.empty() ||
      id == SpaceIdentity::GetId(source)) {
    return;
  }
  const auto spaces = Spaces();
  if (std::ranges::find(spaces, id, &Space::id) == spaces.end()) {
    return;
  }
  // A profile might still be loading. A newer selection must supersede
  // this request, even if it happens to select the very same Space.
  const auto expected = operation_ + 1;
  window_request_ = WindowRequest{source->GetWeakPtr(), id, expected};
  SelectInternal(
      id, std::nullopt, {},
      base::BindOnce(
          [](WorkspaceController* self, uint64_t operation, bool success) {
            if (self->window_request_ &&
                self->window_request_->operation == operation) {
              self->window_request_.reset();
            }
            if (operation == self->operation_ && !self->shutting_down_) {
              self->changed_.Notify();
            }
          },
          base::Unretained(this), expected));
}

bool WorkspaceController::ReturnToOneWindow(BrowserWindowInterface* source) {
  auto* other = other_window_.get();
  if (shutting_down_ || !source || source != presented_ || !other ||
      other->IsDeleteScheduled() || !CanChangeTabLayout(source) ||
      NativeWindowWaitingForFrame(source) || !SafeToLeave(other)) {
    return false;
  }
  if (MirrorPeer(source)) {
    return JoinMirror(source);
  }
  ++operation_;
  other_window_.reset();
  // Park exactly as for a normal Space switch. No tabs are closed.
  FinishPresentation(other->GetWeakPtr(), source->GetWeakPtr());
  changed_.Notify();
  return true;
}

void WorkspaceController::SelectForMove(const std::string& id,
                                        base::OnceCallback<void(bool)> done) {
  SelectInternal(id, std::nullopt, {},
                 base::BindOnce(&AfterSpaceSelection, std::move(done)));
}
void WorkspaceController::OpenExternalURLInSpace(
    BrowserWindowInterface* preview,
    const std::string& id,
    const GURL& url,
    base::OnceCallback<void(bool)> done) {
  if (!preview || preview->IsDeleteScheduled() ||
      preview->GetType() != BrowserWindowInterface::TYPE_POPUP ||
      !preview->GetProfile()->IsRegularProfile() || !url.is_valid() ||
      !url.SchemeIsHTTPOrHTTPS()) {
    if (done)
      std::move(done).Run(false);
    return;
  }
  SelectInternal(id, url, preview->GetWeakPtr(), std::move(done));
}
void WorkspaceController::SelectInternal(
    const std::string& id,
    std::optional<GURL> external_url,
    base::WeakPtr<BrowserWindowInterface> preview,
    base::OnceCallback<void(bool)> done) {
  const auto finish = [&done](bool success) {
    if (done)
      std::move(done).Run(success);
  };
  if (shutting_down_)
    return finish(false);
  const auto operation = ++operation_;
  if (!SafeToLeave(presented_)) {
    error_ =
        "Finish dragging, close the dialog, or leave fullscreen to switch "
        "spaces.";
    return finish(false);
  }
  // Defer a join until the new Space is actually presented. A stale menu
  // choice or failed profile load must leave both current views alone.
  BrowserWindowInterface* found = nullptr;
  if (MirrorPeer(presented_) && SpaceIdentity::GetId(presented_) == id) {
    found = presented_;
  } else {
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* browser) {
          if (Eligible(browser) && SpaceIdentity::GetId(browser) == id) {
            found = browser;
          }
          return !found;
        });
  }
  if (found) {
    if (external_url) {
      const auto spaces = Spaces();
      const auto destination = std::ranges::find_if(
          spaces, [&](const Space& space) { return space.id == id; });
      if (destination == spaces.end() ||
          found->GetProfile()->GetPath().BaseName().AsUTF8Unsafe() !=
              destination->profile_directory) {
        error_ = "This space is unavailable.";
        return finish(false);
      }
    }
    if (external_url && !PreviewIsOpen(preview)) {
      error_ = "The link preview was closed.";
      return finish(false);
    }
    const auto destination = found->GetWeakPtr();
    found->GetWindow()->Show();
    if (shutting_down_ || operation_ != operation || !destination ||
        destination->IsDeleteScheduled() ||
        (external_url && !PreviewIsOpen(preview)))
      return finish(false);
    if (external_url && (!destination->GetWindow()->IsVisible() ||
                         !OpenExternalTab(destination.get(), *external_url))) {
      error_ = "The link could not be opened in that space.";
      return finish(false);
    }
    return finish(true);
  }
  for (const auto& space : Spaces()) {
    if (space.id != id)
      continue;
    auto* manager = g_browser_process->profile_manager();
    manager->LoadProfileByPath(
        manager->user_data_dir().AppendUTF8(space.profile_directory), false,
        base::BindOnce(
            [](WorkspaceController* self, uint64_t expected, Space target,
               std::optional<GURL> url,
               base::WeakPtr<BrowserWindowInterface> preview,
               base::OnceCallback<void(bool)> done, Profile* profile) {
              const bool current = self->operation_ == expected &&
                                   (!url || PreviewIsOpen(preview));
              auto* opened =
                  current ? self->OpenSpace(target, profile, url, preview)
                          : nullptr;
              if (done)
                std::move(done).Run(opened != nullptr);
            },
            base::Unretained(this), operation, space, std::move(external_url),
            std::move(preview), std::move(done)));
    return;
  }
  error_ = "This space is unavailable.";
  finish(false);
}
BrowserWindowInterface* WorkspaceController::OpenSpace(
    Space space,
    Profile* profile,
    const std::optional<GURL>& external_url,
    base::WeakPtr<BrowserWindowInterface> preview) {
  const auto operation = operation_;
  const auto current = [&] {
    return !shutting_down_ && operation_ == operation &&
           (!external_url || PreviewIsOpen(preview));
  };
  if (!current())
    return nullptr;
  if (!profile || !profile->IsRegularProfile() ||
      profile->GetPath().BaseName().AsUTF8Unsafe() != space.profile_directory ||
      GetBrowserWindowCreationStatusForProfile(*profile) !=
          BrowserWindowInterface::CreationStatus::kOk) {
    error_ = "The space profile could not be opened.";
    changed_.Notify();
    return nullptr;
  }
  bool has_browser = false;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        has_browser |=
            Eligible(candidate) && candidate->GetProfile() == profile;
        return !has_browser;
      });
  if (!has_browser && !profile->restored_last_session()) {
    // Chromium owns all navigation/session restoration. Restore this profile
    // once, then locate the requested stable space rather than copying URLs.
    SessionRestore::RestoreSession(
        profile, nullptr,
        SessionRestore::SYNCHRONOUS | SessionRestore::RESTORE_BROWSER, {});
    // Synchronous restore pumps nested tasks, including Quit or another select.
    if (!current() || GetBrowserWindowCreationStatusForProfile(*profile) !=
                          BrowserWindowInterface::CreationStatus::kOk)
      return nullptr;
    BrowserWindowInterface* restored = nullptr;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* candidate) {
          if (Eligible(candidate) && candidate->GetProfile() == profile &&
              SpaceIdentity::GetId(candidate) == space.id)
            restored = candidate;
          return !restored;
        });
    if (restored) {
      const auto destination = restored->GetWeakPtr();
      restored->GetWindow()->Show();
      if (!current() || !destination || destination->IsDeleteScheduled())
        return nullptr;
      if (external_url &&
          (!destination->GetWindow()->IsVisible() ||
           !OpenExternalTab(destination.get(), *external_url))) {
        error_ = "The link could not be opened in that space.";
        changed_.Notify();
        return nullptr;
      }
      changed_.Notify();
      return destination.get();
    }
  }
  if (!current())
    return nullptr;
  BrowserWindowCreateParams params(profile, true);
  params.personal_space_id = space.id;
  params.should_trigger_session_restore = false;
  auto* browser = CreateBrowserWindow(std::move(params));
  if (!browser) {
    error_ = "The space window could not be created.";
    return nullptr;
  }
  const auto destination = browser->GetWeakPtr();
  if (external_url) {
    browser->GetWindow()->Show();
    if (!current() || !destination || destination->IsDeleteScheduled()) {
      if (destination && !destination->IsDeleteScheduled())
        destination->GetWindow()->Close();
      return nullptr;
    }
    if (!destination->GetWindow()->IsVisible() ||
        !OpenExternalTab(destination.get(), *external_url)) {
      error_ = "The link could not be opened in that space.";
      browser->GetWindow()->Close();
      return nullptr;
    }
  } else {
    content::OpenURLParams url(GURL("chrome://newtab/"), content::Referrer(),
                               WindowOpenDisposition::kNewForegroundTab,
                               ui::PAGE_TRANSITION_AUTO_TOPLEVEL, false);
    browser->OpenURL(url, {});
    browser->GetWindow()->Show();
  }
  changed_.Notify();
  return destination.get();
}
void WorkspaceController::Create(BrowserWindowInterface* source,
                                 std::string name,
                                 bool isolated) {
  if (shutting_down_)
    return;
  if (!Eligible(source) || !IsValidSpaceName(name)) {
    error_ = "Enter a short space name without line breaks.";
    changed_.Notify();
    return;
  }
  if (!SafeToLeave(presented_)) {
    error_ =
        "Finish dragging, close the dialog, or leave fullscreen to create a "
        "space.";
    changed_.Notify();
    return;
  }
  if (MirrorPeer(source) && !JoinMirror(source)) {
    return;
  }
  error_.clear();
  const auto operation = ++operation_;
  Space space{base::Uuid::GenerateRandomV4().AsLowercaseString(), name, "",
              "", ""};
  if (!isolated) {
    space.profile_directory =
        source->GetProfile()->GetPath().BaseName().AsUTF8Unsafe();
    SaveSpace(space);
    OpenSpace(space, source->GetProfile());
    return;
  }
  ProfileManager::CreateMultiProfileAsync(
      base::UTF8ToUTF16(name), profiles::GetPlaceholderAvatarIndex(),
      /*is_hidden=*/false,
      base::BindOnce(
          [](WorkspaceController* self, uint64_t expected, Space created,
             Profile* profile) {
            if (!profile) {
              self->error_ = "The new account group could not be created.";
              self->changed_.Notify();
              return;
            }
            created.profile_directory =
                profile->GetPath().BaseName().AsUTF8Unsafe();
            SaveSpace(created);
            if (self->operation_ == expected)
              self->OpenSpace(created, profile);
            self->changed_.Notify();
          },
          base::Unretained(this), operation, space));
}
void WorkspaceController::Rename(BrowserWindowInterface* browser,
                                 const std::string& name) {
  if (!Eligible(browser) || !IsValidSpaceName(name))
    return;
  auto space = SpaceForBrowser(browser);
  space.name = name;
  SaveSpace(space);
  if (auto* widget = views::Widget::GetWidgetForNativeWindow(
          browser->GetWindow()->GetNativeWindow()))
    widget->UpdateWindowTitle();
  changed_.Notify();
}
void WorkspaceController::SetTheme(BrowserWindowInterface* browser,
                                   const std::string& theme) {
  if (!Eligible(browser) || !ValidTheme(theme))
    return;
  auto space = SpaceForBrowser(browser);
  space.theme = theme;
  SaveSpace(space);
  if (auto* view = BrowserView::GetBrowserViewForBrowser(browser)) {
    // The compact omnibox derives its background from the active Space.
    // Layout invalidation alone does not recalculate that cached color.
    if (auto* toolbar = view->toolbar())
      if (auto* location = toolbar->location_bar_view())
        location->OnThemeChanged();
    view->InvalidateLayout();
  }
  changed_.Notify();
}
void WorkspaceController::SetFetchSiteIcons(BrowserWindowInterface* browser,
                                            bool enabled) {
  if (!Eligible(browser))
    return;
  auto space = SpaceForBrowser(browser);
  space.fetch_site_icons = enabled;
  SaveSpace(space);
  changed_.Notify();
}
void WorkspaceController::SetSmartTabNames(BrowserWindowInterface* browser,
                                            bool enabled) {
  if (!Eligible(browser))
    return;
  auto space = SpaceForBrowser(browser);
  space.smart_tab_names = enabled;
  SaveSpace(space);
  changed_.Notify();
}
void WorkspaceController::SetIcon(BrowserWindowInterface* browser,
                                  const std::string& icon) {
  if (!Eligible(browser) || !ValidIcon(icon))
    return;
  auto space = SpaceForBrowser(browser);
  space.icon = icon;
  SaveSpace(space);
  changed_.Notify();
}
std::string WorkspaceController::SpaceDeletionError(
    BrowserWindowInterface* browser,
    const std::string& expected_id) {
  return CheckSpaceDeletion(browser, expected_id, nullptr);
}

std::string WorkspaceController::CheckSpaceDeletion(
    BrowserWindowInterface* browser,
    const std::string& expected_id,
    std::string* destination) {
  if (!browser || shutting_down_ || closing_empty_space_ ||
      browser != presented_)
    return "Try again when this Space is active.";
  if (auto error = EmptySpaceError(browser, expected_id); !error.empty())
    return error;
  const auto spaces = Spaces();
  const auto directory =
      browser->GetProfile()->GetPath().BaseName().AsUTF8Unsafe();
  const auto target = std::ranges::find_if(spaces, [&](const Space& space) {
    return space.id != expected_id && space.profile_directory == directory;
  });
  if (target == spaces.end())
    return "Keep one Space for this profile. Create another with shared "
           "accounts first.";
  if (destination)
    *destination = target->id;
  return {};
}

std::string WorkspaceController::DeleteEmptySpace(
    BrowserWindowInterface* browser,
    const std::string& expected_id) {
  std::string destination;
  if (auto error = CheckSpaceDeletion(browser, expected_id, &destination);
      !error.empty())
    return error;
  // Leave the confirming button's event stack before switching windows.
  base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
      FROM_HERE,
      base::BindOnce(
          [](WorkspaceController* self,
             base::WeakPtr<BrowserWindowInterface> source, std::string id,
             std::string target) {
            auto error = self->SpaceDeletionError(source.get(), id);
            if (!error.empty()) {
              self->deletion_notices_.Notify("Space kept. " + error);
              return;
            }
            self->SelectInternal(
                target, std::nullopt, {},
                base::BindOnce(
                    &AfterSpaceSelection,
                    base::BindOnce(
                        &WorkspaceController::FinishEmptySpaceDeletion,
                        base::Unretained(self), source, id, target)));
          },
          base::Unretained(this), browser->GetWeakPtr(), expected_id,
          destination));
  return {};
}

void WorkspaceController::FinishEmptySpaceDeletion(
    base::WeakPtr<BrowserWindowInterface> source,
    std::string id,
    std::string target,
    bool switched) {
  if (!switched || shutting_down_ || !source || !presented_ ||
      closing_empty_space_ || SpaceIdentity::GetId(presented_) != target ||
      presented_->GetProfile() != source->GetProfile() ||
      presented_->IsDeleteScheduled() ||
      !presented_->GetWindow()->IsVisible() ||
      NativeWindowWaitingForFrame(presented_) ||
      !EmptySpaceError(source.get(), id).empty()) {
    if (!shutting_down_)
      deletion_notices_.Notify("Space kept. Reopen it and try again.");
    return;
  }
  closing_name_ = SpaceForBrowser(source.get()).DisplayName();
  closing_empty_space_ = source.get();
  closing_id_ = std::move(id);
  source->GetWindow()->Close();
}
void WorkspaceController::OnBrowserClosed(BrowserWindowInterface* browser) {
  if (browser == closing_empty_space_) {
    closing_empty_space_ = nullptr;
    auto catalog =
        g_browser_process->local_state()->GetDict(kSpacesPref).Clone();
    const bool removed = catalog.Remove(closing_id_);
    closing_id_.clear();
    g_browser_process->local_state()->SetDict(kSpacesPref, std::move(catalog));
    const auto name = std::exchange(closing_name_, {});
    changed_.Notify();
    if (!shutting_down_)
      deletion_notices_.Notify(
          removed ? "Deleted “" + name + "”"
                  : "Couldn’t remove this Space from the list.");
  }
  if (window_request_ && window_request_->source.get() == browser) {
    window_request_.reset();
    ++operation_;
  }
  if (other_window_.get() == browser) {
    other_window_.reset();
  }
  if (presented_ == browser) {
    presented_ = other_window_.get();
    other_window_.reset();
    RememberPresentedSpace();
  }
#if BUILDFLAG(IS_WIN)
  // An unselected Space has a hidden native window. Once the user closes
  // the last visible window, leaving only those windows alive makes the
  // next launch reuse a process with no presented Space. Wait for the
  // close notification to unwind and recheck for newly opened windows.
  if (!presented_ && !closing_all_ && !shutting_down_) {
    auto close_if_idle = [](WorkspaceController* self) {
      if (self->presented_ || self->closing_all_ || self->shutting_down_ ||
          self->window_request_ || self->joining_ || self->other_window_)
        return;
      bool only_parked = false;
      GlobalBrowserCollection::GetInstance()->ForEach(
          [&](BrowserWindowInterface* candidate) {
            auto* window = candidate->GetWindow();
            only_parked = Eligible(candidate) && window &&
                          !candidate->IsDeleteScheduled() &&
                          !window->IsMinimized() && !window->IsVisible() &&
                          !SpaceIdentity::GetId(candidate).empty();
            return only_parked;
          });
      // Chromium still owns beforeunload and download cancellation.
      if (only_parked)
        chrome::CloseAllBrowsers();
    };
    base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
        FROM_HERE, base::BindOnce(close_if_idle, base::Unretained(this)));
  }
#endif
}
void WorkspaceController::OnBrowserActivated(BrowserWindowInterface* browser) {
  if (joining_ || !Eligible(browser) || !browser->GetWindow()->IsVisible()) {
    return;  // Ignore delayed activation notifications from a parked window.
  }
  if (!BeginPresentation(browser, true)) {
    if (other_window_.get() == browser) {
      return;  // A native sheet or fullscreen transition can block focus.
    }
    browser->GetWindow()->Hide();
    if (presented_)
      presented_->GetWindow()->Show();
    changed_.Notify();
  }
}
}  // namespace personal
