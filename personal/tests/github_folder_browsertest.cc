// Copyright 2026 Personal Chromium Authors.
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
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view_utils.h"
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
      [&] { return FindNamed(root, u"Show assigned only (1)") != nullptr; }));
  EXPECT_FALSE(FindNamed(root, u"Signed in as @fixture-user"));
  EXPECT_FALSE(FindNamed(root, u"Open GitHub"));
  auto* header = FindNamed(root, u"Pull Requests");
  ASSERT_TRUE(header);
  EXPECT_TRUE(header->GetViewAccessibility().GetCachedDescription().contains(
      u"@fixture-user"));
  EXPECT_TRUE(FindNamedPrefix(root, u"PR 7,"));
  EXPECT_FALSE(FindNamedPrefix(root, u"PR 8,"));
  views::test::ButtonTestApi(
      views::Button::AsButton(FindNamed(root, u"Show assigned only (1)")))
      .NotifyDefaultMouseClick();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return FindNamedPrefix(root, u"PR 8,") != nullptr; }));
  EXPECT_TRUE(folder->IncludeAssignments(id));
  EXPECT_FALSE(folder->IncludeAssignments("other"));
  EXPECT_EQ(2u, folder->items().size());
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
        } else {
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
    missing = true;
    folder->AllowRefreshForTesting();
    folder->Refresh();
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
