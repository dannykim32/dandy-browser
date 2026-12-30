// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/github_folder.h"

#include <atomic>

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/run_loop.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/testing_profile.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/url_loader_interceptor.h"
#include "personal/browser_import.h"
#include "personal/identity.h"
#include "personal/organization_prefs.h"
#include "personal/workspace.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/combobox/combobox.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/combobox_test_api.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
namespace personal {
namespace {
std::string Search(
    std::string url = "https://github.com/fixture/browser/pull/7",
    bool incomplete = false) {
  base::DictValue row;
  row.Set("html_url", url);
  row.Set("title", "Make tabs easier to find");
  row.Set("number", 7);
  row.Set("author", "fixture-author");
  row.Set("state", "open");
  row.Set("updated_at", "");
  row.Set("pull_request", base::DictValue());
  base::ListValue rows;
  rows.Append(std::move(row));
  base::DictValue response;
  response.Set("total_count", 1);
  response.Set("incomplete_results", incomplete);
  response.Set("items", std::move(rows));
  return *base::WriteJson(response);
}
std::string Page(std::string account = "fixture-user", bool empty = false) {
  if (account.empty())
    return "<main><a href='/login'>Sign in</a></main>";
  return "<script type='application/json' "
         "data-target='react-app.embeddedData'>{\"payload\":{"
         "\"blackbirdSearchRoute\":{\"type\":\"pullrequests\",\"results\":[{"
         "\"author_name\":\"fixture-author\",\"number\":7,\"repo\":{"
         "\"repository\":{\"owner_login\":\"fixture\",\"name\":\"browser\"}}}]}"
         "}}</script><meta name='user-login' content='" +
         account + "'><main><h1>Pull requests</h1>" +
         (empty ? std::string("<h2>No results matched your search</h2>")
                : std::string("<a href='/fixture/browser/pull/7'>Make tabs "
                              "easier to find</a>")) +
         "</main>";
}
std::string PagedPage(int number,
                      bool has_next_page,
                      std::string account = "fixture-user") {
  return "<meta name='user-login' content='" + account +
         "'><main><h1>Pull requests</h1><a href='/fixture/browser/pull/" +
         base::NumberToString(number) + "?context=fixture#discussion'>PR " +
         base::NumberToString(number) + "</a>" +
         (has_next_page ? "<a aria-label='Next Page' href='?p=2'>Next</a>"
                        : "") +
         "</main>";
}
views::View* FindNamed(views::View* root, std::u16string_view name) {
  if (!root->GetVisible())
    return nullptr;
  if (root->GetViewAccessibility().GetCachedName() == name)
    return root;
  for (auto child : root->children())
    if (auto* found = FindNamed(child, name))
      return found;
  return nullptr;
}
views::View* FindNamedPrefix(views::View* root, std::u16string_view prefix) {
  if (!root->GetVisible())
    return nullptr;
  if (root->GetViewAccessibility().GetCachedName().starts_with(prefix))
    return root;
  for (auto child : root->children())
    if (auto* found = FindNamedPrefix(child, prefix))
      return found;
  return nullptr;
}
bool IsSelected(views::View* view) {
  if (!view)
    return false;
  ui::AXNodeData data;
  view->GetViewAccessibility().GetAccessibleNodeData(&data);
  return data.GetBoolAttribute(ax::mojom::BoolAttribute::kSelected);
}
class GitHubFolderBrowserTest : public InProcessBrowserTest {
 public:
  GitHubFolderBrowserTest() { UseSoftwareCompositing(); }
};
IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       LiveImportRequiresReviewAndSourceMarker) {
  std::atomic<int> requests{0};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        if (params->url_request.url.host() != "github.com") {
          return false;
        }
        ++requests;
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n", Page(),
            params->client.get());
        return true;
      }));
  auto& controller = WorkspaceController::Get();
  for (bool opt_in : {false, true}) {
    migration::Plan plan;
    plan.name = opt_in ? "Connected" : "Offline";
    plan.spaces.push_back({"Engineering", "", OrganizationModel(), true});
    plan.spaces.push_back({"Other", "", OrganizationModel(), false});
    plan.enable_live_github = opt_in;
    base::test::TestFuture<std::string> result;
    migration::Commit(std::move(plan), result.GetCallback());
    ASSERT_FALSE(result.Get().empty());
    const auto other = controller.Spaces().back().id;
    controller.Select(result.Get());
    ASSERT_TRUE(base::test::RunUntil([&] {
      auto* active = controller.presented_browser();
      return active && SpaceIdentity::GetId(active) == result.Get();
    }));
    auto* profile = controller.presented_browser()->GetProfile();
    ASSERT_NE(profile, browser()->GetProfile());
    auto* folder = GitHubFolder::ForProfile(profile);
    ASSERT_TRUE(folder);
    EXPECT_EQ(opt_in, folder->Enabled(result.Get()));
    EXPECT_FALSE(folder->Enabled(other));
    ASSERT_TRUE(base::test::RunUntil([&] { return !folder->loading(); }));
    EXPECT_EQ(opt_in ? 1u : 0u, folder->items().size());
    EXPECT_EQ(opt_in, requests.load() > 0);
  }
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest, AssignedOnlyRowsAreOptional) {
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& url = params->url_request.url;
        if (url.host() != "github.com")
          return false;
        const bool assigned =
            url.query().find("assignee%3A") != std::string::npos;
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
            PagedPage(assigned ? 8 : 7, false), params->client.get());
        return true;
      }));
  auto* folder = GitHubFolder::ForProfile(browser()->GetProfile());
  ASSERT_TRUE(folder);
  const auto id = SpaceIdentity::GetId(browser());
  folder->SetEnabled(id, true);
  auto* root = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return FindNamed(root, u"Your PRs (1)") != nullptr; }));
  EXPECT_FALSE(FindNamed(root, u"Signed in as @fixture-user"));
  EXPECT_FALSE(FindNamed(root, u"Open GitHub"));
  auto* header = FindNamed(root, u"Pull Requests");
  ASSERT_TRUE(header);
  EXPECT_TRUE(header->GetViewAccessibility().GetCachedDescription().contains(
      u"@fixture-user"));
  EXPECT_TRUE(FindNamed(root, u"Your PRs (1)"));
  EXPECT_FALSE(FindNamedPrefix(root, u"Review requested ("));
  EXPECT_FALSE(FindNamedPrefix(root, u"Assigned to you ("));
  EXPECT_TRUE(FindNamedPrefix(root, u"PR 7,"));
  EXPECT_FALSE(FindNamedPrefix(root, u"PR 8,"));
  auto* settings = FindNamed(root, u"Pull request settings");
  ASSERT_TRUE(settings);
  views::test::ButtonTestApi(views::Button::AsButton(settings))
      .NotifyDefaultMouseClick();
  auto* option = FindNamed(root, u"Include assigned PRs (1)");
  ASSERT_TRUE(option);
  views::test::ButtonTestApi(views::Button::AsButton(option))
      .NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return FindNamedPrefix(root, u"PR 8,") != nullptr; }));
  EXPECT_TRUE(FindNamed(root, u"Assigned to you (1)"));
  EXPECT_TRUE(folder->IncludeAssignments(id));
  EXPECT_FALSE(folder->IncludeAssignments("other"));
  EXPECT_EQ(2u, folder->items().size());
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest, PRE_SectionChoicesPersist) {
  auto* folder = GitHubFolder::ForProfile(browser()->GetProfile());
  folder->ToggleSection("engineering", GitHubFilter::kAuthored);
  folder->ToggleSection("engineering", GitHubFilter::kReview);
  folder->SetSort("engineering", GitHubSort::kNewest);
  folder->ToggleGrouping("engineering");
  folder->ToggleAssignments("engineering");
  folder->ToggleSection("engineering", GitHubFilter::kAssigned);
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest, SectionChoicesPersist) {
  auto* folder = GitHubFolder::ForProfile(browser()->GetProfile());
  EXPECT_TRUE(folder->SectionCollapsed("engineering", GitHubFilter::kAuthored));
  EXPECT_FALSE(folder->SectionCollapsed("engineering", GitHubFilter::kReview));
  EXPECT_EQ(folder->SortFor("engineering"), GitHubSort::kNewest);
  EXPECT_EQ(folder->SortFor("other"), GitHubSort::kUpdated);
  EXPECT_TRUE(folder->GroupByRepository("engineering"));
  EXPECT_FALSE(folder->GroupByRepository("other"));
  EXPECT_TRUE(folder->IncludeAssignments("engineering"));
  EXPECT_TRUE(folder->SectionCollapsed("engineering", GitHubFilter::kAssigned));
  EXPECT_FALSE(folder->SectionCollapsed("other", GitHubFilter::kAuthored));
  EXPECT_TRUE(folder->SectionCollapsed("other", GitHubFilter::kReview));
  EXPECT_FALSE(folder->IncludeAssignments("other"));
  EXPECT_FALSE(folder->SectionCollapsed("other", GitHubFilter::kAssigned));
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest, SectionsKeepOpenTabsReachable) {
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& url = params->url_request.url;
        if (url.host() != "github.com")
          return false;
        std::string body = "<title>Review fixture</title>";
        if (url.path() == "/search") {
          if (url.query().find("review-requested") != std::string::npos) {
            body = "<meta name='user-login' content='fixture-user'><main>";
            for (int i = 1; i <= 25; ++i) {
              const auto number = base::NumberToString(i);
              const std::string repo =
                  i <= 20 ? "fixture/browser" : "other/browser";
              body += "<a href='/" + repo + "/pull/" + number + "'>Review " +
                      number + "</a>";
            }
            body += "</main>";
          } else {
            // One review is also assigned. It should appear only once.
            body = PagedPage(url.query().find("author%3A") != std::string::npos
                                 ? 50
                                 : 1,
                             false);
          }
        }
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n", body,
            params->client.get());
        return true;
      }));
  auto* folder = GitHubFolder::ForProfile(browser()->GetProfile());
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  const auto space = SpaceIdentity::GetId(browser());
  folder->SetEnabled(space, true);
  constexpr char16_t kReviews[] = u"Review requested (25)";
  constexpr char16_t kYours[] = u"Your PRs (1)";
  constexpr char16_t kRow[] = u"Review 1, fixture/browser #1";
  ASSERT_TRUE(base::test::RunUntil([&] {
    return FindNamed(view, kReviews) && FindNamed(view, kYours);
  }));
  EXPECT_EQ(26u, folder->items().size());
  EXPECT_TRUE(FindNamedPrefix(view, u"PR 50,"));
  EXPECT_FALSE(FindNamed(view, kRow));
  EXPECT_FALSE(FindNamed(view, u"Group by repository"));
  auto click = [&](std::u16string_view name) {
    auto* target = FindNamed(view, name);
    ASSERT_TRUE(target);
    auto* button = views::Button::AsButton(target);
    ASSERT_TRUE(button);
    views::test::ButtonTestApi(button).NotifyDefaultMouseClick();
  };
  click(kReviews);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return FindNamed(view, kRow) && FindNamedPrefix(view, u"Review 25,");
  }));
  EXPECT_FALSE(folder->SectionCollapsed(space, GitHubFilter::kReview));
  EXPECT_TRUE(folder->SectionCollapsed("other", GitHubFilter::kReview));
  click(kRow);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return IsSelected(FindNamed(view, kRow)); }));
  const int tabs = browser()->GetTabStripModel()->count();
  click(u"Pull request settings");
  click(u"Group by repository");
  constexpr char16_t kRepo[] = u"fixture/browser (20)";
  ASSERT_TRUE(base::test::RunUntil([&] {
    return FindNamed(view, kRepo) && FindNamed(view, u"other/browser (5)") &&
           FindNamed(view, u"fixture/browser (1)") && !FindNamed(view, kRow) &&
           IsSelected(FindNamedPrefix(view, u"Review fixture"));
  }));
  click(kRepo);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return IsSelected(FindNamed(view, kRow)); }));
  EXPECT_FALSE(FindNamedPrefix(view, u"PR 50,"));
  EXPECT_FALSE(FindNamedPrefix(view, u"Review 25,"));
  click(u"Group by repository");
  click(u"Pull request settings");
  ASSERT_TRUE(base::test::RunUntil([&] { return !FindNamed(view, kRepo); }));
  click(kReviews);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !FindNamed(view, kRow) &&
           IsSelected(FindNamedPrefix(view, u"Review fixture"));
  }));
  click(kYours);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !FindNamedPrefix(view, u"PR 50,"); }));
  EXPECT_FALSE(FindNamed(view, u"No open PRs here"));
  click(kReviews);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return IsSelected(FindNamed(view, kRow)) &&
           !FindNamedPrefix(view, u"Review fixture");
  }));
  EXPECT_FALSE(FindNamedPrefix(view, u"PR 50,"));
  EXPECT_EQ(tabs, browser()->GetTabStripModel()->count());
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       SuddenRepositoryLossIsProvisional) {
  std::atomic<bool> partial{false};
  std::atomic<bool> merged{false};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& url = params->url_request.url;
        if (url.host() != "github.com")
          return false;
        std::string page = PagedPage(7, false);
        if (url.path() == "/fixture/work/pull/1") {
          page = "<meta name=user-login content=fixture-user>"
                 "<div data-component='PageHeader.Description'>"
                 "<span data-component='StateLabel' data-status='";
          page += merged ? "pullMerged" : "pullOpen";
          page += "'></span></div>";
        } else if (!partial) {
          page.insert(page.find("</main>"),
                      "<a href='/fixture/work/pull/1'>One</a>"
                      "<a href='/fixture/work/pull/2'>Two</a>"
                      "<a href='/fixture/work/pull/3'>Three</a>");
        }
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\nCache-Control: no-store\n\n",
            page, params->client.get());
        return true;
      }));
  auto* profile = browser()->GetProfile();
  auto* folder = GitHubFolder::ForProfile(profile);
  auto* root = BrowserView::GetBrowserViewForBrowser(browser());
  const auto space = SpaceIdentity::GetId(browser());
  auto& timer = folder->RefreshTimerForTesting();
  const auto done = [&] {
    return !folder->loading() && !folder->CheckingStatusForTesting();
  };
  const auto cached = [&] {
    return profile->GetPrefs()->GetDict(kGitHubPref).FindList("cache")->size();
  };
  folder->SetEnabled(space, true);
  ASSERT_TRUE(base::test::RunUntil(done));
  ASSERT_EQ(4u, folder->items().size());
  auto* tab = browser()->GetTabStripModel()->GetActiveWebContents();
  const GURL target("https://github.com/fixture/work/pull/1");
  ASSERT_TRUE(content::NavigateToURL(tab, target));
  base::test::TestFuture<void> closed;
  folder->WatchOpenedPR(target.spec(), space, tab->GetWeakPtr(),
                        closed.GetCallback());
  partial = true;
  folder->AllowRefreshForTesting();
  folder->Refresh();
  ASSERT_TRUE(base::test::RunUntil(done));
  ASSERT_EQ(4u, folder->items().size());
  EXPECT_EQ(4u, cached());
  EXPECT_FALSE(closed.IsReady());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return FindNamed(root, u"PR list may be incomplete");
  }));
  EXPECT_EQ(base::Minutes(1), timer.GetCurrentDelay());
  partial = false;
  folder->AllowRefreshForTesting();
  timer.FireNow();
  ASSERT_TRUE(base::test::RunUntil(done));
  EXPECT_EQ(4u, cached());
  EXPECT_FALSE(folder->error());
  EXPECT_EQ(base::Minutes(5), timer.GetCurrentDelay());
  EXPECT_TRUE(base::test::RunUntil([&] {
    return !FindNamed(root, u"PR list may be incomplete");
  }));

  // A confirmed merge can be removed before the drop is corroborated.
  partial = true;
  merged = true;
  folder->AllowRefreshForTesting();
  timer.FireNow();
  ASSERT_TRUE(base::test::RunUntil(done));
  ASSERT_TRUE(closed.Wait());
  EXPECT_TRUE(folder->error());
  EXPECT_EQ(3u, cached());
  for (const auto& item : folder->items())
    EXPECT_NE(target.spec(), item.url);

  // Two clean scans can confirm a real batch removal.
  folder->AllowRefreshForTesting();
  timer.FireNow();
  ASSERT_TRUE(base::test::RunUntil(done));
  EXPECT_FALSE(folder->error());
  EXPECT_EQ(1u, cached());
  EXPECT_EQ(7, folder->items().front().number);
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       IncompleteSearchNeverConfirmsRemoval) {
  std::atomic<int> step{0};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        if (params->url_request.url.host() != "github.com")
          return false;
        std::string page = PagedPage(step == 0 ? 7 : 8, false);
        if (step == 1 || step == 2) {
          page += R"(<script type="application/json"
                    data-target="react-app.embeddedData">
                    {"payload":{"type":"pullrequests","results":[],)";
          page += step == 1 ? R"("incomplete_results":true)"
                            : R"("result_count":4)";
          page += "}}</script>";
        } else if (step == 3) {
          page.insert(page.find("</main>"), "<h2>Unable to load page.</h2>");
        } else if (step == 4) {
          page += "<a href='/orgs/fixture/sso'>Single sign-on to see results "
                  "in the fixture organization</a>";
        } else if (step == 5) {
          page = PagedPage(9, false, "another-user");
        }
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\nCache-Control: no-store\n\n",
            page, params->client.get());
        return true;
      }));
  GitHubFolder folder(browser()->GetProfile());
  folder.SetEnabled("fixture", true);
  auto& timer = folder.RefreshTimerForTesting();
  ASSERT_TRUE(base::test::RunUntil([&] { return !folder.loading(); }));
  for (int round : {1, 1, 2, 3, 4, 5}) {
    step = round;
    folder.AllowRefreshForTesting();
    timer.FireNow();
    ASSERT_TRUE(base::test::RunUntil([&] { return !folder.loading(); }));
    ASSERT_EQ(1u, folder.items().size());
    EXPECT_EQ(round < 5 ? 7 : 9, folder.items()[0].number);
    EXPECT_EQ(round < 5, folder.error());
    EXPECT_EQ(round == 4, folder.needs_org_sign_in());
    if (round == 2)
      EXPECT_EQ(base::Minutes(5), timer.GetCurrentDelay());
  }
  EXPECT_EQ("another-user", folder.login());
  folder.SetEnabled("fixture", false);
  EXPECT_FALSE(timer.IsRunning());
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest, CachedRowsStayCompactOnError) {
  std::atomic<bool> offline{false};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        if (params->url_request.url.host() != "github.com")
          return false;
        const bool fail = offline.load();
        content::URLLoaderInterceptor::WriteResponse(
            fail ? "HTTP/1.1 503 Unavailable\nContent-Type: text/html\n\n"
                 : "HTTP/1.1 200 OK\nContent-Type: text/html\nCache-Control: "
                   "no-store\n\n",
            fail ? "Unavailable" : Page(), params->client.get());
        return true;
      }));
  auto* folder = GitHubFolder::ForProfile(browser()->GetProfile());
  auto* root = BrowserView::GetBrowserViewForBrowser(browser());
  folder->SetEnabled(SpaceIdentity::GetId(browser()), true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !folder->loading() && FindNamedPrefix(root, u"Make tabs easier");
  }));
  offline = true;
  folder->AllowRefreshForTesting();
  folder->Refresh();
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* header = FindNamed(root, u"Pull Requests");
    return folder->error() && header &&
           header->GetViewAccessibility().GetCachedDescription().starts_with(
               u"Cached for @");
  }));
  EXPECT_TRUE(FindNamedPrefix(root, u"Make tabs easier"));
  EXPECT_TRUE(FindNamed(root, u"Refresh pull requests"));
  EXPECT_FALSE(FindNamedPrefix(root, u"Cached for @"));
  EXPECT_FALSE(FindNamed(root, base::UTF8ToUTF16(folder->message())));
  EXPECT_FALSE(FindNamed(root, u"Couldn’t refresh"));
  EXPECT_FALSE(FindNamed(root, u"Open GitHub"));
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       ActivityRankUsesWinningSection) {
  std::vector<GitHubPullRequest> rows;
  auto add = [&](int number, GitHubFilter role) {
    GitHubPullRequest item;
    item.url = "https://github.com/fixture/browser/pull/" +
               base::NumberToString(number);
    item.number = number;
    item.review = role == GitHubFilter::kReview;
    item.assigned = role == GitHubFilter::kAssigned;
    item.authored = role == GitHubFilter::kAuthored;
    rows.push_back(item);
  };
  add(1, GitHubFilter::kReview);
  add(2, GitHubFilter::kReview);
  add(3, GitHubFilter::kAssigned);
  add(2, GitHubFilter::kAssigned);
  add(4, GitHubFilter::kAuthored);
  add(3, GitHubFilter::kAuthored);
  add(1, GitHubFilter::kAuthored);
  MergeGitHubPullRequests(&rows);
  ASSERT_EQ(4u, rows.size());
  EXPECT_EQ(2, rows[0].number);
  EXPECT_TRUE(rows[0].assigned && rows[0].review);
  EXPECT_EQ(4, rows[1].number);
  EXPECT_EQ(3, rows[2].number);
  EXPECT_EQ(1, rows[3].number);
  EXPECT_TRUE(rows[3].review && rows[3].authored);
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       ActivityWindowAndOrganizationSignIn) {
  std::atomic<int> bounded{0};
  std::atomic<bool> fail{false};
  std::atomic<bool> partial{true};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& url = params->url_request.url;
        if (url.host() != "github.com")
          return false;
        const bool recent = url.query().contains("updated%3A%3E%3D");
        if (recent) {
          ++bounded;
          EXPECT_TRUE(url.query().contains("Z+sort%3Aupdated-desc"));
        }
        std::string page = PagedPage(7, false);
        if (!recent)
          page.insert(page.find("</main>"),
                      "<a href='/fixture/browser/pull/8'>PR 8</a>");
        if (partial)
          page +=
              "<a href='/orgs/fixture/sso'>Single sign-on to see results in "
              "the fixture organization</a>";
        content::URLLoaderInterceptor::WriteResponse(
            fail ? "HTTP/1.1 503 Unavailable\nContent-Type: text/html\n\n"
                 : "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
            page, params->client.get());
        return true;
      }));
  auto* folder = GitHubFolder::ForProfile(browser()->GetProfile());
  auto* root = BrowserView::GetBrowserViewForBrowser(browser());
  folder->SetEnabled(SpaceIdentity::GetId(browser()), true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !folder->loading() && FindNamed(root, u"Sign in for work PRs") &&
           FindNamed(root, u"Your PRs (2)");
  }));
  EXPECT_EQ(0, folder->ActivityWeeks());
  EXPECT_EQ(0, bounded.load());
  auto* settings = FindNamed(root, u"Pull request settings");
  ASSERT_TRUE(settings);
  views::test::ButtonTestApi(views::Button::AsButton(settings))
      .NotifyDefaultMouseClick();
  auto* range = views::AsViewClass<views::Combobox>(
      FindNamed(root, u"Filter by last update"));
  ASSERT_TRUE(range);
  partial = false;
  views::test::ComboboxTestApi(range).PerformActionAt(3);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !folder->loading() && !FindNamed(root, u"Sign in for work PRs") &&
           FindNamed(root, u"Your PRs (1)");
  }));
  EXPECT_EQ(4, folder->ActivityWeeks());
  EXPECT_EQ(3, bounded.load());
  {
    GitHubFolder restored(browser()->GetProfile());
    EXPECT_EQ(4, restored.ActivityWeeks());
    EXPECT_EQ(1u, restored.items().size());
  }
  EXPECT_EQ(4, browser()
                   ->GetProfile()
                   ->GetPrefs()
                   ->GetDict(kGitHubPref)
                   .FindInt("activity_weeks")
                   .value_or(-1));
  folder->SetActivityWeeks(999);
  EXPECT_EQ(4, folder->ActivityWeeks());
  fail = true;
  folder->SetActivityWeeks(2);
  ASSERT_TRUE(base::test::RunUntil([&] { return !folder->loading(); }));
  EXPECT_TRUE(folder->error());
  EXPECT_EQ(4, folder->ActivityWeeks());
  EXPECT_EQ(1u, folder->items().size());
  fail = false;
  folder->SetActivityWeeks(0);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !folder->loading() && FindNamed(root, u"Your PRs (2)"); }));
  EXPECT_EQ(0, folder->ActivityWeeks());
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest, SortAndApprovalMetadata) {
  std::atomic<bool> fail_approval{false};
  std::atomic<int> checks{0};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& url = params->url_request.url;
        if (url.host() != "github.com")
          return false;
        const bool approval = url.query().contains("review%3Aapproved");
        if (approval)
          ++checks;
        const bool fail = approval && fail_approval;
        std::string body = Page("fixture-user", true);
        if (url.query().contains("author%3A")) {
          body = R"HTML(<meta name=user-login content=fixture-user>
            <script type="application/json" data-target="react-app.embeddedData">
            {"payload":{"blackbirdSearchRoute":{"type":"pullrequests","results":[
              {"number":1,"repo":{"repository":{"owner_login":"f","name":"project"}},"created":"2025-01-01T09:00:00-07:00","reviewable_state":"ready"},
              {"number":2,"repo":{"repository":{"owner_login":"f","name":"project"}},"created":"2025-01-01T16:01:00Z","reviewable_state":"draft"},
              {"number":3,"repo":{"repository":{"owner_login":"f","name":"project"}},"created":"invalid","reviewable_state":"ready"}
            ]}}}</script><main><a href="/f/project/pull/1">First</a>)HTML";
          body += approval ? "<a href='/f/other/pull/3'>Other</a>"
                           : "<a href='/f/project/pull/3'>Third</a><a "
                             "href='/f/project/pull/2'>Second</a>";
          body += "</main>";
        }
        content::URLLoaderInterceptor::WriteResponse(
            fail ? "HTTP/1.1 503 Unavailable\nContent-Type: text/html\n\n"
                 : "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
            body, params->client.get());
        return true;
      }));
  auto* folder = GitHubFolder::ForProfile(browser()->GetProfile());
  auto* root = BrowserView::GetBrowserViewForBrowser(browser());
  const auto space = SpaceIdentity::GetId(browser());
  folder->SetEnabled(space, true);
  ASSERT_TRUE(base::test::RunUntil([&] { return !folder->loading(); }));
  EXPECT_EQ(1, checks.load());
  ASSERT_EQ(folder->items().size(), 3u);
  EXPECT_EQ(folder->items()[0].status, GitHubStatus::kApproved);
  EXPECT_EQ(folder->items()[1].status, GitHubStatus::kReady);
  EXPECT_TRUE(folder->items()[1].created.is_null());
  EXPECT_EQ(folder->items()[2].status, GitHubStatus::kDraft);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return FindNamed(root, u"First, f/project #1") != nullptr; }));
  auto* first = FindNamed(root, u"First, f/project #1");
  EXPECT_TRUE(first->GetTooltipText().contains(u"Approved · Opened"));
  ASSERT_TRUE(FindNamed(root, u"Second, f/project #2"));
  ASSERT_TRUE(FindNamed(root, u"Third, f/project #3"));
  EXPECT_TRUE(FindNamed(root, u"Second, f/project #2")
                  ->GetTooltipText()
                  .contains(u"Draft · Opened"));
  EXPECT_TRUE(FindNamed(root, u"Third, f/project #3")
                  ->GetTooltipText()
                  .contains(u"Ready for review"));
  auto* settings = FindNamed(root, u"Pull request settings");
  ASSERT_TRUE(settings);
  views::test::ButtonTestApi(views::Button::AsButton(settings))
      .NotifyDefaultMouseClick();
  auto* sort = views::AsViewClass<views::Combobox>(
      FindNamed(root, u"Sort pull requests"));
  ASSERT_TRUE(sort);
  views::test::ComboboxTestApi(sort).PerformActionAt(1);
  EXPECT_EQ(folder->SortFor(space), GitHubSort::kNewest);
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* a = FindNamed(root, u"First, f/project #1");
    auto* b = FindNamed(root, u"Second, f/project #2");
    if (!a || !b)
      return false;
    auto* list = a->parent()->parent();
    return list == b->parent()->parent() &&
           list->GetIndexOf(b->parent()) == 0 &&
           list->GetIndexOf(a->parent()) == 1;
  }));
  root->GetWidget()->LayoutRootViewIfNecessary();
  EXPECT_LT(FindNamed(root, u"Second, f/project #2")->GetBoundsInScreen().y(),
            FindNamed(root, u"First, f/project #1")->GetBoundsInScreen().y());
  auto sorted =
      folder->SortedSection(GitHubFilter::kAuthored, folder->SortFor(space));
  ASSERT_EQ(sorted.size(), 3u);
  EXPECT_EQ(sorted[0]->number, 2);
  EXPECT_EQ(sorted[1]->number, 1);
  EXPECT_EQ(sorted[2]->number, 3);
  EXPECT_EQ(folder->items()[0].number, 1);
  EXPECT_EQ(checks.load(), 1);
  fail_approval = true;
  folder->AllowRefreshForTesting();
  folder->Refresh();
  ASSERT_TRUE(base::test::RunUntil([&] { return !folder->loading(); }));
  EXPECT_EQ(checks.load(), 2);
  ASSERT_EQ(folder->items().size(), 3u);
  EXPECT_EQ(folder->items()[0].status, GitHubStatus::kReady);
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       ReviewWaitTracksContinuousRequests) {
  std::atomic<int> step{0};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& url = params->url_request.url;
        if (url.host() != "github.com")
          return false;
        std::string body = Page("fixture-user", true);
        if (url.query().contains("review-requested")) {
          body = "<meta name=user-login content=fixture-user><main>";
          if (step > 0)
            body += "<a href='/f/a/pull/2'>New</a>";
          if (step != 2)
            body += "<a href='/f/a/pull/1'>Old</a>";
          body += "</main>";
        }
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n", body,
            params->client.get());
        return true;
      }));
  GitHubFolder folder(browser()->GetProfile());
  folder.SetEnabled("fixture", true);
  ASSERT_TRUE(base::test::RunUntil([&] { return !folder.loading(); }));
  ASSERT_EQ(folder.items().size(), 1u);
  const auto seen = folder.items()[0].review_seen;
  ASSERT_FALSE(seen.is_null());
  for (int round = 1; round <= 3; ++round) {
    step = round;
    folder.AllowRefreshForTesting();
    folder.Refresh();
    ASSERT_TRUE(base::test::RunUntil([&] { return !folder.loading(); }));
    auto rows =
        folder.SortedSection(GitHubFilter::kReview, GitHubSort::kLongestReview);
    ASSERT_EQ(rows.size(), round == 2 ? 1u : 2u);
    EXPECT_EQ(rows.front()->number, round == 1 ? 1 : 2);
    EXPECT_EQ(folder.items().front().number, 2);
    if (round == 1)
      EXPECT_EQ(rows.front()->review_seen, seen);
    if (round == 3)
      EXPECT_GT(rows.back()->review_seen, seen);
  }
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest, ParseAndMergeTrustedTargets) {
  std::vector<GitHubPullRequest> results;
  bool limited = false;
  ASSERT_TRUE(
      ParseGitHubSearch(Search(), GitHubFilter::kAssigned, &results, &limited));
  ASSERT_TRUE(
      ParseGitHubSearch(Search(), GitHubFilter::kReview, &results, &limited));
  MergeGitHubPullRequests(&results);
  ASSERT_EQ(results.size(), 1u);
  EXPECT_TRUE(results[0].assigned && results[0].review);
  EXPECT_EQ(results[0].author, "fixture-author");
  for (const auto* url :
       {"http://github.com/fixture/browser/pull/7",
        "https://github.com.evil.invalid/fixture/browser/pull/7",
        "https://github.com@evil.invalid/fixture/browser/pull/7",
        "https://github.com/fixture/browser/issues/7",
        "https://github.com/fixture/browser/pull/8",
        "https://github.com/fixture/browser/pull/7?token=unexpected",
        "javascript:alert(1)"}) {
    EXPECT_FALSE(ParseGitHubSearch(Search(url), GitHubFilter::kAssigned,
                                   &results, &limited));
    EXPECT_EQ(results.size(), 1u);
  }
  EXPECT_FALSE(ParseGitHubSearch(
      Search("https://github.com/fixture/browser/pull/7", true),
      GitHubFilter::kAssigned, &results, &limited));
}
IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       SessionPagesProfileOwnershipAndHide) {
  std::atomic<int> requests{0};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        if (params->url_request.url.host() != "github.com")
          return false;
        ++requests;
        EXPECT_FALSE(params->url_request.headers.HasHeader("Authorization"));
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n", Page(),
            params->client.get());
        return true;
      }));
  auto* profile = browser()->GetProfile();
  GitHubFolder folder(profile);
  folder.SetEnabled("fixture", true);
  ASSERT_TRUE(base::test::RunUntil([&] { return !folder.loading(); }));
  ASSERT_EQ(folder.items().size(), 1u);
  EXPECT_EQ(folder.login(), "fixture-user");
  EXPECT_EQ(folder.items()[0].author, "fixture-author");
  EXPECT_TRUE(folder.items()[0].assigned && folder.items()[0].review);
  EXPECT_TRUE(folder.items()[0].authored);
  EXPECT_GE(requests.load(), 3);
  EXPECT_FALSE(profile->GetPrefs()->GetDict(kGitHubPref).contains("token"));
  auto separate = TestingProfile::Builder().Build();
  EXPECT_TRUE(separate->GetPrefs()->GetDict(kGitHubPref).empty());
  EXPECT_EQ(GitHubFolder::ForProfile(profile->GetPrimaryOTRProfile(true)),
            nullptr);
  EXPECT_FALSE(folder.IncludeAssignments("fixture"));
  folder.ToggleAssignments("fixture");
  EXPECT_TRUE(folder.IncludeAssignments("fixture"));
  EXPECT_FALSE(folder.IncludeAssignments("other"));
  GitHubPullRequest item;
  item.assigned = true;
  EXPECT_TRUE(item.AssignedOnly());
  item.authored = true;
  EXPECT_FALSE(item.AssignedOnly());
  item.authored = false;
  item.review = true;
  EXPECT_FALSE(item.AssignedOnly());
  folder.ToggleCollapsed("fixture");
  EXPECT_TRUE(folder.Collapsed("fixture"));
  EXPECT_FALSE(folder.Collapsed("other"));
  folder.SetEnabled("fixture", false);
  EXPECT_FALSE(folder.loading());
  EXPECT_FALSE(folder.Enabled("fixture"));
}
IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       PaginatesThreeFiltersAndMergesMatches) {
  std::atomic<int> requests{0};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& url = params->url_request.url;
        if (url.host() != "github.com")
          return false;
        ++requests;
        const bool review =
            url.query().find("review-requested") != std::string::npos;
        const bool second_page =
            url.query().find("&p=2") != std::string::npos;
        const bool authored =
            url.query().find("author%3A") != std::string::npos;
        const int number = (review     ? 7
                            : authored ? 9
                                       : 8) +
                           (second_page ? 1 : 0);
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
            PagedPage(number, !second_page), params->client.get());
        return true;
      }));
  GitHubFolder folder(browser()->GetProfile());
  folder.SetEnabled("fixture", true);
  ASSERT_TRUE(base::test::RunUntil([&] { return !folder.loading(); }));
  ASSERT_EQ(requests.load(), 6);
  ASSERT_EQ(folder.items().size(), 4u);
  EXPECT_EQ(folder.items()[0].number, 7);
  EXPECT_EQ(folder.items()[1].number, 8);
  EXPECT_TRUE(folder.items()[1].review && folder.items()[1].assigned);
  EXPECT_EQ(folder.items()[2].number, 9);
  EXPECT_TRUE(folder.items()[2].assigned && folder.items()[2].authored);
  EXPECT_EQ(folder.items()[3].number, 10);
  EXPECT_TRUE(folder.items()[3].authored);
  EXPECT_FALSE(folder.items()[3].assigned || folder.items()[3].review);
  EXPECT_EQ(folder.items()[3].url,
            "https://github.com/fixture/browser/pull/10");
  EXPECT_TRUE(folder.connected());
  EXPECT_EQ(folder.message().find("more results"), std::string::npos);
}
IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       LaterPageFailureKeepsPreviousSnapshot) {
  std::atomic<bool> fail_page_two{false};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& url = params->url_request.url;
        if (url.host() != "github.com")
          return false;
        const bool second_page =
            url.query().find("&p=2") != std::string::npos;
        const bool fail = fail_page_two.load() && second_page;
        content::URLLoaderInterceptor::WriteResponse(
            fail ? "HTTP/1.1 503 Unavailable\nContent-Type: text/html\n\n"
                 : "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
            fail ? "Unavailable"
                 : PagedPage(second_page ? 8 : 7, !second_page),
            params->client.get());
        return true;
      }));
  auto* profile = browser()->GetProfile();
  {
    GitHubFolder folder(profile);
    folder.SetEnabled("fixture", true);
    ASSERT_TRUE(base::test::RunUntil([&] { return !folder.loading(); }));
    ASSERT_EQ(folder.items().size(), 2u);
  }
  fail_page_two = true;
  GitHubFolder restored(profile);
  ASSERT_TRUE(base::test::RunUntil([&] { return restored.loading(); }));
  ASSERT_TRUE(base::test::RunUntil([&] { return !restored.loading(); }));
  ASSERT_EQ(restored.items().size(), 2u);
  EXPECT_EQ(restored.items()[0].number, 7);
  EXPECT_EQ(restored.items()[1].number, 8);
  EXPECT_NE(restored.message().find("kept"), std::string::npos);
}
IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       PartialFailureKeepsPreviousSnapshot) {
  std::atomic<bool> fail_second{false};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& url = params->url_request.url;
        if (url.host() != "github.com")
          return false;
        bool fail = fail_second.load() &&
                    url.query().find("assignee") != std::string::npos;
        content::URLLoaderInterceptor::WriteResponse(
            fail ? "HTTP/1.1 503 Unavailable\nContent-Type: text/html\n\n"
                 : "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
            fail ? "Unavailable" : Page("fixture-user", fail_second.load()),
            params->client.get());
        return true;
      }));
  auto* profile = browser()->GetProfile();
  {
    GitHubFolder folder(profile);
    folder.SetEnabled("fixture", true);
    ASSERT_TRUE(base::test::RunUntil([&] { return !folder.loading(); }));
    ASSERT_EQ(folder.items().size(), 1u);
  }
  fail_second = true;
  GitHubFolder restored(profile);
  ASSERT_TRUE(base::test::RunUntil([&] { return restored.loading(); }));
  ASSERT_TRUE(base::test::RunUntil([&] { return !restored.loading(); }));
  ASSERT_EQ(restored.items().size(), 1u);
  EXPECT_NE(restored.message().find("kept"), std::string::npos);
}
IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       SignedOutClearsCacheWithoutTokenPrompt) {
  std::atomic<bool> signed_out{false};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        if (params->url_request.url.host() != "github.com")
          return false;
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
            Page(signed_out.load() ? "" : "fixture-user"),
            params->client.get());
        return true;
      }));
  auto* profile = browser()->GetProfile();
  {
    GitHubFolder folder(profile);
    folder.SetEnabled("fixture", true);
    ASSERT_TRUE(base::test::RunUntil([&] { return !folder.loading(); }));
    ASSERT_EQ(folder.items().size(), 1u);
  }
  signed_out = true;
  GitHubFolder restored(profile);
  ASSERT_EQ(restored.items().size(), 1u);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return restored.message().find("Sign into GitHub") != std::string::npos;
  }));
  EXPECT_FALSE(restored.connected());
  EXPECT_TRUE(restored.needs_sign_in());
  EXPECT_TRUE(restored.items().empty());
  EXPECT_TRUE(
      profile->GetPrefs()->GetDict(kGitHubPref).FindList("cache")->empty());
  EXPECT_FALSE(profile->GetPrefs()->GetDict(kGitHubPref).contains("token"));
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       OnlyConfirmedFinishedBackgroundTabsClose) {
  std::atomic<bool> missing{false};
  std::atomic<int> checks{0};
  std::atomic<int> scenario{0};
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [&](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& url = params->url_request.url;
        if (url.host() != "github.com")
          return false;
        std::string body;
        if (url.path() == "/search") {
          body = Page("fixture-user", missing.load());
        } else if (url.path() == "/favicon.ico") {
          // The foreground tab can request its icon after the refresh starts.
          // Only PR navigations are status checks.
          content::URLLoaderInterceptor::WriteResponse(
              "HTTP/1.1 204 No Content\n\n", "", params->client.get());
          return true;
        } else {
          EXPECT_EQ(url.path(), "/fixture/browser/pull/7");
          if (missing)
            ++checks;
          body = "<meta name='user-login' content='fixture-user'>"
                 "<title>PR fixture</title><div data-component='PageHeader.Description'>"
                 "<span data-component='StateLabel' data-status='";
          body += scenario == 0 ? "pullOpen" : scenario == 1 ? "pullMerged"
                                                             : "pullClosed";
          body += "'></span></div><main>Closed</main>";
        }
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\nCache-Control: no-store\n\n",
            body, params->client.get());
        return true;
      }));
  auto* folder = GitHubFolder::ForProfile(browser()->GetProfile());
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* tabs = browser()->GetTabStripModel();
  const auto space = SpaceIdentity::GetId(browser());
  constexpr char16_t kRow[] = u"Make tabs easier to find, fixture/browser #7";
  for (int test = 0; test < 5; ++test) {
    scenario = test;
    missing = false;
    folder->AllowRefreshForTesting();
    folder->SetEnabled(space, true);
    ASSERT_TRUE(base::test::RunUntil([&] {
      return !folder->loading() && FindNamed(view, kRow);
    }));
    auto* row = views::AsViewClass<views::Button>(FindNamed(view, kRow));
    ASSERT_TRUE(row);
    views::test::ButtonTestApi(row).NotifyDefaultMouseClick();
    ASSERT_TRUE(base::test::RunUntil([&] {
      return tabs->count() == 2 && !tabs->GetActiveWebContents()->IsLoading() &&
             tabs->GetActiveWebContents()->GetLastCommittedURL() ==
                 GURL("https://github.com/fixture/browser/pull/7");
    }));
    auto* pr = tabs->GetActiveWebContents();
    if (test != 3)
      tabs->ActivateTabAt(0);
    if (test == 4)
      tabs->SetTabPinned(tabs->GetIndexOfWebContents(pr), true);
    // A PR that simply aged out must remain open. Confirmed merges and
    // closures should still be handled on subsequent filtered refreshes.
    missing = true;
    if (test == 0) {
      folder->SetActivityWeeks(2);
    } else {
      folder->AllowRefreshForTesting();
      folder->Refresh();
    }
    ASSERT_TRUE(base::test::RunUntil([&] {
      return !folder->loading() && !folder->CheckingStatusForTesting() &&
             !FindNamed(view, kRow);
    }));
    base::RunLoop().RunUntilIdle();
    EXPECT_EQ(test + 1, checks.load());
    if (test == 1 || test == 2) {
      EXPECT_EQ(1, tabs->count()) << test;
    } else {
      ASSERT_EQ(2, tabs->count()) << test;
      tabs->CloseWebContentsAt(tabs->GetIndexOfWebContents(pr),
                               TabCloseTypes::CLOSE_NONE);
    }
    ASSERT_EQ(tabs->count(), 1);
  }
}

IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       NativeFolderWithoutTokenAndOpen) {
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& url = params->url_request.url;
        if (url.host() != "github.com")
          return false;
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
            url.path() == "/search" ? Page() : "<title>PR fixture</title>",
            params->client.get());
        return true;
      }));
  auto* folder = GitHubFolder::ForProfile(browser()->GetProfile());
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  const auto space = SpaceIdentity::GetId(browser());
  folder->SetEnabled(space, true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !folder->loading() && folder->items().size() == 1; }));
  constexpr char16_t kRow[] = u"Make tabs easier to find, fixture/browser #7";
  ASSERT_TRUE(base::test::RunUntil([&] { return FindNamed(view, kRow); }));
  EXPECT_FALSE(FindNamed(view, u"GitHub access token"));
  folder->ToggleCollapsed(space);
  ASSERT_TRUE(base::test::RunUntil([&] { return !FindNamed(view, kRow); }));
  folder->ToggleCollapsed(space);
  ASSERT_TRUE(base::test::RunUntil([&] { return FindNamed(view, kRow); }));
  auto* row = views::AsViewClass<views::Button>(FindNamed(view, kRow));
  ASSERT_TRUE(row);
  views::test::ButtonTestApi(row).NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return browser()
               ->GetTabStripModel()
               ->GetActiveWebContents()
               ->GetLastCommittedURL() ==
           GURL("https://github.com/fixture/browser/pull/7");
  }));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !FindNamedPrefix(view, u"PR fixture") &&
           IsSelected(FindNamed(view, kRow));
  }));
  folder->ToggleCollapsed(space);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !FindNamed(view, kRow) &&
           IsSelected(FindNamedPrefix(view, u"PR fixture"));
  }));
  folder->ToggleCollapsed(space);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return IsSelected(FindNamed(view, kRow)) &&
           !FindNamedPrefix(view, u"PR fixture");
  }));
  const int count = browser()->GetTabStripModel()->count();
  ASSERT_TRUE(base::test::RunUntil([&] { return FindNamed(view, kRow); }));
  row = views::AsViewClass<views::Button>(FindNamed(view, kRow));
  views::test::ButtonTestApi(row).NotifyDefaultMouseClick();
  EXPECT_EQ(browser()->GetTabStripModel()->count(), count);
  folder->SetEnabled(space, false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !FindNamed(view, kRow) &&
           IsSelected(FindNamedPrefix(view, u"PR fixture"));
  }));
  folder->SetEnabled(space, true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return IsSelected(FindNamed(view, kRow)) &&
           !FindNamedPrefix(view, u"PR fixture");
  }));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return FindNamed(view, u"Close PR tab: Make tabs easier to find");
  }));
  auto* close = views::AsViewClass<views::Button>(
      FindNamed(view, u"Close PR tab: Make tabs easier to find"));
  ASSERT_TRUE(close);
  views::test::ButtonTestApi(close).NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return browser()->GetTabStripModel()->count() == count - 1; }));
  EXPECT_EQ(folder->items().size(), 1u);
  folder->SetEnabled(space, false);
}
IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       RefreshClickAcknowledgesCooldownWithoutStatusText) {
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [](content::URLLoaderInterceptor::RequestParams* params) {
        if (params->url_request.url.host() != "github.com")
          return false;
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n", Page(),
            params->client.get());
        return true;
      }));
  auto* folder = GitHubFolder::ForProfile(browser()->GetProfile());
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  folder->SetEnabled(SpaceIdentity::GetId(browser()), true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !folder->loading() && folder->items().size() == 1; }));
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(FindNamed(view, u"Updated · GitHub search pages checked."));
  auto* refresh = views::AsViewClass<views::Button>(
      FindNamedPrefix(view, u"Refresh pull requests"));
  ASSERT_TRUE(refresh);
  views::test::ButtonTestApi(refresh).NotifyDefaultMouseClick();
  ASSERT_EQ("Updated · GitHub search pages checked.", folder->message());
  base::RunLoop().RunUntilIdle();
  auto* acknowledgement = FindNamed(view, u"GitHub pull requests checked");
  ASSERT_TRUE(acknowledgement);
  EXPECT_LE(acknowledgement->width(), 16);
  EXPECT_LE(acknowledgement->height(), 16);
  EXPECT_FALSE(FindNamed(view, u"Checked GitHub recently. Try again shortly."));
}
IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       SignedOutFolderShowsKeyAndOpensLogin) {
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [](content::URLLoaderInterceptor::RequestParams* params) {
        if (params->url_request.url.host() != "github.com")
          return false;
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n", Page(""),
            params->client.get());
        return true;
      }));
  auto* folder = GitHubFolder::ForProfile(browser()->GetProfile());
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  folder->SetEnabled(SpaceIdentity::GetId(browser()), true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !folder->loading() && folder->needs_sign_in(); }));
  auto* key = views::AsViewClass<views::Button>(
      FindNamed(view, u"Sign in to GitHub for Pull Requests"));
  ASSERT_TRUE(key);
  EXPECT_FALSE(FindNamed(view, u"Sign into GitHub in this space, then refresh."));
  views::test::ButtonTestApi(key).NotifyDefaultMouseClick();
  EXPECT_TRUE(base::test::RunUntil([&] {
    return browser()->GetTabStripModel()->GetActiveWebContents()
               ->GetLastCommittedURL() == GURL("https://github.com/login");
  }));
}
IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest,
                       DuplicatePrTabKeepsOrdinarySelection) {
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [](content::URLLoaderInterceptor::RequestParams* params) {
        if (params->url_request.url.host() != "github.com")
          return false;
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
            params->url_request.url.path() == "/search"
                ? Page()
                : "<title>PR fixture</title>",
            params->client.get());
        return true;
      }));
  auto* folder = GitHubFolder::ForProfile(browser()->GetProfile());
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  const auto space = SpaceIdentity::GetId(browser());
  folder->SetEnabled(space, true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !folder->loading() && folder->items().size() == 1; }));
  constexpr char16_t kRow[] = u"Make tabs easier to find, fixture/browser #7";
  ASSERT_TRUE(base::test::RunUntil([&] { return FindNamed(view, kRow); }));
  auto* row = views::AsViewClass<views::Button>(FindNamed(view, kRow));
  ASSERT_TRUE(row);
  views::test::ButtonTestApi(row).NotifyDefaultMouseClick();
  const GURL url("https://github.com/fixture/browser/pull/7");
  ASSERT_TRUE(base::test::RunUntil([&] {
    return browser()->GetTabStripModel()->GetActiveWebContents()
               ->GetLastCommittedURL() == url &&
           IsSelected(FindNamed(view, kRow));
  }));
  const int count = browser()->GetTabStripModel()->count();
  auto& duplicate = chrome::NewTab(browser(), NewTabTypes::kNoUserAction);
  ASSERT_TRUE(content::NavigateToURL(&duplicate, url));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return browser()->GetTabStripModel()->count() == count + 1 &&
           IsSelected(FindNamedPrefix(view, u"PR fixture")) &&
           !IsSelected(FindNamed(view, kRow));
  }));
  chrome::CloseTab(browser());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return browser()->GetTabStripModel()->count() == count &&
           IsSelected(FindNamed(view, kRow)) &&
           !FindNamedPrefix(view, u"PR fixture");
  }));
  auto* tabs = browser()->GetTabStripModel();
  tabs->SetTabPinned(tabs->active_index(), true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return IsSelected(FindNamedPrefix(view, u"PR fixture")) &&
           !IsSelected(FindNamed(view, kRow));
  }));
  tabs->SetTabPinned(tabs->active_index(), false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return IsSelected(FindNamed(view, kRow)) &&
           !FindNamedPrefix(view, u"PR fixture");
  }));
  // A deliberate ordinary pin must remain visible independently of live PRs.
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR)));
  base::RunLoop().RunUntilIdle();
  OrganizationModel saved;
  ASSERT_TRUE(ReadOrganization(browser()->GetProfile()->GetPrefs(), space,
                               &saved, nullptr));
  auto* current = tabs->GetActiveWebContents();
  ASSERT_TRUE(saved.Find(TabIdentity::GetId(current)));
  ASSERT_TRUE(saved.Find(TabIdentity::GetId(current))->saved);
  EXPECT_TRUE(IsSelected(FindNamedPrefix(
      FindNamed(view, u"Pinned tabs and folders"), u"PR fixture")));
  EXPECT_FALSE(IsSelected(FindNamed(view, kRow)));
}
IN_PROC_BROWSER_TEST_F(GitHubFolderBrowserTest, AccountChangeCannotMixResults) {
  content::URLLoaderInterceptor interceptor(base::BindLambdaForTesting(
      [](content::URLLoaderInterceptor::RequestParams* params) {
        const auto& url = params->url_request.url;
        if (url.host() != "github.com")
          return false;
        content::URLLoaderInterceptor::WriteResponse(
            "HTTP/1.1 200 OK\nContent-Type: text/html\n\n",
            Page(url.query().find("assignee") != std::string::npos
                     ? "different-user"
                     : "fixture-user"),
            params->client.get());
        return true;
      }));
  GitHubFolder folder(browser()->GetProfile());
  folder.SetEnabled("fixture", true);
  ASSERT_TRUE(base::test::RunUntil([&] { return !folder.loading(); }));
  EXPECT_FALSE(folder.connected());
  EXPECT_TRUE(folder.items().empty());
  EXPECT_TRUE(folder.login().empty());
  EXPECT_NE(folder.message().find("account changed"), std::string::npos);
}

}  // namespace
}  // namespace personal
