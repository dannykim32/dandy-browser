// Copyright 2026 Personal Chromium Authors.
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
#include "components/performance_manager/public/graph/page_node.h"
#include "components/performance_manager/public/performance_manager.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "net/http/http_response_headers.h"
#include "personal/identity.h"
#include "personal/model_bridge_transport.h"
#include "personal/model_frame_snapshot.h"
#include "personal/model_query_grant.h"
#include "personal/organization_prefs.h"
#include "personal/workspace.h"
#include "url/origin.h"

namespace personal {
namespace {
constexpr char kPref[] = "personal.model_clients";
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
  void Keep() { use_ = TabUse::kSeparate; }
  bool CanReuse(BrowserWindowInterface* browser) const {
    return use_ == TabUse::kReusable && Untouched(browser);
  }
  bool CanRelease(BrowserWindowInterface* browser,
                  const std::string& ticket) const {
    return use_ == TabUse::kLookup && !ticket.empty() && ticket == ticket_ &&
           Untouched(browser);
  }

 private:
  bool Untouched(BrowserWindowInterface* browser) const {
    auto* strip = browser->GetTabStripModel();
    auto* tab = Target();
    if (!tab || ready_ || tab->GetVisibility() != content::Visibility::HIDDEN ||
        tab->GetController().GetPendingEntry() || tab->IsBeingCaptured() ||
        tab->IsCurrentlyAudible() || tab->HasRecentInteraction() ||
        tab->HasPictureInPictureVideo() || tab->HasPictureInPictureDocument() ||
        tab->NeedToFireBeforeUnload()) {
      return false;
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
      Reject("Another document replaced the page before it finished loading.");
      return;
    }
    replacing_ = false;
    committed_ = true;
    if (!awaiting_document_) {
      Keep();
    }
    if (nav->IsErrorPage()) {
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
    awaiting_document_ = false;
    if (Target() && ready_) {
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
      if (use_ == TabUse::kLookup) {
        ticket_ = base::Uuid::GenerateRandomV4().AsLowercaseString();
        data.Set("read_ticket", ticket_);
      }
      Finish(OK(std::move(data)));
    }
  }
  void WebContentsDestroyed() override {
    Finish(Fail("The assistant tab was closed."));
  }
  void TimedOut() {
    // Keep the task bound to this peer. A waiting read may observe only
    // the requested document, even when it commits after the deadline.
    Finish(OK(
        base::DictValue()
            .Set("status", "loading")
            .Set("origin", origin_.Serialize())
            .Set("phase", committed_ ? "document" : "navigation")
            .Set("next",
                 "Use read_section with query. Include wait_ms if supported. "
                 "If waiting is unavailable, retry the read without wait_ms. "
                 "Do not reopen the page.")));
  }
  std::string failure_;
  bool awaiting_document_ = true;
  bool committed_ = false;
  const url::Origin origin_;
  bool left_site_ = false;
  ModelBridgeTransport::Reply ready_;
  base::OneShotTimer timeout_;
  base::OnceClosure on_detach_;
  TabUse use_;
  bool replacing_ = false;
  int64_t navigation_id_ = 0;
  base::CallbackListSubscription activation_;
  std::string ticket_;
  base::CallbackListSubscription detach_;
};

struct Peer {
  std::unique_ptr<ModelBridgeTransport> transport;
  bool authenticated = false;
  std::unique_ptr<TaskTab> task;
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
    if (!peers_.erase(id)) {
      return;
    }
    if (id == pending_) {
      pending_ = 0;
    }
    if (!pending_ && !retry_.IsRunning()) {
      retry_.Start(FROM_HERE, base::Milliseconds(250), this, &Lease::Listen);
    }
  }
  BrowserWindowInterface* Current() const {
    auto* last_active =
        GlobalBrowserCollection::GetInstance()->GetLastActiveBrowser();
    // Cocoa can still name a parked regular window while the assistant has
    // focus.
    auto* browser = WorkspaceController::Get().presented_browser();
    if (!Active() || !last_active ||
        last_active->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
        !last_active->GetProfile()->IsRegularProfile() || !browser ||
        browser->IsDeleteScheduled() || browser->GetProfile() != profile_ ||
        SpaceIdentity::GetId(browser) != space_) {
      return nullptr;
    }
    return browser;
  }
  void OpenTask(int id,
                TabUse use,
                base::TimeDelta timeout,
                const std::string& address,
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
    auto* browser = Current();
    if (action_origin_ != kTaskTabs || it == peers_.end() || !browser ||
        !CanChangeTabLayout(browser)) {
      std::move(reply).Run(Fail("Select the paired Space and retry.")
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
    if (use == TabUse::kReusable && peer.task && peer.task->CanReuse(browser)) {
      auto* tab = peer.task->Target();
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
    peer.grant.reset();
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
      if (action_origin_ == kTaskTabs)
        hello.Set("max_navigation_wait_ms",
                  ModelBridgeTransport::kMaxNavigationWaitMs);
      std::move(reply).Run(OK(std::move(hello)));
      return;
    }
    auto* browser = Current();
    if (!browser) {
      std::move(reply).Run(Fail("Select the paired space in a regular window.")
                               .Set("navigation_started", false));
      return;
    }
    const bool task_mode = action_origin_ == kTaskTabs;
    if (*method == "finish_read" && task_mode) {
      auto* strip = browser->GetTabStripModel();
      auto* ticket = args->FindString("ticket");
      const bool close = args->size() == 1 && ticket && peer.task &&
                         CanChangeTabLayout(browser) &&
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
              (lookup || separate ? 2u : 1u) + (timeout_ms ? 1u : 0u) ||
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
        OpenTask(id, use, wait, *address, std::move(reply));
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
    if (task_mode && peer.task && *method == "read_section" &&
        !peer.task->failure().empty()) {
      std::move(reply).Run(Fail(peer.task->failure()));
      return;
    }
    // Only advertise a transient state for a fresh read. An old ref must
    // never be retried against the replacement document.
    if (task_mode && peer.task && *method == "read_section" &&
        !args->contains("ref") &&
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
          [](base::WeakPtr<Lease> lease,
             base::WeakPtr<BrowserWindowInterface> owner) {
            return owner && lease && lease->Current() == owner.get();
          },
          weak_.GetWeakPtr(), browser->GetWeakPtr()));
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
                                timeout, *url, std::move(reply));
              },
              weak_.GetWeakPtr(), id, lookup, wait, std::move(reply)));
      return;
    }
    if (peer.task && (*method == "activate_control" || *method == "fill_field"))
      peer.task->Keep();
    peer.grant->RunPageTool(
        browser, *method, args->Clone(),
        base::BindOnce(
            [](ModelBridgeTransport::Reply reply,
               std::optional<base::DictValue> data, std::string error) {
              std::move(reply).Run(data ? OK(std::move(*data))
                                        : Fail(std::move(error)));
            },
            std::move(reply)));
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

class Pairings final : public base::SupportsUserData::Data {
 public:
  explicit Pairings(Profile* profile) : profile_(profile) {
    const auto& saved = profile_->GetPrefs()->GetDict(kPref);
    for (auto host : {"codex", "claude"}) {
      if (auto* grant = saved.FindDict(host)) {
        Start(host, *grant);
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
                          const base::FilePath& dir) {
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
            std::vector<std::string>{python.value(), "-I", "-S", script.value(),
                                     "--install-host", host, "--pair-dir",
                                     dir.value()},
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
  auto script = base::apple::OuterBundlePath().AppendASCII(
      "Contents/Resources/personal_model_bridge_mcp.py");
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock()},
      base::BindOnce(&InstallClient, script, host, dir),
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
