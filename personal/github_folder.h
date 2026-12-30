// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_GITHUB_FOLDER_H_
#define PERSONAL_GITHUB_FOLDER_H_
#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>
#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/supports_user_data.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/browser/web_contents_observer.h"
#include "url/gurl.h"
class Profile;
namespace personal {
inline constexpr char kGitHubPref[] = "personal.github";
enum class GitHubFilter { kReview, kAssigned, kAuthored };
enum class GitHubSort { kUpdated, kNewest, kLongestReview };
enum class GitHubStatus { kUnknown, kDraft, kReady, kApproved };
struct GitHubPullRequest {
  std::string url, title, repository, updated;
  int number = 0;
  bool assigned = false, review = false;
  std::string author;
  bool authored = false;
  base::Time created;
  base::Time review_seen;
  GitHubStatus status = GitHubStatus::kUnknown;
  // Searches overlap. Each canonical PR belongs to just one sidebar section.
  GitHubFilter Section() const {
    if (authored)
      return GitHubFilter::kAuthored;
    return review ? GitHubFilter::kReview : GitHubFilter::kAssigned;
  }
  bool AssignedOnly() const { return assigned && !review && !authored; }
};
bool IsGitHubPullRequestURL(const GURL& url);
bool ParseGitHubSearch(std::string_view body,
                       GitHubFilter filter,
                       std::vector<GitHubPullRequest>* results,
                       bool* limited);
void MergeGitHubPullRequests(std::vector<GitHubPullRequest>* results);

// Reads fixed searches and checks missing, folder-opened PRs in this profile.
// Cookie values and credentials are never extracted, copied or separately
// saved.
class GitHubFolder final : public base::SupportsUserData::Data,
                           public content::WebContentsObserver,
                           public ProfileObserver,
                           private content::WebContentsDelegate {
 public:
  static GitHubFolder* ForProfile(Profile* profile);
  explicit GitHubFolder(Profile* profile);
  ~GitHubFolder() override;
  bool Enabled(std::string_view space) const;
  void SetEnabled(std::string_view space, bool enabled);
  bool Collapsed(std::string_view space) const;
  void ToggleCollapsed(std::string_view space);
  bool SectionCollapsed(std::string_view space, GitHubFilter section) const;
  void ToggleSection(std::string_view space, GitHubFilter section);
  // Shared by Spaces using this profile's single signed-in search snapshot.
  static constexpr std::array<int, 6> kActivityWeeks = {0, 1, 2, 4, 8, 12};
  int ActivityWeeks() const;
  void SetActivityWeeks(int weeks);
  bool needs_org_sign_in() const { return org_sign_in_; }
  GitHubSort SortFor(std::string_view space) const;
  void SetSort(std::string_view space, GitHubSort sort);
  std::vector<const GitHubPullRequest*> SortedSection(GitHubFilter section,
                                                      GitHubSort sort) const;
  bool GroupByRepository(std::string_view space) const;
  void ToggleGrouping(std::string_view space);
  bool RepositoryCollapsed(const std::string& space,
                           GitHubFilter section,
                           const std::string& repository) const;
  void ToggleRepository(const std::string& space,
                        GitHubFilter section,
                        const std::string& repository);
  bool IncludeAssignments(std::string_view space) const;
  void ToggleAssignments(std::string_view space);
  void Refresh();
  // Only accepts URLs from the current snapshot. The view owns the tab and
  // decides whether it is still safe to close when confirmation arrives.
  void WatchOpenedPR(const std::string& url,
                     const std::string& space,
                     base::WeakPtr<content::WebContents> tab,
                     base::OnceClosure confirmed);
  bool CheckingStatusForTesting() const { return checking_missing_; }
  base::OneShotTimer& RefreshTimerForTesting() { return timer_; }
  void AllowRefreshForTesting() { next_refresh_ = {}; }
  base::CallbackListSubscription Observe(base::RepeatingClosure callback);
  bool error() const { return errored_; }
  bool connected() const { return connected_; }
  bool needs_sign_in() const { return needs_sign_in_; }
  bool loading() const { return loading_; }
  const std::string& login() const { return login_; }
  const std::string& message() const { return message_; }
  const std::vector<GitHubPullRequest>& items() const { return items_; }

 private:
  struct Watch {
    std::string url, space;
    base::WeakPtr<content::WebContents> tab;
    base::OnceClosure confirmed;
  };
  void CheckNextMissing();
  void CheckedMissing(base::Value value);
  void LoadPage();
  void Fetch(int stage, int page_number = 1);
  void ReadPage();
  void CheckApprovals(int stage);
  void FinishRefresh();
  void ScheduleRefresh(bool retry);
  void CheckMissing(const std::vector<GitHubPullRequest>& listed);
  void Received(int stage, int page_number, base::Value value);
  void Fail(std::string message,
            bool clear_account = false,
            bool needs_sign_in = false);
  void StopPage();
  void Changed();
  bool AnyEnabled() const;
  void SaveSnapshot();
  void OnProfileWillBeDestroyed(Profile*) override;
  void DidStopLoading() override;
  void DidFinishNavigation(content::NavigationHandle* navigation) override;
  void PrimaryMainFrameRenderProcessGone(base::TerminationStatus) override;
  bool ShouldSuppressDialogs(content::WebContents*) override;
  void CanDownload(const GURL&,
                   const std::string&,
                   base::OnceCallback<void(bool)> callback) override;
  const raw_ptr<Profile> profile_;
  std::unique_ptr<content::WebContents> page_;
  std::vector<std::unique_ptr<content::WebContents>> retired_pages_;
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  GURL expected_url_;
  // Disclosures are transient. Never store private repository names in UI
  // prefs.
  std::set<std::tuple<std::string, GitHubFilter, std::string>> expanded_;
  std::vector<Watch> watches_;
  std::vector<std::string> missing_;
  bool checking_missing_ = false;
  bool checking_approvals_ = false;
  // Only consecutive, otherwise complete searches can confirm a mass removal.
  std::set<std::string> provisional_missing_;
  bool quick_retry_used_ = false;
  base::OneShotTimer timer_;
  base::OneShotTimer timeout_, retry_, approval_deadline_;
  base::RepeatingClosureList changed_;
  std::string login_, refresh_login_, message_;
  std::vector<GitHubPullRequest> items_, pending_;
  size_t filter_start_count_ = 0;
  int reported_count_ = 0;
  bool loading_ = false, limited_ = false, connected_ = false, reading_ = false;
  bool errored_ = false;
  bool needs_sign_in_ = false;
  bool org_sign_in_ = false, pending_org_sign_in_ = false;
  std::optional<int> requested_weeks_;
  std::string activity_query_;
  int stage_ = 0, page_number_ = 0, attempts_ = 0;
  base::TimeTicks next_refresh_;
  base::WeakPtrFactory<GitHubFolder> weak_factory_{this};
};
}  // namespace personal
#endif
