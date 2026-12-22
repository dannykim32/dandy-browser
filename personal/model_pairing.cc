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
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "personal/identity.h"
#include "personal/model_bridge_transport.h"
#include "personal/model_frame_snapshot.h"
#include "personal/model_query_grant.h"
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
class TaskTab final : public content::WebContentsObserver {
 public:
  TaskTab(content::WebContents* tab,
          const GURL& requested,
          ModelBridgeTransport::Reply reply)
      : WebContentsObserver(tab),
        origin_(url::Origin::Create(requested)),
        ready_(std::move(reply)) {
    SetModelTaskTab(tab, true);
    timeout_.Start(FROM_HERE, base::Seconds(20), this, &TaskTab::TimedOut);
  }
  ~TaskTab() override {
    if (web_contents()) {
      SetModelTaskTab(web_contents(), false);
    }
  }
  bool LoadingIn(TabStripModel* strip) const {
    auto* tab = web_contents();
    return tab && !left_site_ && !tab->IsBeingDestroyed() && !tab->IsCrashed() &&
           strip->GetIndexOfWebContents(tab) != TabStripModel::kNoTab &&
           (tab->GetController().GetPendingEntry() ||
            !tab->GetPrimaryMainFrame()->IsDOMContentLoaded());
  }
  content::WebContents* Target() const {
    auto* tab = web_contents();
    if (!tab || left_site_ || tab->IsBeingDestroyed() || tab->IsCrashed()) {
      return nullptr;
    }
    auto* frame = tab->GetPrimaryMainFrame();
    return !frame->IsErrorDocument() && frame->IsDOMContentLoaded() &&
                   origin_.IsSameOriginWith(frame->GetLastCommittedOrigin())
               ? tab
               : nullptr;
  }

 private:
  void Finish(base::DictValue result) {
    if (ready_) {
      timeout_.Stop();
      std::move(ready_).Run(std::move(result));
    }
  }
  void DidFinishNavigation(content::NavigationHandle* nav) override {
    if (!nav->IsInPrimaryMainFrame() || !nav->HasCommitted()) {
      return;
    }
    if (nav->IsErrorPage() || !origin_.IsSameOriginWith(nav->GetURL())) {
      left_site_ = true;
      SetModelTaskTab(web_contents(), false);
      Finish(
          Fail("The tab reached a different origin or an error page. Open the "
               "intended destination explicitly."));
    }
  }
  void DOMContentLoaded(content::RenderFrameHost* frame) override {
    if (frame == web_contents()->GetPrimaryMainFrame() && Target()) {
      Finish(OK(base::DictValue()
                    .Set("status", "ready")
                    .Set("origin", origin_.Serialize())));
    }
  }
  void WebContentsDestroyed() override {
    Finish(Fail("The assistant tab was closed."));
  }
  void TimedOut() {
    Finish(
        Fail("The tab has not finished loading. Try a page read before opening "
             "it again."));
  }
  const url::Origin origin_;
  bool left_site_ = false;
  ModelBridgeTransport::Reply ready_;
  base::OneShotTimer timeout_;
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
        expires_ - base::Time::Now());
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
      std::move(reply).Run(OK(base::DictValue().Set("protocol", 1)));
      return;
    }
    auto* browser = Current();
    if (!browser) {
      std::move(reply).Run(
          Fail("Select the paired space in a regular window."));
      return;
    }
    const bool task_mode = action_origin_ == kTaskTabs;
    if (*method == "open_page") {
      if (!task_mode) {
        std::move(reply).Run(
            Fail("Choose Browse in assistant tabs in Model access and "
                 "update access for this host."));
        return;
      }
      const auto* address = args->FindString("url");
      const GURL url(address && address->size() <= 8192 ? *address : "");
      if (args->size() != 1 || !url.is_valid() || !url.SchemeIsHTTPOrHTTPS() ||
          url.has_username() || url.has_password()) {
        std::move(reply).Run(
            Fail("Enter an absolute HTTP or HTTPS URL without credentials."));
        return;
      }
      if (!CanChangeTabLayout(browser)) {
        std::move(reply).Run(
            Fail("Finish the tab change in the paired window and try again."));
        return;
      }
      content::OpenURLParams params(url, content::Referrer(),
                                    WindowOpenDisposition::kNewBackgroundTab,
                                    ui::PAGE_TRANSITION_LINK, false);
      auto* opened = browser->OpenURL(params, {});
      if (!opened || browser->GetTabStripModel()->GetIndexOfWebContents(
                         opened) == TabStripModel::kNoTab) {
        std::move(reply).Run(
            Fail("The browser could not open an assistant tab in the paired "
                 "space."));
        return;
      }
      peer.grant.reset();
      peer.task = std::make_unique<TaskTab>(opened, url, std::move(reply));
      return;
    }
    if (!ModelPageTools::Supports(*method)) {
      std::move(reply).Run(
          Fail("Select a regular web tab in the paired space, "
               "then try a page tool."));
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
