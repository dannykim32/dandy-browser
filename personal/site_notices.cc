// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_notices.h"

#include <algorithm>
#include <memory>
#include <set>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/string_util.h"
#include "base/supports_user_data.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/task/thread_pool.h"
#include "base/timer/timer.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_service_observer.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/storage_partition.h"
#include "net/base/load_flags.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "url/gurl.h"

namespace personal::notices {
namespace {
constexpr char kEnabled[] = "dandy.site_notices";
constexpr char kSeen[] = "dandy.site_notices_seen";
constexpr char kFeed[] = "https://haveibeenpwned.com/api/v3/breaches";
constexpr char kKey = 0;
constexpr auto kFresh = base::Days(14);
constexpr auto kLookback = base::Days(90);

bool Regular(Profile* profile) {
  return profile && profile->IsRegularProfile() && !profile->IsOffTheRecord() &&
         !profile->ShutdownStarted();
}

// One request per participating profile, independent of the number of Spaces.
// The only persistent state is consent and the time the user finished review.
class Monitor final : public base::SupportsUserData::Data,
                      public ProfileObserver,
                      public history::HistoryServiceObserver {
 public:
  explicit Monitor(Profile* profile) : profile_(profile) {
    lifetime_.Observe(profile);
    if (Enabled(profile)) {
      Schedule(base::Seconds(30));
    }
  }
  static Monitor* Get(Profile* profile) {
    if (!profile->GetUserData(&kKey)) {
      profile->SetUserData(&kKey, std::make_unique<Monitor>(profile));
    }
    return static_cast<Monitor*>(profile->GetUserData(&kKey));
  }
  void Reset() {
    weak_.InvalidateWeakPtrs();
    timer_.Stop();
    loader_.reset();
    tracker_.TryCancelAll();
    history_.Reset();
    reports_.clear();
    changed_.Notify();
  }
  void OnProfileWillBeDestroyed(Profile*) override {
    lifetime_.Reset();
    Reset();
  }
  void OnHistoryDeletions(history::HistoryService*,
                          const history::DeletionInfo&) override {
    // Even a partial deletion must not leave a stale match visible.
    tracker_.TryCancelAll();
    reports_.clear();
    changed_.Notify();
  }
  void HistoryServiceBeingDeleted(history::HistoryService*) override {
    Reset();
  }

  std::optional<Report> Pending() const {
    const auto seen = profile_->GetPrefs()->GetTime(kSeen);
    const auto now = base::Time::Now();
    for (const auto& report : reports_) {
      if (report.added > seen && report.added >= now - kFresh &&
          report.added <= now) {
        return report;
      }
    }
    return std::nullopt;
  }
  void Dismiss(const Report& report) {
    auto current = Pending();
    if (!current || current->domain != report.domain ||
        current->added != report.added) {
      return;
    }
    std::erase_if(reports_,
                  [&](const Report& r) { return r.domain == report.domain; });
    // A catalog timestamp could identify a site. Persist only the time this
    // batch was reviewed, never the site or which individual reports matched.
    if (!Pending()) {
      profile_->GetPrefs()->SetTime(kSeen, base::Time::Now());
    }
    changed_.Notify();
  }
  void Fetch() {
    if (!Enabled(profile_)) {
      return;
    }
    Schedule(base::Days(1));
    reports_.clear();
    changed_.Notify();
    auto request = std::make_unique<network::ResourceRequest>();
    request->url = GURL(kFeed);
    request->credentials_mode = network::mojom::CredentialsMode::kOmit;
    request->redirect_mode = network::mojom::RedirectMode::kError;
    request->load_flags =
        net::LOAD_DO_NOT_SAVE_COOKIES | net::LOAD_DISABLE_CACHE;
    request->skip_service_worker = true;
    request->headers.SetHeader("User-Agent", "DandyBrowser-SiteNotices/1.0");
    constexpr auto annotation =
        net::DefineNetworkTrafficAnnotation("dandy_public_breach_catalog", R"(
      semantics {
        sender: "Dandy site notices"
        description: "Download the same public breach catalog for local matching."
        trigger: "User enables notices, then on profile startup and daily."
        data: "Fixed URL and application identifier. No history or credentials."
        destination: OTHER
        destination_other: "Have I Been Pwned"
      }
      policy {
        cookies_allowed: NO
        setting: "Site breach notices in the Space menu. Disabled by default."
        policy_exception_justification: "Optional feature of Dandy."
      })");
    loader_ = network::SimpleURLLoader::Create(std::move(request), annotation);
    loader_->SetTimeoutDuration(base::Seconds(20));
    loader_->DownloadToString(
        profile_->GetDefaultStoragePartition()
            ->GetURLLoaderFactoryForBrowserProcess()
            .get(),
        base::BindOnce(&Monitor::Downloaded, weak_.GetWeakPtr()),
        3 * 1024 * 1024);
  }
  base::RepeatingClosureList changed_;

 private:
  void Schedule(base::TimeDelta delay) {
    timer_.Start(FROM_HERE, delay, this, &Monitor::Fetch);
  }
  void Downloaded(std::optional<std::string> body) {
    loader_.reset();
    if (!body || !Enabled(profile_)) {
      return;
    }
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::TaskPriority::BEST_EFFORT},
        base::BindOnce(&ParseReports, std::move(*body), base::Time::Now()),
        base::BindOnce(&Monitor::Match, weak_.GetWeakPtr()));
  }
  void Match(std::vector<Report> reports) {
    if (reports.empty() || !Enabled(profile_)) {
      return;
    }
    auto* service = HistoryServiceFactory::GetForProfile(
        profile_, ServiceAccessType::IMPLICIT_ACCESS);
    if (!service) {
      return;
    }
    if (!history_.IsObserving()) {
      history_.Observe(service);
    }
    const auto now = base::Time::Now();
    service->GetUniqueDomainsVisited(
        now - kLookback, now, history::VisitQuery404sPolicy::kExclude404s,
        base::BindOnce(&Monitor::Matched, weak_.GetWeakPtr(),
                       std::move(reports)),
        &tracker_);
  }
  void Matched(std::vector<Report> reports,
               history::DomainsVisitedResult result) {
    if (!Enabled(profile_)) {
      return;
    }
    // Intersect in memory and retain only the relevant public reports.
    std::set<std::string_view> candidates;
    for (const auto& report : reports) {
      candidates.insert(report.domain);
    }
    std::set<std::string_view> matched;
    for (const auto& domain : result.locally_visited_domains) {
      if (candidates.contains(domain)) {
        matched.insert(domain);
      }
    }
    for (const auto& report : reports) {
      if (matched.contains(report.domain)) {
        reports_.push_back(report);
      }
    }
    changed_.Notify();
  }

  const raw_ptr<Profile> profile_;
  base::ScopedObservation<Profile, ProfileObserver> lifetime_{this};
  base::ScopedObservation<history::HistoryService,
                          history::HistoryServiceObserver>
      history_{this};
  base::OneShotTimer timer_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  base::CancelableTaskTracker tracker_;
  std::vector<Report> reports_;
  base::WeakPtrFactory<Monitor> weak_{this};
};
}  // namespace

std::vector<Report> ParseReports(std::string body, base::Time now) {
  auto list = base::JSONReader::ReadList(body, base::JSON_PARSE_RFC, 12);
  if (!list || list->size() > 5000) {
    return {};
  }
  std::vector<Report> reports;
  using namespace net::registry_controlled_domains;
  for (const auto& item : *list) {
    const auto* entry = item.GetIfDict();
    if (!entry || !entry->FindBool("IsVerified").value_or(false)) {
      continue;
    }
    bool skip = false;
    for (auto key : {"IsFabricated", "IsSensitive", "IsRetired", "IsSpamList",
                     "IsMalware", "IsStealerLog"}) {
      skip |= entry->FindBool(key).value_or(true);
    }
    const auto* host = entry->FindString("Domain");
    const auto* date = entry->FindString("AddedDate");
    base::Time added;
    if (skip || !host || host->empty() || host->size() > 100 ||
        !base::ContainsOnlyChars(*host,
                                 "abcdefghijklmnopqrstuvwxyz0123456789.-") ||
        !date || date->size() != 20 || !date->ends_with('Z') ||
        !base::Time::FromUTCString(date->c_str(), &added) || added > now ||
        added < now - kFresh) {
      continue;
    }
    // Reject subdomain-only reports, public suffixes and shared hosting roots.
    GURL site("https://" + *host + "/");
    if (site.is_valid() && site.host() == *host &&
        HostHasRegistryControlledDomain(*host, EXCLUDE_UNKNOWN_REGISTRIES,
                                        INCLUDE_PRIVATE_REGISTRIES) &&
        GetDomainAndRegistry(site, INCLUDE_PRIVATE_REGISTRIES) == *host &&
        GetDomainAndRegistry(site, EXCLUDE_PRIVATE_REGISTRIES) == *host) {
      reports.push_back({*host, added});
    }
  }
  std::ranges::sort(reports, {}, &Report::added);
  return reports;
}

bool Enabled(Profile* profile) {
  return Regular(profile) && profile->GetPrefs()->GetBoolean(kEnabled);
}
void SetEnabled(Profile* profile, bool enabled) {
  if (!Regular(profile) || enabled == Enabled(profile)) {
    return;
  }
  auto* monitor = Monitor::Get(profile);
  profile->GetPrefs()->SetBoolean(kEnabled, enabled);
  monitor->Reset();
  if (enabled) {
    monitor->Fetch();
  } else {
    profile->GetPrefs()->ClearPref(kSeen);
  }
}
std::optional<Report> Pending(Profile* profile) {
  return Enabled(profile) ? Monitor::Get(profile)->Pending() : std::nullopt;
}
void Dismiss(Profile* profile, const Report& report) {
  if (Enabled(profile)) {
    Monitor::Get(profile)->Dismiss(report);
  }
}
base::CallbackListSubscription Observe(Profile* profile,
                                       base::RepeatingClosure changed) {
  if (!Regular(profile)) {
    return {};
  }
  return Monitor::Get(profile)->changed_.Add(std::move(changed));
}
}  // namespace personal::notices
