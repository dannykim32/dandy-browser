// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/model_pairing.h"

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <utility>

#include "base/apple/bundle_locations.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/process/launch.h"
#include "base/supports_user_data.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/performance_manager/public/graph/frame_node.h"
#include "components/performance_manager/public/graph/page_node.h"
#include "components/performance_manager/public/performance_manager.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "net/http/http_response_headers.h"
#include "personal/identity.h"
#include "personal/model_bridge_transport.h"
#include "personal/model_controls.h"
#include "personal/model_frame_snapshot.h"
#include "personal/model_query_grant.h"
#include "personal/organization_prefs.h"
#include "personal/workspace.h"
#include "url/origin.h"

namespace personal {
namespace {
constexpr auto& kPref = kModelClientsPref;
constexpr char kPairingService[] = "personal.model.pairing_service";
constexpr size_t kMaxSessions = 8;
bool ValidHost(const std::string& host) {
  return host == "codex" || host == "claude";
}
base::FilePath PairDir(Profile* profile, const std::string& host) {
  return profile->GetPath()
      .AppendASCII("Personal Model Clients")
      .AppendASCII(host);
}
base::DictValue Fail(std::string error) {
  return base::DictValue().Set("ok", false).Set("error", std::move(error));
}
base::DictValue OK(base::DictValue value) {
  return base::DictValue().Set("ok", true).Set("data", std::move(value));
}
bool Publish(const base::FilePath& dir, const std::string& record) {
  if (base::IsLink(dir.DirName()) || base::IsLink(dir) ||
      !base::CreateDirectory(dir) ||
      !base::SetPosixFilePermissions(dir, 0700)) {
    return false;
  }
  return base::ImportantFileWriter::WriteFileAtomically(
      dir.AppendASCII("connection.json"), record);
}

// A new connection gets no implicit access to existing tabs in this mode.
constexpr char kTaskTabs[] = "assistant-tabs";
enum class TabUse { kReusable, kSeparate, kLookup };

class TaskTab final : public content::WebContentsObserver {
 public:
  TaskTab(content::WebContents* tab,
          const GURL& requested,
          TabUse use,
          base::TimeDelta timeout,
          base::OnceClosure on_detach,
          ModelBridgeTransport::Reply reply)
      : WebContentsObserver(tab),
        requested_(requested),
        origin_(url::Origin::Create(requested)),
        ready_(std::move(reply)),
        on_detach_(std::move(on_detach)),
        use_(tab->GetVisibility() == content::Visibility::HIDDEN
                 ? use
                 : TabUse::kSeparate) {
    auto* handle = tabs::TabInterface::GetFromContents(tab);
    activation_ = handle->RegisterDidActivate(base::BindRepeating(
        [](TaskTab* self, tabs::TabInterface*) { self->Keep(); },
        base::Unretained(this)));
    detach_ = handle->RegisterWillDetach(
        base::BindRepeating(&TaskTab::Detached, base::Unretained(this)));
    SetModelTaskTab(tab, true);
    timeout_.Start(FROM_HERE, timeout, this, &TaskTab::TimedOut);
  }
  ~TaskTab() override {
    if (web_contents()) {
      SetModelTaskTab(web_contents(), false);
    }
  }
  const std::string& failure() const { return failure_; }
  bool AwaitingResponse() const {
    return awaiting_document_ && !left_site_ && web_contents() &&
           !web_contents()->IsCrashed();
  }
  bool LoadingIn(TabStripModel* strip) const {
    auto* tab = web_contents();
    return tab && !left_site_ && !tab->IsBeingDestroyed() &&
           !tab->IsCrashed() &&
           strip->GetIndexOfWebContents(tab) != TabStripModel::kNoTab &&
           (awaiting_document_ || tab->GetController().GetPendingEntry() ||
            !tab->GetPrimaryMainFrame()->IsDOMContentLoaded());
  }
  content::WebContents* Target() const {
    auto* tab = web_contents();
    if (!tab || awaiting_document_ || left_site_ || tab->IsBeingDestroyed() ||
        tab->IsCrashed()) {
      return nullptr;
    }
    auto* frame = tab->GetPrimaryMainFrame();
    return !frame->IsErrorDocument() && frame->IsDOMContentLoaded() &&
                   origin_.IsSameOriginWith(frame->GetLastCommittedOrigin())
               ? tab
               : nullptr;
  }

  // Retire the previous document's grant before reusing its WebContents.
  // A failed or superseded load must never expose the old document as a hit.
  void Navigate(const GURL& url) {
    replacing_ = true;
    content::NavigationController::LoadURLParams params(url);
    params.transition_type = ui::PAGE_TRANSITION_LINK;
    params.has_user_gesture = false;
    auto nav = web_contents()->GetController().LoadURLWithParams(params);
    if (nav) {
      navigation_id_ = nav->GetNavigationId();
    } else {
      Reject("Could not start the assistant navigation.");
    }
  }
  // A separate page may still follow its own links. Once the user has
  // claimed it, hiding it again must never make it eligible for reuse.
  base::WeakPtr<TaskTab> GetWeakPtr() { return weak_.GetWeakPtr(); }
  TabUse use() const { return use_; }
  bool CanContinue(BrowserWindowInterface* browser) const {
    return !route_changed_ && !kept_ && use_ != TabUse::kLookup &&
           Untouched(browser);
  }
  bool Matches(BrowserWindowInterface* browser, const GURL& url) const {
    return CanResume(browser) && Target()->GetLastCommittedURL() == url;
  }
  bool CanResume(BrowserWindowInterface* browser) const {
    return !kept_ && use_ != TabUse::kLookup && Untouched(browser, true);
  }
  void Park() {
    on_detach_.Reset();
    SetModelTaskTab(web_contents(), false);
  }
  void Resume(base::OnceClosure on_detach, ModelBridgeTransport::Reply reply) {
    on_detach_ = std::move(on_detach);
    SetModelTaskTab(web_contents(), true);
    std::move(reply).Run(OK(PageInfo()));
  }
  void Keep() {
    kept_ = true;
    use_ = TabUse::kSeparate;
    requested_ = GURL();
    initial_frame_.reset();
  }
  bool CanReuse(BrowserWindowInterface* browser) const {
    return use_ == TabUse::kReusable && Untouched(browser);
  }
  // End only this peer's scratch work. Explicit comparison tabs, claimed
  // tabs and documents with unsaved state belong to the user.
  bool ReleaseScratch(BrowserWindowInterface* browser, int* closing = nullptr) {
    if (!browser || kept_ || use_ == TabUse::kSeparate ||
        !WorkspaceController::Get().CanChangeAssistantTabs(browser) ||
        !Untouched(browser, false, true)) {
      return false;
    }
    auto* strip = browser->GetTabStripModel();
    const int index = strip->GetIndexOfWebContents(web_contents());
    on_detach_.Reset();
    Keep();
    strip->CloseWebContentsAt(index, TabCloseTypes::CLOSE_NONE);
    if (closing && web_contents()) {
      ++*closing;
    }
    return !web_contents();
  }
  bool CanRelease(BrowserWindowInterface* browser,
                  const std::string& ticket) const {
    return use_ == TabUse::kLookup && !ticket.empty() && ticket == ticket_ &&
           Untouched(browser);
  }

 private:
  bool Untouched(BrowserWindowInterface* browser,
                 bool resume = false,
                 bool cleanup = false) const {
    auto* strip = browser->GetTabStripModel();
    auto* tab = Target();
    // A stalled document can still be the original assistant navigation.
    // Do not grant reads or reuse until it actually finishes.
    if (cleanup && !tab && web_contents() &&
        !web_contents()->IsBeingDestroyed() && !web_contents()->IsCrashed()) {
      auto* frame = web_contents()->GetPrimaryMainFrame();
      if ((committed_ && !left_site_ &&
           origin_.IsSameOriginWith(frame->GetLastCommittedOrigin())) ||
          failed_document_.AsRenderFrameHostIfValid() == frame) {
        tab = web_contents();
      }
    }
    if (!tab || ready_ || tab->GetVisibility() != content::Visibility::HIDDEN ||
        tab->GetController().GetPendingEntry() || tab->IsBeingCaptured() ||
        tab->IsCurrentlyAudible() || tab->HasRecentInteraction() ||
        tab->HasPictureInPictureVideo() || tab->HasPictureInPictureDocument()) {
      return false;
    }
    if (!resume && tab->NeedToFireBeforeUnload()) {
      // Dashboards often install this handler on every visit. For an
      // unactivated, unedited scratch page, allow Chromium's normal close
      // or navigation path to run it. Never skip a site's unload event.
      auto frame = performance_manager::PerformanceManager::
          GetFrameNodeForRenderFrameHost(tab->GetPrimaryMainFrame());
      if (!frame || frame->HadUserActivation() || frame->HadFormInteraction()) {
        return false;
      }
    }
    const int i = strip->GetIndexOfWebContents(tab);
    if (i == TabStripModel::kNoTab || i == strip->active_index() ||
        strip->IsTabPinned(i) || strip->IsTabBlocked(i) ||
        strip->GetTabGroupForTab(i) || strip->GetSplitForTab(i))
      return false;
    // A sidebar pin, rename or folder move need not activate a tab.
    OrganizationModel model;
    if (!ReadOrganization(browser->GetProfile()->GetPrefs(),
                          SpaceIdentity::GetId(browser), &model, nullptr))
      return false;
    const auto* node = model.Find(TabIdentity::ExistingId(tab));
    if (node && (node->saved || node->favorite || !node->parent.empty() ||
                 !node->title.empty()))
      return false;
    auto page = performance_manager::PerformanceManager::
        GetPrimaryPageNodeForWebContents(tab);
    return page && !page->HadUserEdits();
  }

  void Detached(tabs::TabInterface*, tabs::TabInterface::DetachReason) {
    detach_ = {};
    left_site_ = true;
    if (web_contents())
      SetModelTaskTab(web_contents(), false);
    Observe(nullptr);
    if (on_detach_)
      std::move(on_detach_).Run();
    Finish(Fail("The assistant tab was moved or closed."));
  }
  void OnVisibilityChanged(content::Visibility visibility) override {
    if (visibility != content::Visibility::HIDDEN)
      Keep();
  }
  void Finish(base::DictValue result) {
    if (ready_) {
      timeout_.Stop();
      std::move(ready_).Run(std::move(result));
    }
  }
  void Reject(std::string error) {
    // A late failure may arrive after the opening call returned "loading".
    // Retain its bounded diagnostic only for this connection's next reads.
    requested_ = GURL();
    failure_ = error;
    left_site_ = true;
    SetModelTaskTab(web_contents(), false);
    Finish(Fail(std::move(error)));
  }
  void DidFinishNavigation(content::NavigationHandle* nav) override {
    if (!nav->IsInPrimaryMainFrame() || left_site_) {
      return;
    }
    if (replacing_ && nav->GetNavigationId() != navigation_id_) {
      if (nav->HasCommitted() && !nav->IsSameDocument()) {
        Reject("Another document replaced the requested page.");
      }
      return;
    }
    if (!nav->HasCommitted()) {
      if (!awaiting_document_ || committed_) {
        return;
      }
      auto* headers = nav->GetResponseHeaders();
      // A 204 or network failure can leave the previous scratch document
      // behind. Remember its identity for cleanup only. A replaced document
      // or a sign-in redirect must never be closed via this path.
      if (!nav->IsDownload() &&
          (nav->GetNetErrorCode() != 0 ||
           (headers && headers->response_code() == 204))) {
        failed_document_ =
            web_contents()->GetPrimaryMainFrame()->GetWeakDocumentPtr();
      }
      if (nav->IsDownload()) {
        Reject("The server returned a download instead of a readable page.");
      } else if (headers && headers->response_code() == 204) {
        Reject("HTTP 204. The server returned no document.");
      } else {
        Reject("Navigation stopped before a document loaded. Network code " +
               std::to_string(nav->GetNetErrorCode()) + ".");
      }
      return;
    }
    if (awaiting_document_ && committed_ && !nav->IsSameDocument()) {
      // An SPA can bootstrap at its origin root and use replaceState to
      // restore the requested route before DOMContentLoaded. The first
      // document alone may initiate one such hop. No intermediate reads.
      const auto& token = nav->GetInitiatorFrameToken();
      if (!initial_frame_ || !token || !nav->IsRendererInitiated() ||
          nav->HasUserGesture() || nav->IsPost() || nav->WasServerRedirect() ||
          nav->GetInitiatorOrigin() != origin_ ||
          content::GlobalRenderFrameHostToken(nav->GetInitiatorProcessId(),
                                              *token) != *initial_frame_ ||
          nav->GetURL().path() != "/" ||
          web_contents()->GetVisibility() != content::Visibility::HIDDEN) {
        Reject("Another document replaced the page before it finished loading.");
        return;
      }
      initial_frame_.reset();
      restoring_route_ = true;
    } else if (!committed_ && nav->GetURL() == requested_ &&
               !nav->IsSameDocument() && !nav->WasServerRedirect()) {
      initial_frame_ = nav->GetRenderFrameHost()->GetGlobalFrameToken();
    }
    replacing_ = false;
    committed_ = true;
    if (!awaiting_document_) {
      // A dashboard can adjust its URL without user input. Invalidate
      // follow-link authority, but keep normal scratch ownership. Any real
      // interaction or edit still blocks reuse and cleanup.
      if (nav->IsSameDocument() && !nav->HasUserGesture() &&
          nav->IsRendererInitiated() && use_ != TabUse::kLookup) {
        route_changed_ = true;
      } else {
        Keep();
      }
    }
    if (nav->IsErrorPage()) {
      failed_document_ = nav->GetRenderFrameHost()->GetWeakDocumentPtr();
      Reject("The browser loaded an error page. Network code " +
             std::to_string(nav->GetNetErrorCode()) + ".");
    } else if (!origin_.IsSameOriginWith(nav->GetURL())) {
      // Only expose the destination origin, never an SSO path or query.
      std::string destination =
          awaiting_document_ && nav->WasServerRedirect() &&
                  nav->GetURL().SchemeIsHTTPOrHTTPS()
              ? " to " + url::Origin::Create(nav->GetURL()).Serialize()
              : "";
      Reject("The page navigated" + destination +
             " outside the requested origin. Check sign-in in Dandy.");
    } else if (!origin_.IsSameOriginWith(
                   nav->GetRenderFrameHost()->GetLastCommittedOrigin())) {
      // A sandboxed response can have the requested URL but an opaque
      // document origin. It cannot become a readable page by waiting.
      failed_document_ = nav->GetRenderFrameHost()->GetWeakDocumentPtr();
      Reject(
          "The site returned a document with an isolated origin. Dandy cannot "
          "inspect it. Use the site's normal web interface instead of retrying "
          "this address.");
    } else if (nav->IsSameDocument()) {
      // Fragment navigations don't emit another DOMContentLoaded.
      DOMContentLoaded(web_contents()->GetPrimaryMainFrame());
    }
  }
  void DOMContentLoaded(content::RenderFrameHost* frame) override {
    if (!committed_ || !awaiting_document_ || left_site_ ||
        frame != web_contents()->GetPrimaryMainFrame() ||
        !frame->IsDOMContentLoaded()) {
      return;
    }
    initial_frame_.reset();
    if (restoring_route_ &&
        (frame->GetLastCommittedURL() != requested_ ||
         web_contents()->GetVisibility() != content::Visibility::HIDDEN)) {
      Reject("Another document replaced the requested page.");
      return;
    }
    requested_ = GURL();
    awaiting_document_ = false;
    if (Target() && ready_) {
      auto data = PageInfo();
      if (use_ == TabUse::kLookup) {
        ticket_ = base::Uuid::GenerateRandomV4().AsLowercaseString();
        data.Set("read_ticket", ticket_);
      }
      Finish(OK(std::move(data)));
    }
  }
  base::DictValue PageInfo() const {
    auto data = base::DictValue()
                    .Set("status", "ready")
                    .Set("origin", origin_.Serialize());
    auto* entry = web_contents()->GetController().GetLastCommittedEntry();
    if (entry && entry->GetHttpStatusCode() > 0) {
      data.Set("http_status", entry->GetHttpStatusCode());
    }
    const auto mime = web_contents()->GetContentsMimeType();
    if (mime == "application/json" || mime.ends_with("+json")) {
      data.Set("format", "json");
    } else if (mime == "text/plain") {
      data.Set("format", "text");
    }
    return data;
  }
  void WebContentsDestroyed() override {
    Finish(Fail("The assistant tab was closed."));
  }
  void TimedOut() {
    // Keep the task bound to this peer. A waiting read may observe only
    // the requested document, even when it commits after the deadline.
    base::DictValue data;
    if (committed_ && !left_site_ && web_contents() &&
        origin_.IsSameOriginWith(
            web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin())) {
      data = PageInfo();
    }
    Finish(OK(
        std::move(data)
            .Set("status", "loading")
            .Set("origin", origin_.Serialize())
            .Set("phase", committed_ ? "document" : "navigation")
            .Set("next",
                 "Use read_section with query. Include wait_ms if supported. "
                 "If waiting is unavailable, retry the read without wait_ms. "
                 "Do not reopen the page.")));
  }
  content::WeakDocumentPtr failed_document_;
  std::string failure_;
  bool awaiting_document_ = true;
  bool committed_ = false;
  GURL requested_;
  const url::Origin origin_;
  std::optional<content::GlobalRenderFrameHostToken> initial_frame_;
  bool restoring_route_ = false;
  bool left_site_ = false;
  ModelBridgeTransport::Reply ready_;
  base::OneShotTimer timeout_;
  base::OnceClosure on_detach_;
  TabUse use_;
  bool route_changed_ = false;
  bool kept_ = web_contents()->GetVisibility() != content::Visibility::HIDDEN;
  bool replacing_ = false;
  int64_t navigation_id_ = 0;
  base::CallbackListSubscription activation_;
  std::string ticket_;
  base::CallbackListSubscription detach_;
  base::WeakPtrFactory<TaskTab> weak_{this};
};

struct Peer {
  std::unique_ptr<ModelBridgeTransport> transport;
  bool authenticated = false;
  // Keep a live task on its original strip even when another mirror gains
  // focus.
  base::WeakPtr<BrowserWindowInterface> owner;
  // Only the current document has a grant. Parked observers have no page
  // access and exist solely to invalidate a return after user interaction.
  std::map<std::string, std::unique_ptr<TaskTab>> parked;
  std::string slot;
  std::unique_ptr<TaskTab> task;
  base::DictValue FinishTask(BrowserWindowInterface* browser) {
    grant.reset();
    int closing = 0;
    int closed = task && task->ReleaseScratch(browser, &closing) ? 1 : 0;
    for (auto& [key, saved] : parked) {
      closed += saved->ReleaseScratch(browser, &closing);
    }
    parked.clear();
    owner.reset();
    task.reset();
    slot.clear();
    return base::DictValue().Set("closed", closed).Set("closing", closing);
  }
  void SwitchTo(const std::string& next,
                BrowserWindowInterface* browser,
                bool preserve = false) {
    grant.reset();
    if (task && !slot.empty() && slot != next && task->CanResume(browser)) {
      if (parked.size() >= 16) {
        parked.begin()->second->ReleaseScratch(browser);
        parked.erase(parked.begin());
      }
      task->Park();
      parked[slot] = std::move(task);
    }
    if (task && !preserve) {
      task->ReleaseScratch(browser);
    }
    task.reset();
    slot = next;
    if (auto previous = parked.extract(slot); !previous.empty() && !preserve) {
      previous.mapped()->ReleaseScratch(browser);
    }
  }
  std::unique_ptr<ModelQueryGrant> grant;
};

// One waiting invitation per host. A successful handshake immediately publishes
// the next invitation. References and pending replies belong to a single peer.
class Lease {
 public:
  Lease(Profile* profile,
        std::string host,
        const base::DictValue& record,
        scoped_refptr<base::SequencedTaskRunner> files)
      : profile_(profile),
        host_(std::move(host)),
        dir_(PairDir(profile, host_)),
        files_(std::move(files)) {
    const auto* space = record.FindString("space");
    const auto* site = record.FindString("actions");
    if (!space || space->empty() || !site) {
      return;
    }
    token_ = base::Uuid::GenerateRandomV4().AsLowercaseString();
    space_ = *space;
    action_origin_ = *site;
    expires_ = base::Time::FromSecondsSinceUnixEpoch(
        record.FindDouble("expires").value_or(0));
    if (Active()) {
      expiration_.Start(FROM_HERE, expires_ - base::Time::Now(),
                        base::BindOnce(&Lease::Stop, weak_.GetWeakPtr()));
      Listen();
    }
  }
  ~Lease() { Stop(); }
  bool Active() const { return expires_ > base::Time::Now(); }
  base::TimeDelta retry_delay_for_testing() const { return failure_delay_; }

 private:
  void Stop() {
    expires_ = base::Time();
    retry_.Stop();
    weak_.InvalidateWeakPtrs();
    peers_.clear();
    files_->PostTask(
        FROM_HERE,
        base::BindOnce([](base::FilePath file) { base::DeleteFile(file); },
                       dir_.AppendASCII("connection.json")));
  }
  void Listen() {
    if (!Active() || pending_ || retry_.IsRunning() ||
        peers_.size() >= kMaxSessions) {
      return;
    }
    const int id = ++next_id_;
    pending_ = id;
    peers_[id].transport = std::make_unique<ModelBridgeTransport>(
        base::BindRepeating(&Lease::Request, weak_.GetWeakPtr(), id),
        base::BindOnce(&Lease::Closed, weak_.GetWeakPtr(), id),
        base::BindOnce(&Lease::Ready, weak_.GetWeakPtr(), id),
        expires_ - base::Time::Now(),
        action_origin_ == kTaskTabs
            ? ModelBridgeTransport::Budget::kAssistantTabs
            : ModelBridgeTransport::Budget::kStandard);
  }
  void Ready(int id, base::FilePath endpoint, std::string) {
    if (id != pending_ || !Active()) {
      return;
    }
    if (endpoint.empty()) {
      SetupFailed(id);
      return;
    }
    auto data = base::DictValue()
                    .Set("endpoint", endpoint.value())
                    .Set("token", token_)
                    .Set("expires", expires_.InSecondsFSinceUnixEpoch());
    files_->PostTaskAndReplyWithResult(
        FROM_HERE,
        base::BindOnce(&Publish, dir_, base::WriteJson(data).value()),
        base::BindOnce(&Lease::Published, weak_.GetWeakPtr(), id));
  }
  void Published(int id, bool ok) {
    if (id != pending_) {
      return;
    }
    if (!ok) {
      SetupFailed(id);
      return;
    }
    failure_delay_ = base::TimeDelta();
  }
  void SetupFailed(int id) {
    peers_.erase(id);
    pending_ = 0;
    // A missing or unwritable publication directory may persist over a
    // seven-day pairing. Back off only listener setup; active peers continue.
    failure_delay_ = std::clamp(2 * failure_delay_, base::Milliseconds(250),
                                base::Minutes(1));
    retry_.Start(FROM_HERE, failure_delay_, this, &Lease::Listen);
  }
  void Closed(int id, std::string) {
    auto peer = peers_.extract(id);
    if (peer.empty()) {
      return;
    }
    if (peer.mapped().authenticated && action_origin_ == kTaskTabs) {
      peer.mapped().FinishTask(TaskBrowser(peer.mapped()));
    }
    if (id == pending_) {
      pending_ = 0;
    }
    if (!pending_ && !retry_.IsRunning()) {
      retry_.Start(FROM_HERE, base::Milliseconds(250), this, &Lease::Listen);
    }
  }
  bool MatchesSpace(BrowserWindowInterface* browser) const {
    return browser && !browser->IsDeleteScheduled() &&
           browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
           browser->GetProfile() == profile_ && profile_->IsRegularProfile() &&
           SpaceIdentity::GetId(browser) == space_;
  }
  bool RegularSession() const {
    auto* last = GlobalBrowserCollection::GetInstance()->GetLastActiveBrowser();
    return Active() && last &&
           last->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
           last->GetProfile()->IsRegularProfile() &&
           WorkspaceController::Get().presented_browser();
  }
  BrowserWindowInterface* Current() const {
    auto* browser = WorkspaceController::Get().presented_browser();
    return RegularSession() && MatchesSpace(browser) ? browser : nullptr;
  }
  // Never select or restore a Space here. A background request may only
  // target the retained regular browser of its exact assistant-tab lease.
  BrowserWindowInterface* TaskBrowser(const Peer& peer) const {
    if (action_origin_ != kTaskTabs || !RegularSession()) {
      return nullptr;
    }
    if (peer.owner) {
      return MatchesSpace(peer.owner.get()) ? peer.owner.get() : nullptr;
    }
    auto* target = WorkspaceController::Get().presented_browser();
    if (MatchesSpace(target)) {
      return target;
    }
    target = nullptr;
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* candidate) {
          if (MatchesSpace(candidate)) {
            target = candidate;
          }
          return !target;
        });
    return target;
  }
  std::string SpaceHint() const {
    for (const auto& space : WorkspaceController::Get().Spaces()) {
      if (space.id == space_ &&
          space.profile_directory ==
              profile_->GetPath().BaseName().AsUTF8Unsafe()) {
        return "Ask the user to select the paired Space “" +
               space.DisplayName() +
               "” in a regular Dandy window, then retry. No Space was "
               "switched.";
      }
    }
    return "Select the paired Space in a regular Dandy window. If it was "
           "deleted, reconnect in Model access.";
  }
  void OpenTask(int id,
                TabUse use,
                base::TimeDelta timeout,
                const std::string& address,
                std::string slot,
                bool follow,
                ModelBridgeTransport::Reply reply) {
    const GURL url(address.size() <= 8192 ? address : "");
    if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.has_username() ||
        url.has_password()) {
      std::move(reply).Run(
          Fail("Enter an absolute HTTP or HTTPS URL without credentials.")
              .Set("navigation_started", false));
      return;
    }
    auto it = peers_.find(id);
    auto* browser = it == peers_.end() ? nullptr : TaskBrowser(it->second);
    if (!browser ||
        !WorkspaceController::Get().CanChangeAssistantTabs(browser)) {
      std::move(reply).Run(
          Fail(browser ? "Finish the open dialog or drag in Dandy, then retry."
                       : SpaceHint())
              .Set("navigation_started", false));
      return;
    }
    auto& peer = it->second;
    if (use != TabUse::kSeparate && peer.task &&
        peer.task->AwaitingResponse()) {
      std::move(reply).Run(
          Fail("The previous page is still loading. Use "
               "read_section with wait_ms or new_tab for a separate page.")
              .Set("navigation_started", false));
      return;
    }
    // Returning to the same task and exact URL needs no second network
    // request. Never search the user's tabs, another peer, or a different plan.
    if (use == TabUse::kReusable && !slot.empty() && !follow) {
      auto parked = peer.parked.find(slot);
      if (parked != peer.parked.end() && parked->second->Matches(browser, url)) {
        auto resumed = std::move(parked->second);
        peer.parked.erase(parked);
        peer.SwitchTo(slot, browser);
        peer.task = std::move(resumed);
      }
      if (peer.slot == slot && peer.task && peer.task->Matches(browser, url)) {
        peer.grant.reset();
        peer.task->Resume(
            base::BindOnce(&Lease::Detached, weak_.GetWeakPtr(), id),
            std::move(reply));
        return;
      }
    }
    if (use != TabUse::kLookup && peer.task && peer.slot == slot &&
        (follow ? peer.task->CanContinue(browser)
                : use == TabUse::kReusable && peer.task->CanReuse(browser))) {
      auto* tab = peer.task->Target();
      use = peer.task->use();
      peer.grant.reset();
      peer.task.reset();
      peer.task = std::make_unique<TaskTab>(
          tab, url, use, timeout,
          base::BindOnce(&Lease::Detached, weak_.GetWeakPtr(), id),
          std::move(reply));
      peer.task->Navigate(url);
      return;
    }
    content::OpenURLParams params(url, content::Referrer(),
                                  WindowOpenDisposition::kNewBackgroundTab,
                                  ui::PAGE_TRANSITION_LINK, false);
    // Browser-initiated opens default to a user gesture, which asks the
    // navigator to show the entire window even for a background tab.
    params.user_gesture = false;
    auto* opened = browser->OpenURL(params, {});
    if (!opened || browser->GetTabStripModel()->GetIndexOfWebContents(opened) ==
                       TabStripModel::kNoTab) {
      std::move(reply).Run(
          Fail("Could not open an assistant tab in this Space."));
      return;
    }
    peer.owner = browser->GetWeakPtr();
    peer.SwitchTo(slot, browser, use == TabUse::kSeparate && !follow);
    peer.task = std::make_unique<TaskTab>(
        opened, url, use, timeout,
        base::BindOnce(&Lease::Detached, weak_.GetWeakPtr(), id),
        std::move(reply));
  }
  void Detached(int id) {
    auto it = peers_.find(id);
    if (it != peers_.end())
      it->second.grant.reset();
  }
  void Request(int id,
               base::DictValue request,
               ModelBridgeTransport::Reply reply) {
    auto it = peers_.find(id);
    const auto* method = request.FindString("method");
    const auto* args = request.FindDict("params");
    if (!Active() || it == peers_.end() || !method || !args) {
      std::move(reply).Run(Fail("Access expired or the request was invalid."));
      return;
    }
    auto& peer = it->second;
    if (!peer.authenticated) {
      const auto* supplied = args->FindString("pairing_token");
      if (*method != "hello" || args->FindInt("protocol") != 1 || !supplied ||
          *supplied != token_) {
        std::move(reply).Run(Fail("This installed connector is not paired."));
        return;
      }
      peer.authenticated = true;
      failure_delay_ = base::TimeDelta();
      pending_ = 0;
      Listen();
      auto hello = base::DictValue().Set("protocol", 1);
      if (action_origin_ == kTaskTabs) {
        hello.Set("task_slots", true);
        hello.Set("max_navigation_wait_ms",
                  ModelBridgeTransport::kMaxNavigationWaitMs);
      }
      std::move(reply).Run(OK(std::move(hello)));
      return;
    }
    const bool task_mode = action_origin_ == kTaskTabs;
    const bool task_request =
        task_mode &&
        (*method == "open_page" || *method == "finish_read" ||
         *method == "finish_task" || ModelPageTools::Supports(*method));
    auto* browser = task_request ? TaskBrowser(peer) : Current();
    if (!browser) {
      std::move(reply).Run(Fail(SpaceHint()).Set("navigation_started", false));
      return;
    }
    if (!task_request) {
      if (auto result = HandleModelControl(browser, host_, *method, *args)) {
        std::move(reply).Run(std::move(*result));
        return;
      }
    }
    if (*method == "finish_task" && task_mode && args->empty()) {
      std::move(reply).Run(OK(peer.FinishTask(browser)));
      return;
    }
    if (*method == "finish_read" && task_mode) {
      auto* strip = browser->GetTabStripModel();
      auto* ticket = args->FindString("ticket");
      const bool close =
          args->size() == 1 && ticket && peer.task &&
          WorkspaceController::Get().CanChangeAssistantTabs(browser) &&
          peer.task->CanRelease(browser, *ticket);
      bool closed = false;
      if (close) {
        auto* tab = peer.task->Target();
        peer.task->Keep();
        strip->CloseWebContentsAt(strip->GetIndexOfWebContents(tab),
                                  TabCloseTypes::CLOSE_NONE);
        closed = !peer.task->web_contents();
      }
      std::move(reply).Run(OK(base::DictValue().Set("closed", closed)));
      return;
    }
    const bool lookup = args->FindBool("lookup").value_or(false);
    const auto* slot = args->FindString("task_slot");
    const auto timeout_ms = args->FindInt("timeout_ms");
    // Updated connectors negotiate five minutes. Older adapters have a
    // 95-second socket deadline, so keep their shorter handoff to reads.
    const auto wait = base::Milliseconds(timeout_ms.value_or(20000));
    if (*method == "open_page") {
      if (!task_mode) {
        std::move(reply).Run(
            Fail("Choose Browse in assistant tabs in Model access and "
                 "update access for this host."));
        return;
      }
      const bool separate = args->FindBool("new_tab").value_or(false);
      if (args->size() !=
              (lookup || separate ? 2u : 1u) + (timeout_ms ? 1u : 0u) +
                  (slot ? 1u : 0u) ||
          (slot && (lookup || !base::Uuid::ParseLowercase(*slot).is_valid())) ||
          (timeout_ms && (*timeout_ms < 1000 ||
                          *timeout_ms > ModelBridgeTransport::kMaxNavigationWaitMs)) ||
          (separate && !args->FindString("url"))) {
        std::move(reply).Run(
            Fail("Provide exactly one URL or link reference."));
        return;
      }
      if (const auto* address = args->FindString("url")) {
        const auto use =
            lookup ? TabUse::kLookup
                   : (separate ? TabUse::kSeparate : TabUse::kReusable);
        OpenTask(id, use, wait, *address, slot ? *slot : "", false,
                 std::move(reply));
        return;
      }
      if (!lookup && (slot ? *slot : "") != peer.slot) {
        std::move(reply).Run(Fail("Use a link from the current task.")
                                 .Set("navigation_started", false));
        return;
      }
      if (!args->FindString("link_ref")) {
        std::move(reply).Run(Fail("Expected a URL or link reference."));
        return;
      }
    } else if (!ModelPageTools::Supports(*method)) {
      std::move(reply).Run(Fail("Unsupported page tool."));
      return;
    }
    const bool fresh_read =
        !args->contains("ref") &&
        (*method == "read_section" || *method == "page_preview" ||
         *method == "outline_page" || *method == "find_controls" ||
         *method == "get_links" || *method == "get_page_address");
    if (task_mode && peer.task && fresh_read && !peer.task->failure().empty()) {
      std::move(reply).Run(Fail(peer.task->failure()));
      return;
    }
    // Only advertise a transient state for a fresh read. An old ref must
    // never be retried against the replacement document.
    if (task_mode && peer.task && fresh_read &&
        peer.task->LoadingIn(browser->GetTabStripModel())) {
      std::move(reply).Run(Fail("Assistant tab is navigating."));
      return;
    }
    auto* tab = task_mode ? (peer.task ? peer.task->Target() : nullptr)
                          : browser->GetTabStripModel()->GetActiveWebContents();
    if (task_mode &&
        (!tab || browser->GetTabStripModel()->GetIndexOfWebContents(tab) ==
                     TabStripModel::kNoTab)) {
      std::move(reply).Run(
          Fail("Use open_page to open the intended site in this chat. Its tab "
               "must remain in the paired space."));
      return;
    }
    if (!tab || !tab->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
      std::move(reply).Run(
          Fail("Select an HTTP or HTTPS page in the paired space."));
      return;
    }
    auto* frame = tab->GetPrimaryMainFrame();
    if (!peer.grant || !peer.grant->CanReadSelectedPage(browser)) {
      ModelQueryAccess access;
      access.selected_page = true;
      access.interact_site =
          task_mode ||
          (!action_origin_.empty() &&
           frame->GetLastCommittedOrigin().Serialize() == action_origin_);
      std::string error;
      peer.grant = ModelQueryGrant::Create(browser, host_, access, &error,
                                           task_mode ? tab : nullptr);
      if (!peer.grant) {
        std::move(reply).Run(Fail(std::move(error)));
        return;
      }
      peer.grant->SetPairingGuard(base::BindRepeating(
          [](base::WeakPtr<Lease> lease, int id,
             base::WeakPtr<BrowserWindowInterface> owner) {
            if (!owner || !lease) {
              return false;
            }
            auto it = lease->peers_.find(id);
            if (it == lease->peers_.end()) {
              return false;
            }
            return (lease->action_origin_ == kTaskTabs
                        ? lease->TaskBrowser(it->second)
                        : lease->Current()) == owner.get();
          },
          weak_.GetWeakPtr(), id, browser->GetWeakPtr()));
    }
    if (*method == "open_page") {
      // Resolve the opaque handle against a fresh snapshot of this peer's
      // document. Do not send a full URL (potentially a signed link) to the
      // host.
      peer.grant->RunPageTool(
          browser, *method,
          base::DictValue().Set("ref", *args->FindString("link_ref")),
          base::BindOnce(
              [](base::WeakPtr<Lease> lease, int id, bool lookup,
                 std::string slot,
                 base::TimeDelta timeout, ModelBridgeTransport::Reply reply,
                 std::optional<base::DictValue> data, std::string error) {
                const auto* url =
                    data ? data->FindString("destination") : nullptr;
                if (!lease || !url) {
                  std::move(reply).Run(
                      Fail(error.empty() ? "Link expired." : std::move(error))
                          .Set("navigation_started", false));
                  return;
                }
                lease->OpenTask(id,
                                lookup ? TabUse::kLookup : TabUse::kSeparate,
                                timeout, *url, std::move(slot), true,
                                std::move(reply));
              },
              weak_.GetWeakPtr(), id, lookup, slot ? *slot : "", wait,
              std::move(reply)));
      return;
    }
    // An expired ref from another task has no effect on this page.
    // Protect only the precise tab that actually received an action.
    auto action = peer.task && (*method == "activate_control" ||
                                *method == "fill_field")
                      ? peer.task->GetWeakPtr()
                      : base::WeakPtr<TaskTab>();
    peer.grant->RunPageTool(
        browser, *method, args->Clone(),
        base::BindOnce(
            [](base::WeakPtr<TaskTab> action, ModelBridgeTransport::Reply reply,
               std::optional<base::DictValue> data, std::string error) {
              if (action && data)
                action->Keep();
              std::move(reply).Run(data ? OK(std::move(*data))
                                        : Fail(std::move(error)));
            },
            action, std::move(reply)));
  }
  raw_ptr<Profile> profile_;
  const std::string host_;
  std::string token_;
  std::string space_;
  std::string action_origin_;
  base::FilePath dir_;
  scoped_refptr<base::SequencedTaskRunner> files_;
  base::Time expires_;
  base::OneShotTimer expiration_;
  base::OneShotTimer retry_;
  base::TimeDelta failure_delay_;
  int next_id_ = 0;
  int pending_ = 0;
  std::map<int, Peer> peers_;
  base::WeakPtrFactory<Lease> weak_{this};
};

base::FilePath BundledClient() {
  return base::apple::OuterBundlePath().AppendASCII(
      "Contents/Resources/personal_model_bridge_mcp.py");
}
std::string InstallClient(const base::FilePath& script,
                          const std::string& host,
                          const base::FilePath& dir,
                          bool refresh);

bool ClientNeedsRefresh(const base::FilePath& script,
                        const std::string& host,
                        const base::FilePath& dir,
                        const base::FilePath& root) {
  const auto client = root.AppendASCII(host);
  const auto adapter = client.AppendASCII("browser_mcp.py");
  const auto binding = client.AppendASCII("binding");
  std::string path;
  if (base::IsLink(root) || base::IsLink(client) || base::IsLink(adapter) ||
      base::IsLink(binding) || !base::PathExists(script) ||
      !base::ReadFileToStringWithMaxSize(binding, &path, 8192) ||
      path != dir.value() || !base::PathExists(adapter)) {
    return false;
  }
  return !base::ContentsEqual(script, adapter);
}

// Startup only. No host CLI, registration edits or grant changes. Skip the
// interpreter entirely when the bound client is already up to date.
void RefreshClient(base::FilePath script,
                   std::string host,
                   base::FilePath dir) {
  const auto support =
      base::GetHomeDir().AppendASCII("Library/Application Support");
  // The second folder predates the Dandy name. Older registrations still use it.
  if (ClientNeedsRefresh(script, host, dir,
                         support.AppendASCII("Dandy Connectors")) ||
      ClientNeedsRefresh(script, host, dir,
                         support.AppendASCII("Personal Chromium Connectors"))) {
    InstallClient(script, host, dir, true);
  }
}

class Pairings final : public base::SupportsUserData::Data {
 public:
  explicit Pairings(Profile* profile) : profile_(profile) {
    const auto& saved = profile_->GetPrefs()->GetDict(kPref);
    for (auto host : {"codex", "claude"}) {
      if (auto* grant = saved.FindDict(host)) {
        Start(host, *grant);
        if (Has(host)) {
          files_->PostTask(FROM_HERE,
                           base::BindOnce(&RefreshClient, BundledClient(), host,
                                          PairDir(profile, host)));
        }
      }
    }
  }
  static Pairings& Get(Profile* profile) {
    auto* instance =
        static_cast<Pairings*>(profile->GetUserData(kPairingService));
    if (!instance) {
      auto owned = std::make_unique<Pairings>(profile);
      instance = owned.get();
      profile->SetUserData(kPairingService, std::move(owned));
    }
    return *instance;
  }
  void Start(const std::string& host, const base::DictValue& record) {
    hosts_.erase(host);
    hosts_[host] = std::make_unique<Lease>(profile_, host, record, files_);
  }
  bool Has(const std::string& host) const {
    auto it = hosts_.find(host);
    return it != hosts_.end() && it->second->Active();
  }
  base::TimeDelta RetryDelayForTesting(const std::string& host) const {
    auto it = hosts_.find(host);
    return it == hosts_.end() ? base::TimeDelta()
                              : it->second->retry_delay_for_testing();
  }
  bool BeginInstall(const std::string& host) {
    return !Has(host) && installing_.insert(host).second;
  }
  void EndInstall(const std::string& host) { installing_.erase(host); }
  void Revoke(const std::string& host) {
    hosts_.erase(host);
    ScopedDictPrefUpdate(profile_->GetPrefs(), kPref)->Remove(host);
  }

 private:
  raw_ptr<Profile> profile_;
  scoped_refptr<base::SequencedTaskRunner> files_ =
      base::ThreadPool::CreateSequencedTaskRunner({base::MayBlock()});
  std::map<std::string, std::unique_ptr<Lease>> hosts_;
  std::set<std::string> installing_;
};
std::string InstallClient(const base::FilePath& script,
                          const std::string& host,
                          const base::FilePath& dir,
                          bool refresh) {
  // Finder does not inherit a shell's PATH. The system /usr/bin/python3
  // shim can open a developer-tools installation dialog on a fresh Mac.
  std::vector<base::FilePath> candidates = {
      base::FilePath("/opt/homebrew/bin/python3"),
      base::FilePath("/usr/local/bin/python3"),
      base::FilePath("/Library/Frameworks/Python.framework/Versions/Current/"
                     "bin/python3"),
      base::GetHomeDir().AppendASCII(".local/bin/python3"),
  };
  std::string developer_dir;
  if (base::GetAppOutput(
          std::vector<std::string>{"/usr/bin/xcode-select", "--print-path"},
          &developer_dir)) {
    if (!developer_dir.empty() && developer_dir.back() == '\n') {
      developer_dir.pop_back();
    }
    candidates.push_back(
        base::FilePath(developer_dir).AppendASCII("usr/bin/python3"));
  }
  for (const auto& python : candidates) {
    if (!python.IsAbsolute() || !base::PathExists(python)) {
      continue;
    }
    std::string output;
    if (!base::GetAppOutput(
            std::vector<std::string>{
                python.value(), "-I", "-S", "-c",
                "import sys; sys.exit(sys.version_info < (3, 9))"},
            &output)) {
      continue;
    }
    int status = -1;
    if (base::GetAppOutputWithExitCode(
            std::vector<std::string>{
                python.value(), "-I", "-S", script.value(),
                refresh ? "--refresh-host" : "--install-host", host,
                "--pair-dir", dir.value()},
            &output, &status) &&
        status == 0) {
      return {};
    }
    return output.empty()
               ? "Python started, but the connector installer failed. "
                 "Check your Dandy installation."
               : output.substr(0, 240);
  }
  return "Install Python 3.9 or newer from python.org or Homebrew, then "
         "connect again.";
}
}  // namespace
void RestoreModelPairings(BrowserWindowInterface* browser) {
  if (browser && browser->GetProfile()->IsRegularProfile() &&
      browser->GetProfile()->GetPrefs()->FindPreference(kPref) &&
      !browser->GetProfile()->GetPrefs()->GetDict(kPref).empty()) {
    Pairings::Get(browser->GetProfile());
  }
}
bool HasModelPairing(BrowserWindowInterface* browser, const std::string& host) {
  return ValidHost(host) && browser &&
         browser->GetProfile()->IsRegularProfile() &&
         Pairings::Get(browser->GetProfile()).Has(host);
}
base::TimeDelta ModelPairingRetryDelayForTesting(
    BrowserWindowInterface* browser,
    const std::string& host) {
  return Pairings::Get(browser->GetProfile()).RetryDelayForTesting(host);
}
void AuthorizeModelPairing(BrowserWindowInterface* browser,
                           std::string host,
                           std::string action_origin) {
  if (!ValidHost(host) || !browser || browser->IsDeleteScheduled() ||
      !browser->GetProfile()->IsRegularProfile() ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
    return;
  }
  const auto space = SpaceIdentity::GetId(browser);
  if (space.empty()) {
    return;
  }
  auto* profile = browser->GetProfile();
  auto& service = Pairings::Get(profile);
  auto record =
      base::DictValue()
          .Set("space", space)
          .Set("actions", std::move(action_origin))
          .Set("expires",
               (base::Time::Now() + base::Days(7)).InSecondsFSinceUnixEpoch());
  ScopedDictPrefUpdate(profile->GetPrefs(), kPref)->Set(host, record.Clone());
  service.Start(host, record);
}
void RevokeModelPairing(BrowserWindowInterface* browser,
                        const std::string& host) {
  if (ValidHost(host) && browser && browser->GetProfile()->IsRegularProfile()) {
    Pairings::Get(browser->GetProfile()).Revoke(host);
  }
}
namespace {
std::set<std::string> OpenSites(BrowserWindowInterface* browser) {
  std::set<std::string> sites;
  auto* tabs = browser->GetTabStripModel();
  for (int i = 0; i < tabs->count(); ++i) {
    auto* tab = tabs->GetWebContentsAt(i);
    auto* frame = tab->GetPrimaryMainFrame();
    const auto& origin = frame->GetLastCommittedOrigin();
    if (tab->GetLastCommittedURL().SchemeIsHTTPOrHTTPS() &&
        !frame->IsErrorDocument() && !origin.opaque()) {
      sites.insert(origin.Serialize());
    }
  }
  return sites;
}
}  // namespace

base::DictValue ModelPairingSettings(BrowserWindowInterface* browser) {
  const auto space = WorkspaceController::Get().SpaceForBrowser(browser);
  base::ListValue sites;
  for (const auto& origin : OpenSites(browser)) {
    sites.Append(origin);
  }
  base::DictValue clients;
  const auto& records = browser->GetProfile()->GetPrefs()->GetDict(kPref);
  for (auto host : {"codex", "claude"}) {
    const auto* record = records.FindDict(host);
    if (record && HasModelPairing(browser, host)) {
      const auto* paired_space = record->FindString("space");
      const auto* actions = record->FindString("actions");
      const auto expires = record->FindDouble("expires");
      if (!paired_space || !actions || !expires) {
        continue;
      }
      auto details = base::DictValue()
                         .Set("actions", *actions)
                         .Set("expires", *expires)
                         .Set("here", *paired_space == space.id);
      for (const auto& known : WorkspaceController::Get().Spaces()) {
        if (known.id == *paired_space) {
          details.Set("name", known.name);
          break;
        }
      }
      if (*paired_space == space.id) {
        if (const auto* mode = record->FindString("management")) {
          details.Set("management", *mode);
        }
        if (const auto* changes = record->FindList("changes")) {
          details.Set("changes", changes->Clone());
        }
      }
      clients.Set(host, std::move(details));
    }
  }
  return base::DictValue()
      .Set("space", space.id)
      .Set("name", space.name)
      .Set("sites", std::move(sites))
      .Set("clients", std::move(clients));
}
std::string UpdateModelPairing(BrowserWindowInterface* browser,
                               const std::string& host,
                               const std::string& origin) {
  if (!HasModelPairing(browser, host) || browser->IsDeleteScheduled() ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
    return "The connection changed. Refresh Settings.";
  }
  auto* profile = browser->GetProfile();
  auto* prefs = profile->GetPrefs();
  const auto* saved = prefs->GetDict(kPref).FindDict(host);
  const auto* space = saved ? saved->FindString("space") : nullptr;
  if (!space || space->empty() || *space != SpaceIdentity::GetId(browser)) {
    return "Switch to the connected space to update access.";
  }
  if (!origin.empty() && origin != kTaskTabs &&
      !OpenSites(browser).contains(origin)) {
    return "That site is no longer open in this space.";
  }
  if (saved->FindString("actions") && *saved->FindString("actions") == origin) {
    return {};
  }
  auto updated = saved->Clone();
  updated.Set("actions", origin);
  // Rotate the lease so old references and pending peers cannot carry a
  // permission across the change. Keep the existing MCP registration.
  ScopedDictPrefUpdate(prefs, kPref)->Set(host, updated.Clone());
  Pairings::Get(profile).Start(host, updated);
  return {};
}

std::string UpdateModelManagement(BrowserWindowInterface* browser,
                                  const std::string& host,
                                  const std::string& level) {
  if (!HasModelPairing(browser, host) || browser->IsDeleteScheduled() ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      (level != "off" && level != "read" && level != "manage")) {
    return "Invalid connection or settings access.";
  }
  auto* profile = browser->GetProfile();
  auto* prefs = profile->GetPrefs();
  const auto* record = prefs->GetDict(kPref).FindDict(host);
  const auto* id = record ? record->FindString("space") : nullptr;
  if (!id || id->empty() || *id != SpaceIdentity::GetId(browser)) {
    return "Switch to the connected Space.";
  }
  auto updated = record->Clone();
  updated.Set("management", level);
  ScopedDictPrefUpdate(prefs, kPref)->Set(host, updated.Clone());
  Pairings::Get(profile).Start(host, updated);
  return {};
}
void InstallModelPairing(BrowserWindowInterface* browser,
                         std::string host,
                         std::string origin,
                         base::OnceCallback<void(std::string)> done) {
  if (!ValidHost(host) || !browser ||
      !browser->GetProfile()->IsRegularProfile()) {
    std::move(done).Run("Choose a regular browser window.");
    return;
  }
  if (!origin.empty() && origin != kTaskTabs &&
      !OpenSites(browser).contains(origin)) {
    std::move(done).Run("That site is no longer open in this space.");
    return;
  }
  auto space = SpaceIdentity::GetId(browser);
  if (space.empty()) {
    std::move(done).Run("Choose a browser space first.");
    return;
  }
  auto* profile = browser->GetProfile();
  if (!Pairings::Get(profile).BeginInstall(host)) {
    std::move(done).Run("This assistant is already connected or connecting.");
    return;
  }
  auto dir = PairDir(profile, host);
  auto script = BundledClient();
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock()},
      base::BindOnce(&InstallClient, script, host, dir, false),
      base::BindOnce(
          [](base::WeakPtr<Profile> profile,
             base::WeakPtr<BrowserWindowInterface> browser, std::string host,
             std::string space, std::string origin,
             base::OnceCallback<void(std::string)> done, std::string error) {
            if (profile) {
              Pairings::Get(profile.get()).EndInstall(host);
            }
            if (error.empty() &&
                (!profile || !browser || browser->IsDeleteScheduled() ||
                 space.empty() ||
                 SpaceIdentity::GetId(browser.get()) != space)) {
              error =
                  "The space changed. Connect again in the intended window.";
            }
            if (error.empty()) {
              AuthorizeModelPairing(browser.get(), host, std::move(origin));
            }
            std::move(done).Run(std::move(error));
          },
          profile->GetWeakPtr(), browser->GetWeakPtr(), host, space, origin,
          std::move(done)));
}
}  // namespace personal
