// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_WORKSPACE_H_
#define PERSONAL_WORKSPACE_H_

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "personal/organization_prefs.h"
#include "url/gurl.h"

class BrowserWindowInterface;
class PrefService;
class Profile;
namespace content {
struct OpenURLParams;
class WebContents;
}  // namespace content

namespace personal {
inline constexpr char kSpacesPref[] = "personal.spaces";

struct Space {
  std::string id;
  std::string name;
  std::string profile_directory;
  // Presentation only. Empty values retain the original profile/name defaults.
  std::string theme;
  std::string icon;
  // Derived for display only. Never persist these over the user's choices.
  std::string automatic_icon = {};
  int duplicate_number = 0;
  // Per-Space preference. The generated labels themselves stay in memory.
  bool smart_tab_names = false;
  bool fetch_site_icons = false;
  std::string DisplayName() const {
    return duplicate_number ? name + " · " + std::to_string(duplicate_number)
                            : name;
  }
};

// Browsing objects never change profile. The controller presents retained
// profile-owned browsers, and refuses user switches during unsafe UI state.
class WorkspaceController : public BrowserCollectionObserver {
 public:
  ~WorkspaceController() override;
  static WorkspaceController& Get();
  BrowserWindowInterface* presented_browser() const { return presented_; }
  // User window commands only. False leaves startup and policy to Chromium.
  bool FocusWindowForCommand(Profile* target);
  // Only for assistant-owned background tabs. The caller verifies the
  // profile, Space and lease. Regular UI actions still require visibility.
  bool CanChangeAssistantTabs(BrowserWindowInterface* browser) const;
  std::vector<Space> Spaces();
  // Describes a window without persisting a provisional startup identity.
  Space SpaceForBrowser(BrowserWindowInterface* browser);
  // Keep the returned guard alive through native Show/Activate. A rejected
  // request returns nullopt. A successful handoff parks the old window only
  // after the platform has had a chance to order the destination in front.
  [[nodiscard]] std::optional<base::ScopedClosureRunner> BeginPresentation(
      BrowserWindowInterface* browser,
      bool activate);
  std::string AccountName(BrowserWindowInterface* browser);
  void Select(const std::string& id);
  // The focused Space and at most one companion keep their own native
  // windows, profiles and strips. Only this presentation choice is transient.
  // Two selections over one Space. Tabs retain a single native owner.
  BrowserWindowInterface* MirrorPeer(BrowserWindowInterface* browser) const;
  bool OpenMirror(BrowserWindowInterface* source, std::string tab_id = {});
  bool SelectMirrorTab(BrowserWindowInterface* source, const std::string& id);
  void ScheduleSharedPageCheck();
  bool SharesPage(content::WebContents* page) const;
  bool HandleMirrorClose(BrowserWindowInterface* source);
  void OpenAlongside(BrowserWindowInterface* source, const std::string& id);
  bool ReturnToOneWindow(BrowserWindowInterface* source);
  BrowserWindowInterface* other_window() const { return other_window_.get(); }
  // Complete only after native presentation settles. The caller rechecks
  // the actual selection and both tab strips before committing a move.
  void SelectForMove(const std::string& id,
                     base::OnceCallback<void(bool)> done);
  // Open an external HTTP(S) URL in the chosen space's own profile. The
  // preview remains the request owner: closing it cancels a pending profile
  // load instead of opening a tab after the user dismissed the preview.
  void OpenExternalURLInSpace(BrowserWindowInterface* preview,
                              const std::string& id,
                              const GURL& url,
                              base::OnceCallback<void(bool)> done);
  void Create(BrowserWindowInterface* source, std::string name, bool isolated);
  // Publish all spaces for one newly populated profile with one catalog write.
  bool PublishImportedSpaces(Profile* profile,
                             const std::vector<Space>& spaces);
  std::string SpaceDeletionError(BrowserWindowInterface* browser,
                                 const std::string& expected_id);
  base::CallbackListSubscription ObserveSpaceDeletion(
      base::RepeatingCallback<void(const std::string&)> notify) {
    return deletion_notices_.Add(std::move(notify));
  }
  // Removes only a confirmed blank Space, never its Chromium profile.
  std::string DeleteEmptySpace(BrowserWindowInterface* browser,
                               const std::string& expected_id);
  void Rename(BrowserWindowInterface* browser, const std::string& name);
  void SetTheme(BrowserWindowInterface* browser, const std::string& theme);
  void SetFetchSiteIcons(BrowserWindowInterface* browser, bool enabled);
  void SetSmartTabNames(BrowserWindowInterface* browser, bool enabled);
  void SetIcon(BrowserWindowInterface* browser, const std::string& icon);
  // Native organization drags also run nested loops. Retain this token for the
  // drag lifetime so another profile cannot be presented underneath it.
  base::ScopedClosureRunner PreventSwitchingDuringDrag();
  const std::string& error() const { return error_; }
  base::CallbackListSubscription Observe(base::RepeatingClosure callback);
  void OnBrowserClosed(BrowserWindowInterface* browser) override;
  void OnBrowserActivated(BrowserWindowInterface* browser) override;

 private:
  WorkspaceController();
  void OnAppTerminating();
  void RememberPresentedSpace();
  bool JoinMirror(BrowserWindowInterface* keep);
  void CloseMirrorSoon(base::WeakPtr<BrowserWindowInterface> closing,
                       base::WeakPtr<BrowserWindowInterface> keep);
  void FinishPresentation(base::WeakPtr<BrowserWindowInterface> previous,
                          base::WeakPtr<BrowserWindowInterface> destination);
  void SelectInternal(const std::string& id,
                      std::optional<GURL> external_url,
                      base::WeakPtr<BrowserWindowInterface> preview,
                      base::OnceCallback<void(bool)> done);
  BrowserWindowInterface* OpenSpace(
      Space space,
      Profile* profile,
      const std::optional<GURL>& external_url = std::nullopt,
      base::WeakPtr<BrowserWindowInterface> preview = {});
  std::string CheckSpaceDeletion(BrowserWindowInterface* browser,
                                 const std::string& expected_id,
                                 std::string* destination);
  base::RepeatingCallbackList<void(const std::string&)> deletion_notices_;
  std::string closing_name_;
  void FinishEmptySpaceDeletion(base::WeakPtr<BrowserWindowInterface> source,
                                std::string id,
                                std::string target,
                                bool switched);
  raw_ptr<BrowserWindowInterface> closing_empty_space_ = nullptr;
  std::string closing_id_;
  raw_ptr<BrowserWindowInterface> presented_ = nullptr;
  base::WeakPtr<BrowserWindowInterface> other_window_;
  struct WindowRequest {
    base::WeakPtr<BrowserWindowInterface> source;
    std::string target;
    uint64_t operation;
  };
  std::optional<WindowRequest> window_request_;
  std::string error_;
  uint64_t operation_ = 0;
  // One selected page per window allows at most one overlapping pair.
  struct SharedPage {
    base::WeakPtr<BrowserWindowInterface> owner;
    base::WeakPtr<BrowserWindowInterface> viewer;
    base::WeakPtr<content::WebContents> original;
    base::WeakPtr<content::WebContents> copy;
    GURL url;
  };
  std::optional<SharedPage> shared_page_;
  bool shared_check_pending_ = false;
  void CheckSharedPage();
  void ReconcileSharedPage(BrowserWindowInterface* closing = nullptr);
  bool joining_ = false;
  bool closing_all_ = false;
  base::CallbackListSubscription closing_subscription_;
  bool shutting_down_ = false;
  base::RepeatingClosureList changed_;
  base::CallbackListSubscription termination_subscription_;
  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      observation_{this};
};

bool IsValidSpaceName(std::string_view name);
// Shared by local tab-layout actions and the workspace presentation guard.
bool CanChangeTabLayout(BrowserWindowInterface* browser);

// Only for an explicit request to open a web address in a new Space tab.
// Never intercept current-tab edits, page-created windows or session restore.
bool ActivateMatchingWebTab(BrowserWindowInterface* browser, const GURL& url);
bool ReuseUserLink(BrowserWindowInterface* browser,
                   content::WebContents* source,
                   const content::OpenURLParams& params);
// Window and accessibility labels name the space, keeping account plumbing
// out of the everyday navigation model. Tab error/audio labels are retained.
std::u16string SpaceWindowTitle(BrowserWindowInterface* browser,
                                std::u16string page_title);
base::ScopedClosureRunner PauseSpaceWindowAnimation(
    BrowserWindowInterface* browser);
bool NativeWindowWaitingForFrame(BrowserWindowInterface* browser);
bool NativeWindowIsBusy(BrowserWindowInterface* browser);
void SetWindowParked(BrowserWindowInterface* browser, bool parked);
}  // namespace personal
#endif
