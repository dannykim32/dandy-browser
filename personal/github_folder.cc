// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/github_folder.h"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/time_formatting.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/json/values_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "net/http/http_response_headers.h"
#include "ui/base/page_transition_types.h"
#include "url/origin.h"
namespace personal {
namespace {
const char kUserDataKey = 0;
struct SearchFilter {
  GitHubFilter kind;
  const char* query;
};
constexpr auto kFilters = std::to_array<SearchFilter>({
    {GitHubFilter::kReview, "review-requested%3A%40me"},
    {GitHubFilter::kAssigned, "assignee%3A%40me"},
    {GitHubFilter::kAuthored, "author%3A%40me"},
});
const char* SectionKey(GitHubFilter section) {
  switch (section) {
    case GitHubFilter::kAuthored:
      return "authored";
    case GitHubFilter::kReview:
      return "review";
    case GitHubFilter::kAssigned:
      return "assigned";
  }
}
constexpr int kMaxPagesPerFilter = 10;
constexpr size_t kMaxResultsPerFilter = 100;
// A single merge is normal. Losing half a list or an entire multi-PR
// repository at once can also be GitHub silently omitting private results.
// Compare canonical URLs across all roles so a reassignment isn't a loss.
std::set<std::string> SuspiciousLoss(
    const std::vector<GitHubPullRequest>& previous,
    const std::vector<GitHubPullRequest>& current) {
  std::set<std::string> urls, repositories, missing;
  std::map<std::string, int> absent_repositories;
  for (const auto& item : current) {
    urls.insert(item.url);
    repositories.insert(item.repository);
  }
  for (const auto& item : previous) {
    if (!urls.contains(item.url))
      missing.insert(item.url);
    if (!repositories.contains(item.repository))
      ++absent_repositories[item.repository];
  }
  if (missing.size() >= 2 &&
      (missing.size() * 2 >= previous.size() ||
       std::ranges::any_of(absent_repositories, [](const auto& entry) {
         return entry.second >= 2;
       })))
    return missing;
  return {};
}

bool ValidLogin(std::string_view text) {
  return !text.empty() && text.size() <= 39 &&
         std::ranges::all_of(text, [](char c) {
           return base::IsAsciiAlphaNumeric(c) || c == '-';
         });
}
bool SafeName(std::string_view text) {
  return !text.empty() && text.size() <= 100 &&
         std::ranges::all_of(text,
                             [](char c) {
                               return base::IsAsciiAlphaNumeric(c) ||
                                      c == '-' || c == '_' || c == '.';
                             }) &&
         text != "." && text != "..";
}
std::optional<int> PullRequestNumber(const GURL& url, std::string* repository) {
  int number = 0;
  auto parts = base::SplitString(url.path(), "/", base::KEEP_WHITESPACE,
                                 base::SPLIT_WANT_ALL);
  if (!url.is_valid() || !url.SchemeIs("https") || url.host() != "github.com" ||
      url.has_port() || url.has_username() || url.has_password() ||
      url.has_query() || url.has_ref() || parts.size() != 5 ||
      !parts[0].empty() || !SafeName(parts[1]) || !SafeName(parts[2]) ||
      parts[3] != "pull" || !base::StringToInt(parts[4], &number) ||
      number <= 0 || parts[4] != base::NumberToString(number)) {
    return std::nullopt;
  }
  if (repository) {
    *repository = parts[1] + "/" + parts[2];
  }
  return number;
}
bool ValidItem(GitHubPullRequest* item) {
  if (PullRequestNumber(GURL(item->url), &item->repository) != item->number ||
      item->title.empty() || item->title.size() > 4096 ||
      !base::IsStringUTF8(item->title) ||
      item->title.find('\0') != std::string::npos ||
      item->updated.size() > 64) {
    return false;
  }
  base::ReplaceChars(item->title, "\r\n\t", " ", &item->title);
  return true;
}
}  // namespace

bool IsGitHubPullRequestURL(const GURL& url) {
  return PullRequestNumber(url, nullptr).has_value();
}

bool ParseGitHubSearch(std::string_view body,
                       GitHubFilter filter,
                       std::vector<GitHubPullRequest>* results,
                       bool* limited) {
  auto root = base::JSONReader::Read(body, base::JSON_PARSE_RFC);
  const auto* dict = root ? root->GetIfDict() : nullptr;
  const auto* list = dict ? dict->FindList("items") : nullptr;
  auto count = dict ? dict->FindInt("total_count") : std::nullopt;
  auto incomplete = dict ? dict->FindBool("incomplete_results") : std::nullopt;
  if (!list || !count || *count < 0 || !incomplete || *incomplete ||
      list->size() > 100)
    return false;
  std::vector<GitHubPullRequest> parsed;
  for (const auto& value : *list) {
    const auto* row = value.GetIfDict();
    if (!row)
      return false;
    if (!row->FindDict("pull_request") || !row->FindString("state") ||
        *row->FindString("state") != "open")
      continue;
    const auto* url = row->FindString("html_url");
    const auto* title = row->FindString("title");
    const auto* updated = row->FindString("updated_at");
    auto number = row->FindInt("number");
    if (!url || !title || !updated || !number)
      return false;
    GitHubPullRequest item{*url,
                           *title,
                           "",
                           *updated,
                           *number,
                           filter == GitHubFilter::kAssigned,
                           filter == GitHubFilter::kReview};
    item.authored = filter == GitHubFilter::kAuthored;
    if (auto ms = row->FindDouble("created_ms");
        ms && *ms > 0 &&
        *ms <= base::Time::Now().InMillisecondsFSinceUnixEpochIgnoringNull())
      item.created = base::Time::FromMillisecondsSinceUnixEpoch(*ms);
    if (const auto* state = row->FindString("reviewable_state")) {
      if (*state == "draft")
        item.status = GitHubStatus::kDraft;
      else if (*state == "ready")
        item.status = GitHubStatus::kReady;
    }
    if (const auto* author = row->FindString("author");
        author && author->size() <= 100 && base::IsStringUTF8(*author) &&
        author->find('\0') == std::string::npos) {
      item.author = *author;
      base::ReplaceChars(item.author, "\r\n\t", " ", &item.author);
    }
    if (!ValidItem(&item))
      return false;
    parsed.push_back(std::move(item));
  }
  *limited = *limited || static_cast<size_t>(*count) > list->size();
  results->insert(results->end(), parsed.begin(), parsed.end());
  return true;
}
void MergeGitHubPullRequests(std::vector<GitHubPullRequest>* results) {
  // The search page supplies an activity rank, not a PR update timestamp.
  // Emit each URL at its position in the winning role's own search.
  std::map<std::string, GitHubPullRequest> merged;
  for (const auto& item : *results) {
    auto& pr = merged.try_emplace(item.url, item).first->second;
    pr.assigned |= item.assigned;
    pr.review |= item.review;
    pr.authored |= item.authored;
    if (pr.author.empty())
      pr.author = item.author;
    if (pr.created.is_null())
      pr.created = item.created;
    if (item.status != GitHubStatus::kUnknown)
      pr.status = item.status;
  }
  std::vector<GitHubPullRequest> unique;
  for (const auto& item : *results) {
    auto it = merged.find(item.url);
    if (it != merged.end() && it->second.Section() == item.Section()) {
      unique.push_back(std::move(it->second));
      merged.erase(it);
    }
  }
  *results = std::move(unique);
}

// Runs only in a temporary, same-profile GitHub search document. It reads DOM
// metadata and link text; it never reads cookies, storage or authentication
// data.
constexpr char16_t kReadSearch[] =
    uR"JS((() => {
  const account = document.querySelector('meta[name="user-login"]')?.content || '';
  const main = document.querySelector('main');
  const metadata = new Map();
  // GitHub can render a system error alongside some usable rows. Look
  // only at page status elements, never a matching PR title or comment.
  let queryError = Array.from(main?.querySelectorAll(
    'h1,h2,h3,[role="alert"],.flash-error') || []).some(e =>
      !e.querySelector('a[href*="/pull/"]') &&
      /^(?:unable to load page|the page is unavailable due to a system error|some results may be incomplete)\b/i
        .test((e.textContent || '').trim().replace(/\s+/g, ' ')));
  let resultCount = null;
  for (const script of document.querySelectorAll('script[data-target="react-app.embeddedData"]')) {
    if (!script.textContent || script.textContent.length > 2097152) continue;
    try {
      const data = JSON.parse(script.textContent);
      const route = data.payload?.blackbirdSearchRoute || data.payload;
      if (route?.type !== 'pullrequests') continue;
      if (route.errors?.length || route.incomplete_results || route.timed_out)
        queryError = true;
      if (Number.isSafeInteger(route.result_count) && route.result_count >= 0)
        resultCount = route.result_count;
      if (!Array.isArray(route.results)) continue;
      for (const result of route.results.slice(0, 100)) {
        const repo = result.repo?.repository;
        if (repo) {
          const url = 'https://github.com/' + repo.owner_login + '/' + repo.name + '/pull/' + result.number;
          const created = typeof result.created === 'string' &&
              /^\d{4}-\d{2}-\d{2}T/.test(result.created) ? Date.parse(result.created) : NaN;
          metadata.set(url, {
            author: typeof result.author_name === 'string' ? result.author_name.slice(0, 100) : '',
            created_ms: Number.isFinite(created) ? created : 0,
            reviewable_state: ['draft','ready'].includes(result.reviewable_state) ? result.reviewable_state : ''
          });
        }
      }
    } catch {}
  }
  const unique = new Map();
  for (const a of Array.from(main?.querySelectorAll('a[href]') || []).slice(0, 5000)) {
    const u = URL.parse(a.href, location.href);
    if (!u || u.username || u.password) continue;
    // GitHub may link directly to a comment or attach search context.
    // Only store the canonical pull request URL, never the query/fragment.
    u.search = '';
    u.hash = '';
    const m = /^\/([A-Za-z0-9_.-]+)\/([A-Za-z0-9_.-]+)\/pull\/([1-9][0-9]*)$/.exec(u.pathname);
    const title = (a.textContent || '').trim().replace(/\s+/g, ' ').slice(0, 512);
    if (u.origin !== 'https://github.com' || u.href.length > 512 || !m ||
        !title || /^#?\d+$/.test(title) || !Number.isSafeInteger(Number(m[3])) || Number(m[3]) > 2147483647) continue;
    if (!unique.has(u.href)) unique.set(u.href, {
      html_url: u.href, title, number: Number(m[3]), state: 'open',
      updated_at: '', pull_request: {}, ...metadata.get(u.href)
    });
    if (unique.size > 100) break;
  }
  const empty = Array.from(main?.querySelectorAll('h1,h2,h3,.blankslate,[data-testid="results-count"]') || [])
    .some(e => !e.querySelector('a[href*="/pull/"]') &&
      /^(?:0 results?\b|no (?:results|pull requests)\b|your search did not match|we couldn.t find)/i
        .test((e.textContent || '').trim().replace(/\s+/g, ' ')));
  const more = !!document.querySelector('a[rel="next"][href], a.next_page:not(.disabled)[href], a[aria-label="Next Page" i][href], a[aria-label="Next" i][href], button[aria-label="Next Page" i]:not([disabled]):not([aria-disabled="true"])');
  return {
    page_url: location.href, account,
    // Only a hint. Never use a page-provided URL for the sign-in action.
    org_sign_in: Array.from(document.querySelectorAll('a[href]')).some(a =>
      /^single sign-on to see results in\b/i.test(
        (a.textContent || '').trim().replace(/\s+/g, ' ')) ||
      /^single sign-on to see results in\b/i.test(a.getAttribute('aria-label') || '')),
    signed_out: !account && !!document.querySelector('a[href^="/login"], form[action="/session"]'),
    ready: !!main && (unique.size > 0 || empty),
    reported_count: resultCount,
    total_count: unique.size + (more ? 1 : 0), incomplete_results: queryError,
    items: Array.from(unique.values()).slice(0, 100)
  };
})())JS";

GitHubFolder* GitHubFolder::ForProfile(Profile* profile) {
  if (!profile || !profile->IsRegularProfile() || profile->IsOffTheRecord())
    return nullptr;
  auto* existing =
      static_cast<GitHubFolder*>(profile->GetUserData(&kUserDataKey));
  if (existing)
    return existing;
  auto folder = std::make_unique<GitHubFolder>(profile);
  auto* result = folder.get();
  profile->SetUserData(&kUserDataKey, std::move(folder));
  return result;
}
GitHubFolder::GitHubFolder(Profile* profile) : profile_(profile) {
  profile_observation_.Observe(profile_);
  // The unreleased token prototype is superseded. Do not decrypt or reuse any
  // saved token. The website session remains owned entirely by Chromium.
  auto stored = profile_->GetPrefs()->GetDict(kGitHubPref).Clone();
  if (stored.Remove("token"))
    profile_->GetPrefs()->SetDict(kGitHubPref, stored.Clone());
  if (const auto* login = stored.FindString("login");
      login && ValidLogin(*login))
    login_ = *login;
  if (const auto* cache = stored.FindList("cache");
      cache && cache->size() <= std::size(kFilters) * kMaxResultsPerFilter) {
    for (const auto& value : *cache) {
      const auto* row = value.GetIfDict();
      if (!row)
        continue;
      const auto* url = row->FindString("url");
      const auto* title = row->FindString("title");
      const auto* updated = row->FindString("updated");
      auto number = row->FindInt("number");
      if (!url || !title || !updated || !number)
        continue;
      GitHubPullRequest item{*url,
                             *title,
                             "",
                             *updated,
                             *number,
                             row->FindBool("assigned").value_or(false),
                             row->FindBool("review").value_or(false)};
      item.authored = row->FindBool("authored").value_or(false);
      const auto now = base::Time::Now();
      if (auto created = base::ValueToTime(row->Find("created"));
          created && *created > base::Time::UnixEpoch() && *created <= now)
        item.created = *created;
      if (auto seen = base::ValueToTime(row->Find("review_seen"));
          item.review && seen && *seen > base::Time::UnixEpoch() &&
          *seen <= now)
        item.review_seen = *seen;
      // Approvals may be revoked. Only show them after a live check.
      if (auto status = row->FindInt("status");
          status && (*status == static_cast<int>(GitHubStatus::kDraft) ||
                     *status == static_cast<int>(GitHubStatus::kReady)))
        item.status = static_cast<GitHubStatus>(*status);
      if (const auto* author = row->FindString("author");
          author && author->size() <= 100 && base::IsStringUTF8(*author))
        item.author = *author;
      if ((item.authored || item.review || item.assigned) && ValidItem(&item))
        items_.push_back(std::move(item));
    }
  }
  MergeGitHubPullRequests(&items_);
  // Delay until after the profile owns this object and the view can subscribe.
  if (AnyEnabled())
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&GitHubFolder::Refresh, weak_factory_.GetWeakPtr()));
}
GitHubFolder::~GitHubFolder() {
  profile_observation_.Reset();
  StopPage();
}
void GitHubFolder::OnProfileWillBeDestroyed(Profile*) {
  profile_observation_.Reset();
  timer_.Stop();
  StopPage();
  retired_pages_.clear();
}
bool GitHubFolder::Enabled(std::string_view space) const {
  const auto* spaces =
      profile_->GetPrefs()->GetDict(kGitHubPref).FindDict("spaces");
  return spaces && spaces->FindBool(space).value_or(false);
}
bool GitHubFolder::AnyEnabled() const {
  const auto* spaces =
      profile_->GetPrefs()->GetDict(kGitHubPref).FindDict("spaces");
  if (spaces)
    for (const auto [id, value] : *spaces)
      if (value.is_bool() && value.GetBool())
        return true;
  return false;
}
void GitHubFolder::SetEnabled(std::string_view space, bool enabled) {
  auto pref = profile_->GetPrefs()->GetDict(kGitHubPref).Clone();
  pref.EnsureDict("spaces")->Set(space, enabled);
  profile_->GetPrefs()->SetDict(kGitHubPref, std::move(pref));
  if (!enabled)
    std::erase_if(watches_, [&](const Watch& w) { return w.space == space; });
  if (enabled) {
    Refresh();
  } else if (!AnyEnabled()) {
    timer_.Stop();
    provisional_missing_.clear();
    quick_retry_used_ = false;
    next_refresh_ = {};
    requested_weeks_.reset();
    StopPage();
    pending_.clear();
    loading_ = false;
  }
  Changed();
}
bool GitHubFolder::Collapsed(std::string_view space) const {
  const auto* spaces =
      profile_->GetPrefs()->GetDict(kGitHubPref).FindDict("collapsed");
  return spaces && spaces->FindBool(space).value_or(false);
}
void GitHubFolder::ToggleCollapsed(std::string_view space) {
  auto pref = profile_->GetPrefs()->GetDict(kGitHubPref).Clone();
  pref.EnsureDict("collapsed")->Set(space, !Collapsed(space));
  profile_->GetPrefs()->SetDict(kGitHubPref, std::move(pref));
  Changed();
}
bool GitHubFolder::SectionCollapsed(std::string_view space,
                                    GitHubFilter section) const {
  const auto* sections =
      profile_->GetPrefs()->GetDict(kGitHubPref).FindDict("collapsed_sections");
  if (const auto* state = sections ? sections->FindDict(space) : nullptr) {
    if (auto collapsed = state->FindBool(SectionKey(section)))
      return *collapsed;
  }
  return section == GitHubFilter::kReview;
}
void GitHubFolder::ToggleSection(std::string_view space, GitHubFilter section) {
  auto pref = profile_->GetPrefs()->GetDict(kGitHubPref).Clone();
  pref.EnsureDict("collapsed_sections")
      ->EnsureDict(space)
      ->Set(SectionKey(section), !SectionCollapsed(space, section));
  profile_->GetPrefs()->SetDict(kGitHubPref, std::move(pref));
  Changed();
}
int GitHubFolder::ActivityWeeks() const {
  if (requested_weeks_)
    return *requested_weeks_;
  const int weeks = profile_->GetPrefs()
                        ->GetDict(kGitHubPref)
                        .FindInt("activity_weeks")
                        .value_or(0);
  return std::ranges::contains(kActivityWeeks, weeks) ? weeks : 0;
}

void GitHubFolder::SetActivityWeeks(int weeks) {
  if (loading_ || !AnyEnabled() ||
      !std::ranges::contains(kActivityWeeks, weeks) || weeks == ActivityWeeks())
    return;
  // The search page omits updated_at. Request an activity-bounded search
  // and commit the choice with the new snapshot only if it succeeds.
  requested_weeks_ = weeks;
  next_refresh_ = {};
  Refresh();
}

GitHubSort GitHubFolder::SortFor(std::string_view space) const {
  const auto* sorts =
      profile_->GetPrefs()->GetDict(kGitHubPref).FindDict("sort");
  const auto* key = sorts ? sorts->FindString(space) : nullptr;
  if (key && *key == "newest")
    return GitHubSort::kNewest;
  if (key && *key == "longest_review")
    return GitHubSort::kLongestReview;
  return GitHubSort::kUpdated;
}

void GitHubFolder::SetSort(std::string_view space, GitHubSort sort) {
  if (sort == SortFor(space))
    return;
  auto pref = profile_->GetPrefs()->GetDict(kGitHubPref).Clone();
  pref.EnsureDict("sort")->Set(space, sort == GitHubSort::kNewest ? "newest"
                                      : sort == GitHubSort::kLongestReview
                                          ? "longest_review"
                                          : "updated");
  profile_->GetPrefs()->SetDict(kGitHubPref, std::move(pref));
  Changed();
}

std::vector<const GitHubPullRequest*> GitHubFolder::SortedSection(
    GitHubFilter section,
    GitHubSort sort) const {
  std::vector<const GitHubPullRequest*> rows;
  for (const auto& item : items_) {
    if (item.Section() == section)
      rows.push_back(&item);
  }
  if (sort == GitHubSort::kNewest) {
    std::stable_sort(
        rows.begin(), rows.end(),
        [](const auto* a, const auto* b) { return a->created > b->created; });
  } else if (sort == GitHubSort::kLongestReview &&
             section == GitHubFilter::kReview) {
    std::stable_sort(rows.begin(), rows.end(),
                     [](const auto* a, const auto* b) {
                       const auto known = [](base::Time t) {
                         return t.is_null() ? base::Time::Max() : t;
                       };
                       if (a->review_seen != b->review_seen)
                         return known(a->review_seen) < known(b->review_seen);
                       return known(a->created) < known(b->created);
                     });
  }
  return rows;
}

bool GitHubFolder::GroupByRepository(std::string_view space) const {
  const auto* spaces = profile_->GetPrefs()
                           ->GetDict(kGitHubPref)
                           .FindDict("group_by_repository");
  return spaces && spaces->FindBool(space).value_or(false);
}
void GitHubFolder::ToggleGrouping(std::string_view space) {
  auto pref = profile_->GetPrefs()->GetDict(kGitHubPref).Clone();
  pref.EnsureDict("group_by_repository")->Set(space, !GroupByRepository(space));
  profile_->GetPrefs()->SetDict(kGitHubPref, std::move(pref));
  Changed();
}
bool GitHubFolder::RepositoryCollapsed(const std::string& space,
                                       GitHubFilter section,
                                       const std::string& repository) const {
  return GroupByRepository(space) &&
         !expanded_.contains({space, section, base::ToLowerASCII(repository)});
}
void GitHubFolder::ToggleRepository(const std::string& space,
                                    GitHubFilter section,
                                    const std::string& repository) {
  auto [it, inserted] =
      expanded_.emplace(space, section, base::ToLowerASCII(repository));
  if (!inserted)
    expanded_.erase(it);
  Changed();
}
bool GitHubFolder::IncludeAssignments(std::string_view space) const {
  const auto* spaces = profile_->GetPrefs()
                           ->GetDict(kGitHubPref)
                           .FindDict("include_assignments");
  return spaces && spaces->FindBool(space).value_or(false);
}
void GitHubFolder::ToggleAssignments(std::string_view space) {
  auto pref = profile_->GetPrefs()->GetDict(kGitHubPref).Clone();
  pref.EnsureDict("include_assignments")
      ->Set(space, !IncludeAssignments(space));
  profile_->GetPrefs()->SetDict(kGitHubPref, std::move(pref));
  Changed();
}
void GitHubFolder::WatchOpenedPR(const std::string& url,
                                 const std::string& space,
                                 base::WeakPtr<content::WebContents> tab,
                                 base::OnceClosure confirmed) {
  if (!tab || tab->GetBrowserContext() != profile_ || !Enabled(space) ||
      !connected_ || login_.empty() ||
      std::ranges::find(items_, url, &GitHubPullRequest::url) == items_.end())
    return;
  watches_.push_back({url, space, std::move(tab), std::move(confirmed)});
}

void GitHubFolder::ScheduleRefresh(bool retry) {
  // One early retry per failure streak. Persistent outages use the normal
  // cadence, with a single timer even when the user also refreshes manually.
  const bool early = retry && !quick_retry_used_;
  quick_retry_used_ = retry;
  if (AnyEnabled())
    timer_.Start(FROM_HERE, base::Minutes(early ? 1 : 5), this,
                 &GitHubFolder::Refresh);
}

void GitHubFolder::Refresh() {
  if (loading_ || !AnyEnabled())
    return;
  if (base::TimeTicks::Now() < next_refresh_) {
    return;
  }
  timer_.Stop();
  if (checking_missing_)
    StopPage();
  next_refresh_ = base::TimeTicks::Now() + base::Seconds(30);
  pending_.clear();
  refresh_login_.clear();
  pending_org_sign_in_ = false;
  activity_query_.clear();
  if (int weeks = ActivityWeeks()) {
    // One UTC cutoff for the entire refresh, including pagination.
    const auto cutoff = base::Time::Now() - base::Days(7 * weeks);
    auto iso = base::TimeFormatAsIso8601(cutoff).substr(0, 19);
    base::ReplaceSubstringsAfterOffset(&iso, 0, ":", "%3A");
    activity_query_ = "+updated%3A%3E%3D" + iso + "Z";
  }
  limited_ = false;
  loading_ = true;
  errored_ = false;
  message_ = "Checking GitHub in this space…";
  Changed();
  Fetch(0);
}
void GitHubFolder::Fetch(int stage, int page_number) {
  stage_ = stage;
  page_number_ = page_number;
  if (page_number == 1) {
    filter_start_count_ = pending_.size();
    reported_count_ = 0;
  }
  attempts_ = 0;
  reading_ = false;
  std::string url =
      std::string("https://github.com/search?q=is%3Apr+is%3Aopen+") +
      kFilters.at(stage).query + activity_query_ +
      (checking_approvals_ ? "+review%3Aapproved" : "") +
      "+sort%3Aupdated-desc&type=pullrequests";
  if (page_number > 1)
    url += "&p=" + base::NumberToString(page_number);
  expected_url_ = GURL(url);
  LoadPage();
}
void GitHubFolder::LoadPage() {
  if (!page_) {
    content::WebContents::CreateParams params(profile_);
    params.initially_hidden = true;
    page_ = content::WebContents::Create(params);
    page_->SetDelegate(this);
    page_->SetAudioMuted(true);
    content::WebContentsObserver::Observe(page_.get());
  }
  timeout_.Start(
      FROM_HERE, base::Seconds(30),
      base::BindOnce(&GitHubFolder::Fail, weak_factory_.GetWeakPtr(),
                     "GitHub took too long. Last successful results are kept.",
                     false, false));
  page_->GetController().LoadURL(expected_url_, content::Referrer(),
                                 ui::PAGE_TRANSITION_AUTO_TOPLEVEL, "");
}
void GitHubFolder::DidFinishNavigation(content::NavigationHandle* navigation) {
  if ((!loading_ && !checking_missing_) || !navigation->IsInPrimaryMainFrame() ||
      !navigation->HasCommitted())
    return;
  const auto& url = navigation->GetURL();
  if (url.SchemeIs("https") && url.host() == "github.com" &&
      (url.path() == "/login" || url.path() == "/session")) {
    Fail("Sign into GitHub in this space, then refresh.", true, true);
  } else if (navigation->IsErrorPage() || url != expected_url_) {
    Fail("GitHub page could not be loaded. Open GitHub to check your sign-in.");
  } else if (auto* headers = navigation->GetResponseHeaders();
             headers && headers->response_code() != 200) {
    Fail("GitHub could not return the page. Last successful results are kept.");
  }
}
void GitHubFolder::DidStopLoading() {
  if ((loading_ || checking_missing_) && page_ &&
      page_->GetLastCommittedURL() == expected_url_)
    ReadPage();
}
void GitHubFolder::ReadPage() {
  if ((!loading_ && !checking_missing_) || !page_ || reading_ ||
      page_->GetLastCommittedURL() != expected_url_)
    return;
  auto* frame = page_->GetPrimaryMainFrame();
  if (!frame || !frame->GetLastCommittedOrigin().IsSameOriginWith(
                    url::Origin::Create(expected_url_))) {
    Fail("GitHub page changed before it could be read.");
    return;
  }
  reading_ = true;
  if (checking_missing_) {
    // Never infer closure from search membership, text in comments, or a
    // sign-in redirect. Only the PR header in this exact document counts.
    frame->ExecuteJavaScriptInIsolatedWorld(
        uR"JS((() => {
          const account = document.querySelector('meta[name="user-login"]')?.content;
          const badge = document.querySelector(
            '[data-component="PageHeader.Description"] [data-component="StateLabel"][data-status]');
          const legacy = document.querySelector(
            '#partial-discussion-header .State, .gh-header .State');
          const closed = badge ? ['pullClosed', 'pullMerged'].includes(badge.dataset.status) :
            /^(Closed|Merged)$/i.test(legacy?.textContent.trim() || '');
          return {account, closed, url: location.href};
        })())JS",
        base::BindOnce(&GitHubFolder::CheckedMissing, weak_factory_.GetWeakPtr()),
        ISOLATED_WORLD_ID_CHROME_INTERNAL);
    return;
  }
  ++attempts_;
  frame->ExecuteJavaScriptInIsolatedWorld(
      kReadSearch,
      base::BindOnce(&GitHubFolder::Received, weak_factory_.GetWeakPtr(), stage_,
                     page_number_),
      ISOLATED_WORLD_ID_CHROME_INTERNAL);
}
void GitHubFolder::Received(int stage, int page_number, base::Value value) {
  if (!loading_ || stage != stage_ || page_number != page_number_ || !page_ ||
      page_->GetLastCommittedURL() != expected_url_)
    return;
  reading_ = false;
  const auto* data = value.GetIfDict();
  const auto* url = data ? data->FindString("page_url") : nullptr;
  const auto* account = data ? data->FindString("account") : nullptr;
  if (!data || !url || GURL(*url) != expected_url_) {
    Fail("GitHub page changed before it could be read.");
    return;
  }
  if (data->FindBool("signed_out").value_or(false)) {
    Fail("Sign into GitHub in this space, then refresh.", true, true);
    return;
  }
  if (!account || !ValidLogin(*account)) {
    Fail("Could not identify the GitHub session. Open GitHub to check it.");
    return;
  }
  needs_sign_in_ = false;
  if (!refresh_login_.empty() && refresh_login_ != *account) {
    Fail("GitHub account changed during refresh. Refresh again to continue.",
         true);
    return;
  }
  if (refresh_login_.empty()) {
    refresh_login_ = *account;
    if (login_ != *account) {
      provisional_missing_.clear();
      org_sign_in_ = false;
      quick_retry_used_ = false;
      watches_.clear();
      expanded_.clear();
      login_ = *account;
      items_.clear();
      SaveSnapshot();
    }
  }
  if (!data->FindBool("ready").value_or(false)) {
    if (attempts_ < 4) {
      retry_.Start(FROM_HERE, base::Seconds(1), this, &GitHubFolder::ReadPage);
    } else {
      Fail(
          "GitHub's page layout was not recognized. Last successful results "
          "are kept.");
    }
    return;
  }
  pending_org_sign_in_ |= data->FindBool("org_sign_in").value_or(false);
  auto json = base::WriteJson(value);
  bool has_next_page = false;
  if (checking_approvals_) {
    std::vector<GitHubPullRequest> approved;
    if (!json || !ParseGitHubSearch(*json, kFilters.at(stage).kind, &approved,
                                    &has_next_page)) {
      FinishRefresh();
      return;
    }
    for (const auto& match : approved) {
      auto it = std::ranges::find(pending_, match.url, &GitHubPullRequest::url);
      if (it != pending_.end() && it->status == GitHubStatus::kReady &&
          match.status == GitHubStatus::kReady)
        it->status = GitHubStatus::kApproved;
    }
    if (has_next_page && page_number < kMaxPagesPerFilter) {
      Fetch(stage, page_number + 1);
    } else {
      CheckApprovals(stage + 1);
    }
    return;
  }
  if (!json || !ParseGitHubSearch(*json, kFilters.at(stage).kind, &pending_,
                                  &has_next_page)) {
    Fail("GitHub results were incomplete. Last successful results are kept.");
    return;
  }
  const size_t filter_count = pending_.size() - filter_start_count_;
  // Missing pagination controls or overlapping pages must not make a
  // truncated search look complete. Counts apply to one role at a time.
  if (auto count = data->FindInt("reported_count"))
    reported_count_ = std::max(reported_count_, *count);
  if (!has_next_page && reported_count_ > 0) {
    std::set<std::string_view> unique;
    for (size_t i = filter_start_count_; i < pending_.size(); ++i)
      unique.insert(pending_[i].url);
    if (static_cast<size_t>(reported_count_) > unique.size()) {
      Fail("GitHub returned fewer PRs than reported. Last results are kept.");
      return;
    }
  }
  if (filter_count > kMaxResultsPerFilter) {
    pending_.resize(filter_start_count_ + kMaxResultsPerFilter);
    limited_ = true;
  }
  if (has_next_page && page_number < kMaxPagesPerFilter &&
      filter_count < kMaxResultsPerFilter) {
    Fetch(stage, page_number + 1);
    return;
  }
  if (has_next_page)
    limited_ = true;
  if (stage + 1 < static_cast<int>(std::size(kFilters))) {
    Fetch(stage + 1);
    return;
  }
  MergeGitHubPullRequests(&pending_);
  const auto now = base::Time::Now();
  for (auto& item : pending_) {
    if (item.Section() != GitHubFilter::kReview)
      continue;
    auto old = std::ranges::find(items_, item.url, &GitHubPullRequest::url);
    item.review_seen = old != items_.end() && !old->review_seen.is_null()
                           ? old->review_seen
                           : now;
  }
  // Optional decoration must never cost another full search timeout per page.
  approval_deadline_.Start(FROM_HERE, base::Seconds(12), this,
                           &GitHubFolder::FinishRefresh);
  CheckApprovals(0);
}

void GitHubFolder::CheckApprovals(int stage) {
  // A "ready" PR can already be approved. Check role-scoped searches, never
  // individual PR pages, and only decorate rows from the main snapshot.
  checking_approvals_ = true;
  for (; stage < static_cast<int>(kFilters.size()); ++stage) {
    if (std::ranges::any_of(pending_, [stage](const GitHubPullRequest& item) {
          return item.Section() == kFilters.at(stage).kind &&
                 item.status == GitHubStatus::kReady;
        })) {
      Fetch(stage);
      return;
    }
  }
  FinishRefresh();
}

void GitHubFolder::FinishRefresh() {
  // Approval lookups are optional. The decision below concerns the primary
  // search, even when an approval timeout brought us here.
  checking_approvals_ = false;
  org_sign_in_ = pending_org_sign_in_;
  // A new time window is expected to remove rows. Never confirm a drop with
  // an SSO-limited response or a search truncated by our pagination limit.
  auto loss = requested_weeks_ ? std::set<std::string>()
                               : SuspiciousLoss(items_, pending_);
  const bool restricted = org_sign_in_ || limited_;
  const bool defer =
      (!loss.empty() && (restricted || loss != provisional_missing_)) ||
      (org_sign_in_ && !items_.empty());
  if (defer) {
    auto listed = std::move(pending_);
    Fail(org_sign_in_ ? "Some results need organization sign-in."
                      : "GitHub may have omitted PRs. Keeping the previous "
                        "list and retrying.");
    if (!restricted) {
      provisional_missing_ = std::move(loss);
      CheckMissing(listed);
    }
    return;
  }
  provisional_missing_.clear();
  ScheduleRefresh(false);
  items_ = std::move(pending_);
  connected_ = true;
  errored_ = false;
  loading_ = false;
  message_ = org_sign_in_     ? "Some results need organization sign-in."
             : items_.empty() ? "No matching PRs found for this GitHub session."
             : limited_ ? "Updated · more results are available on GitHub."
                        : "Updated · GitHub search pages checked.";
  SaveSnapshot();
  StopPage();
  CheckMissing(items_);
  Changed();
}

void GitHubFolder::CheckMissing(const std::vector<GitHubPullRequest>& listed) {
  std::erase_if(watches_, [](const Watch& w) {
    if (!w.tab || w.confirmed.IsCancelled())
      return true;
    const auto& current = w.tab->GetLastCommittedURL();
    const GURL target(w.url);
    return !url::Origin::Create(current).IsSameOriginWith(target) ||
           (current.path() != target.path() &&
            !current.path().starts_with(std::string(target.path()) + "/"));
  });
  // Falling out of a time window or SSO session is never a closure signal.
  if (!limited_ && !org_sign_in_) {
    for (const auto& w : watches_) {
      if (missing_.size() == 5)
        break;
      if (std::ranges::find(listed, w.url, &GitHubPullRequest::url) ==
              listed.end() &&
          !std::ranges::contains(missing_, w.url))
        missing_.push_back(w.url);
    }
  }
  if (!missing_.empty())
    CheckNextMissing();
}
void GitHubFolder::CheckNextMissing() {
  if (missing_.empty()) {
    StopPage();
    return;
  }
  checking_missing_ = true;
  expected_url_ = GURL(missing_.back());
  missing_.pop_back();
  reading_ = false;
  LoadPage();
}
void GitHubFolder::CheckedMissing(base::Value value) {
  if (!checking_missing_ || !page_ ||
      page_->GetLastCommittedURL() != expected_url_)
    return;
  const auto* data = value.GetIfDict();
  const auto* account = data ? data->FindString("account") : nullptr;
  const auto* url = data ? data->FindString("url") : nullptr;
  if (account && *account == login_ && url && *url == expected_url_.spec()) {
    const bool closed = data->FindBool("closed").value_or(false);
    if (provisional_missing_.contains(*url)) {
      // A direct, same-account header is stronger evidence than a search
      // omission. Keep watching an open tab until the search recovers.
      if (!closed) {
        CheckNextMissing();
        return;
      }
      provisional_missing_.erase(*url);
      std::erase_if(items_, [&](const auto& item) { return item.url == *url; });
      SaveSnapshot();
      Changed();
    }
    // A still-open PR may have been reassigned. Release it to the user.
    std::erase_if(watches_, [&](Watch& w) {
      if (w.url != *url)
        return false;
      if (closed && w.tab && Enabled(w.space))
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, std::move(w.confirmed));
      return true;
    });
  }
  CheckNextMissing();
}
void GitHubFolder::SaveSnapshot() {
  base::ListValue cache;
  for (const auto& item : items_) {
    base::DictValue row;
    row.Set("url", item.url);
    row.Set("title", item.title);
    row.Set("number", item.number);
    row.Set("updated", item.updated);
    row.Set("created", base::TimeToValue(item.created));
    row.Set("review_seen", base::TimeToValue(item.review_seen));
    row.Set("status", static_cast<int>(item.status == GitHubStatus::kApproved
                                           ? GitHubStatus::kReady
                                           : item.status));
    row.Set("author", item.author);
    row.Set("assigned", item.assigned);
    row.Set("review", item.review);
    row.Set("authored", item.authored);
    cache.Append(std::move(row));
  }
  auto pref = profile_->GetPrefs()->GetDict(kGitHubPref).Clone();
  if (requested_weeks_ && !loading_ && !errored_) {
    pref.Set("activity_weeks", *requested_weeks_);
    requested_weeks_.reset();
  }
  pref.Set("login", login_);
  pref.Set("cache", std::move(cache));
  profile_->GetPrefs()->SetDict(kGitHubPref, std::move(pref));
}
void GitHubFolder::Fail(std::string message,
                        bool clear_account,
                        bool needs_sign_in) {
  if (checking_approvals_ && !clear_account) {
    FinishRefresh();
    return;
  }
  if (checking_missing_ && !clear_account) {
    // A failed status check cannot invalidate the completed search snapshot.
    StopPage();
    return;
  }
  provisional_missing_.clear();
  ScheduleRefresh(!clear_account && !org_sign_in_);
  loading_ = false;
  requested_weeks_.reset();
  pending_.clear();
  message_ = std::move(message);
  errored_ = true;
  // Do not present an old approval as current when refresh fails.
  for (auto& item : items_) {
    if (item.status == GitHubStatus::kApproved)
      item.status = GitHubStatus::kReady;
  }
  if (clear_account) {
    connected_ = false;
    needs_sign_in_ = needs_sign_in;
    org_sign_in_ = false;
    watches_.clear();
    expanded_.clear();
    login_.clear();
    items_.clear();
    SaveSnapshot();
  }
  StopPage();
  Changed();
}
void GitHubFolder::StopPage() {
  approval_deadline_.Stop();
  checking_approvals_ = false;
  checking_missing_ = false;
  missing_.clear();
  timeout_.Stop();
  retry_.Stop();
  weak_factory_.InvalidateWeakPtrs();
  content::WebContentsObserver::Observe(nullptr);
  if (page_) {
    page_->SetDelegate(nullptr);
    retired_pages_.push_back(std::move(page_));
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<GitHubFolder> self) {
                         if (self)
                           self->retired_pages_.clear();
                       },
                       weak_factory_.GetWeakPtr()));
  }
  reading_ = false;
}
void GitHubFolder::PrimaryMainFrameRenderProcessGone(base::TerminationStatus) {
  Fail("GitHub page stopped responding. Last successful results are kept.");
}
bool GitHubFolder::ShouldSuppressDialogs(content::WebContents*) {
  return true;
}
void GitHubFolder::CanDownload(const GURL&,
                               const std::string&,
                               base::OnceCallback<void(bool)> callback) {
  std::move(callback).Run(false);
}
base::CallbackListSubscription GitHubFolder::Observe(
    base::RepeatingClosure callback) {
  return changed_.Add(std::move(callback));
}
void GitHubFolder::Changed() {
  changed_.Notify();
}
}  // namespace personal
