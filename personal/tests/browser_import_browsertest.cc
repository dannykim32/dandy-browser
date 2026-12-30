// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/browser_import.h"
#include "third_party/skia/include/core/SkBitmap.h"

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/string_util.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/favicon/core/favicon_service.h"
#include "components/history/core/browser/history_service.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/core/session_command.h"
#include "components/sessions/core/session_service_commands.h"
#include "content/public/test/browser_test.h"
#include "personal/identity.h"
#include "personal/workspace.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "ui/gfx/image/image.h"

namespace personal::migration {
namespace {
constexpr char kArc[] = R"({
 "sidebar":{"containers":[{"global":{}},{
 "spaces":[
 "one",{"id":"one","title":"Studio","profile":{"custom":{"_0":{"directoryBasename":"Profile 1"}}},"containerIDs":["pinned","p","unpinned","t"]},
 "two",{"id":"two","title":"Library","profile":{"custom":{"_0":{"directoryBasename":"Profile 1"}}},"newContainerIDs":[{"unpinned":{}},"b",{"pinned":{}},"a"]},
 "other",{"id":"other","profile":{"default":true},"containerIDs":["pinned","other","unpinned","other2"]}],
 "topAppsContainerIDs":[{"default":true},"foreign",{"custom":{"_0":{"directoryBasename":"Profile 1"}}},"fav"],
 "items":[
 "fav",{"id":"fav","childrenIds":["tile"]},
 "tile",{"id":"tile","data":{"tab":{"savedURL":"https://tile.test/"}}},
 "p",{"id":"p","childrenIds":["folder"]},
 "folder",{"id":"folder","title":"Folder","data":{"list":{}},"childrenIds":["empty","pin"]},
 "empty",{"id":"empty","title":"Empty","data":{"list":{}},"childrenIds":[]},
 "pin",{"id":"pin","title":"Alias","data":{"tab":{"savedURL":"https://pin.test/","savedTitle":"Pinned"}}},
 "t",{"id":"t","childrenIds":["open","unsafe"]},
 "open",{"id":"open","data":{"tab":{"savedURL":"https://open.test/"}}},
 "unsafe",{"id":"unsafe","data":{"tab":{"savedURL":"javascript:void 0"}}},
 "a",{"id":"a","childrenIds":[]},
 "b",{"id":"b","childrenIds":[]}
 ]}]}})";
constexpr char kBookmarks[] =
    R"({"roots":{"bookmark_bar":{"type":"folder","name":"Bar","children":[
 {"type":"folder","name":"Reading","children":[{"type":"url","name":"Book","url":"https://book.test/"}]},
 {"type":"url","name":"Private","url":"https://name:pass@invalid.test/"}]}}})";
constexpr char kPrefs[] =
    R"({"homepage":"https://home.test/","homepage_is_newtabpage":false,
 "browser":{"show_home_button":true},"session":{"startup_urls":["https://start.test/"]},
 "personal":{"model_clients":{"unexpected":true}},"extensions":{"settings":{
 "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa":{"from_webstore":true,"location":1,"manifest":{"name":"Tool"}},
 "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb":{"from_webstore":false,"location":1}}}})";

void SeedIcons(const base::FilePath& dir, const std::string& page) {
  sql::Database db(sql::Database::Tag{"Test"});
  ASSERT_TRUE(db.Open(dir.Append("Favicons")));
  ASSERT_TRUE(db.Execute(
      "CREATE TABLE icon_mapping(page_url TEXT, icon_id INTEGER);"
      "CREATE TABLE favicons(id INTEGER, icon_type INTEGER);"
      "CREATE TABLE favicon_bitmaps(icon_id INTEGER, width INTEGER, height "
      "INTEGER, last_updated INTEGER, image_data BLOB);"
      "INSERT INTO favicons VALUES(1,1);"
      "INSERT INTO icon_mapping VALUES('https://not-imported.test/',1);"));
  sql::Statement map(
      db.GetUniqueStatement("INSERT INTO icon_mapping VALUES(?,1)"));
  map.BindString(0, page);
  ASSERT_TRUE(map.Run());
  SkBitmap bitmap;
  bitmap.allocN32Pixels(16, 16);
  bitmap.eraseColor(SK_ColorRED);
  auto png = gfx::Image::CreateFrom1xBitmap(bitmap).As1xPNGBytes();
  sql::Statement insert(
      db.GetUniqueStatement("INSERT INTO favicon_bitmaps VALUES(1,16,16,1,?)"));
  insert.BindBlob(0, base::span(*png));
  ASSERT_TRUE(insert.Run());
}

bool HasImportedIcon(Profile* profile) {
  auto* service = FaviconServiceFactory::GetForProfile(
      profile, ServiceAccessType::EXPLICIT_ACCESS);
  base::CancelableTaskTracker tracker;
  base::test::TestFuture<const favicon_base::FaviconRawBitmapResult&> result;
  service->GetRawFaviconForPageURL(GURL("https://first.test/"),
                                   {favicon_base::IconType::kFavicon}, 16,
                                   false, result.GetCallback(), &tracker);
  return result.Get().is_valid();
}

class BrowserImportTest : public InProcessBrowserTest {
 protected:
  base::ScopedTempDir tmp;
  Candidate Make(Source source) {
    base::ScopedAllowBlockingForTesting allow;
    EXPECT_TRUE(tmp.CreateUniqueTempDir());
    const auto root = tmp.GetPath();
    auto data = root;
    if (source == Source::kArc) {
      EXPECT_TRUE(base::WriteFile(root.Append("StorableSidebar.json"), kArc));
      data = root.Append("User Data");
    }
    auto dir = data.Append("Profile 1");
    EXPECT_TRUE(base::CreateDirectory(dir));
    EXPECT_TRUE(base::WriteFile(
        data.Append("Local State"),
        R"({"profile":{"info_cache":{"Profile 1":{"name":"Studio"}}}})"));
    EXPECT_TRUE(base::WriteFile(dir.Append("Preferences"), kPrefs));
    EXPECT_TRUE(base::WriteFile(dir.Append("Bookmarks"), kBookmarks));
    return Candidate{source, root, "Profile 1", "Studio", {}};
  }
};

IN_PROC_BROWSER_TEST_F(BrowserImportTest, ArcGitHubSnapshotIsNotALiveList) {
  base::ScopedAllowBlockingForTesting allow;
  auto candidate = Make(Source::kArc);
  std::string fixture = kArc;
  base::ReplaceSubstringsAfterOffset(
      &fixture, 0, R"("title":"Folder","data":{"list":{}})",
      R"("title":"Pull Requests","data":{"list":{"automaticLiveFolderData":{"dataSource":{"github":{}}}}})");
  base::ReplaceSubstringsAfterOffset(
      &fixture, 0, "https://pin.test/",
      "https://github.com/fixture/browser/pull/7");
  base::ReplaceSubstringsAfterOffset(&fixture, 0, R"("title":"Empty")",
                                     R"("title":"Pull Requests")");
  ASSERT_TRUE(
      base::WriteFile(candidate.root.Append("StorableSidebar.json"), fixture));
  auto plan = Prepare(candidate, false);
  ASSERT_TRUE(plan.error.empty()) << plan.error;
  ASSERT_EQ(2u, plan.spaces.size());
  EXPECT_TRUE(plan.spaces.front().had_github_folder);
  EXPECT_FALSE(plan.spaces.back().had_github_folder);
  EXPECT_FALSE(plan.enable_live_github);
  const auto& nodes = plan.spaces.front().model.snapshot();
  ASSERT_GE(nodes.size(), 4u);
  EXPECT_EQ("Saved PRs from Arc", nodes[1].title);
  EXPECT_TRUE(nodes[1].collapsed);
  EXPECT_EQ("Pull Requests", nodes[2].title);
  EXPECT_FALSE(nodes[2].collapsed);
  EXPECT_EQ(nodes[1].id, nodes[3].parent);
  EXPECT_EQ("https://github.com/fixture/browser/pull/7", nodes[3].saved_url);
}

IN_PROC_BROWSER_TEST_F(BrowserImportTest, LegacyPRConversionPreservesEveryPin) {
  base::ScopedAllowBlockingForTesting allow;
  auto candidate = Make(Source::kArc);
  std::string fixture = kArc;
  base::ReplaceSubstringsAfterOffset(&fixture, 0, R"("title":"Folder")",
                                     R"("title":"Pull Requests")");
  base::ReplaceSubstringsAfterOffset(&fixture, 0, R"(["empty","pin"])",
                                     R"(["pin"])");
  ASSERT_TRUE(
      base::WriteFile(candidate.root.Append("StorableSidebar.json"), fixture));
  auto plan = Prepare(candidate, false);
  ASSERT_TRUE(plan.error.empty()) << plan.error;
  ASSERT_FALSE(plan.spaces.empty());
  auto& model = plan.spaces.front().model;
  ASSERT_GE(model.snapshot().size(), 3u);
  const auto id = model.snapshot()[1].id;
  const auto pin = model.snapshot()[2].id;
  EXPECT_FALSE(CanOfferLivePRs(model, id));
  EXPECT_FALSE(ArchiveSavedPRs(model, id));
  ASSERT_TRUE(model.SetSavedPage(
      pin, "https://github.com/fixture/browser/pull/7", "Pinned", nullptr));
  EXPECT_TRUE(CanOfferLivePRs(model, id));
  auto expected = model.snapshot();
  expected[1].title = "Saved pull requests";
  expected[1].collapsed = true;
  ASSERT_TRUE(ArchiveSavedPRs(model, id));
  EXPECT_EQ(expected, model.snapshot());
  ASSERT_TRUE(model.SetSavedPage(
      pin, "https://github.com.evil.invalid/a/b/pull/7", "Pinned", nullptr));
  EXPECT_FALSE(CanOfferLivePRs(model, id));
}

IN_PROC_BROWSER_TEST_F(BrowserImportTest, ArcStructureAndProfileSeparation) {
  base::ScopedAllowBlockingForTesting allow;
  auto candidate = Make(Source::kArc);
  const auto dir = candidate.root.Append("User Data").Append("Profile 1");
  SeedIcons(dir, "https://pin.test/");
  auto unused = candidate.root.Append("User Data").Append("Profile 9");
  ASSERT_TRUE(base::CreateDirectory(unused));
  ASSERT_TRUE(base::WriteFile(unused.Append("Preferences"), "{}"));
  auto choices = Discover(Source::kArc, candidate.root);
  ASSERT_EQ(1u, choices.size());
  EXPECT_EQ("Studio, Library", choices.front().space_names);
  auto plan = Prepare(choices.front(), false);
  ASSERT_EQ(1u, plan.icons.size());
  EXPECT_EQ(GURL("https://pin.test/"), plan.icons[0].page);
  ASSERT_TRUE(base::WriteFile(dir.Append("Favicons-journal"), "busy"));
  EXPECT_TRUE(Prepare(candidate, false).icons.empty());
  ASSERT_TRUE(plan.error.empty()) << plan.error;
  ASSERT_EQ(2u, plan.spaces.size());
  EXPECT_FALSE(plan.spaces.front().had_github_folder);
  EXPECT_EQ("Studio", plan.spaces[0].name);
  EXPECT_EQ("Library", plan.spaces[1].name);
  const auto& first = plan.spaces[0].model.snapshot();
  ASSERT_EQ(10u, first.size());
  EXPECT_TRUE(first[0].favorite);
  EXPECT_EQ("Folder", first[1].title);
  EXPECT_EQ("Empty", first[2].title);
  EXPECT_EQ(first[1].id, first[2].parent);
  EXPECT_EQ("Alias", first[3].title);
  EXPECT_EQ("Pinned", first[3].saved_title);
  EXPECT_EQ(first[4].id, first[5].parent);
  EXPECT_EQ("https://open.test/", first[5].saved_url);
  ASSERT_EQ(1u, plan.spaces[1].model.snapshot().size());
  EXPECT_NE(first[0].id, plan.spaces[1].model.snapshot()[0].id);
  EXPECT_EQ(2u, plan.skipped);
  EXPECT_EQ(1u, plan.extension_count);
  std::string original;
  ASSERT_TRUE(base::ReadFileToString(
      tmp.GetPath().Append("StorableSidebar.json"), &original));
  EXPECT_EQ(original, kArc);
}

IN_PROC_BROWSER_TEST_F(BrowserImportTest, SeparateAccountBookmarks) {
  base::ScopedAllowBlockingForTesting allow;
  auto candidate = Make(Source::kChrome);
  auto dir = candidate.root.Append(candidate.directory);
  ASSERT_TRUE(base::WriteFile(dir.Append("AccountBookmarks"), kBookmarks));
  auto plan = Prepare(candidate, false);
  ASSERT_EQ(2u, plan.bookmarks.size());
  EXPECT_EQ("Account bookmarks", plan.bookmarks[1].title);
  EXPECT_EQ(2u, plan.bookmark_count);
  ASSERT_TRUE(
      base::WriteFile(dir.Append("EncryptedAccountBookmarks2"), "opaque"));
  EXPECT_EQ(2u, Prepare(candidate, false).bookmark_count);
  ASSERT_TRUE(base::DeleteFile(dir.Append("AccountBookmarks")));
  auto encrypted = Prepare(candidate, false);
  ASSERT_EQ(1u, encrypted.bookmarks.size());
  EXPECT_EQ(1u, encrypted.bookmark_count);
  EXPECT_EQ(plan.warnings.size() + 1, encrypted.warnings.size());
}

IN_PROC_BROWSER_TEST_F(BrowserImportTest, BrokenGraphCannotPublish) {
  auto candidate = Make(Source::kArc);
  auto before = WorkspaceController::Get().Spaces().size();
  Plan plan;
  {
    base::ScopedAllowBlockingForTesting allow;
    std::string cycle = kArc;
    base::ReplaceSubstringsAfterOffset(&cycle, 0, "\"empty\",\"pin\"",
                                       "\"folder\",\"pin\"");
    ASSERT_TRUE(
        base::WriteFile(tmp.GetPath().Append("StorableSidebar.json"), cycle));
    plan = Prepare(candidate, false);
    ASSERT_FALSE(plan.error.empty());
    candidate.directory = "../Profile 1";
    EXPECT_FALSE(Prepare(candidate, false).error.empty());
  }
  base::test::TestFuture<std::string> result;
  Commit(std::move(plan), result.GetCallback());
  EXPECT_TRUE(result.Get().empty());
  EXPECT_EQ(before, WorkspaceController::Get().Spaces().size());
}

IN_PROC_BROWSER_TEST_F(BrowserImportTest, PRE_ChromeSessionAndHistory) {
  base::ScopedAllowBlockingForTesting allow;
  auto candidate = Make(Source::kChrome);
  auto dir = tmp.GetPath().Append("Profile 1");
  SeedIcons(dir, "https://first.test/");
  ASSERT_TRUE(base::CreateDirectory(dir.Append("Sessions")));
  std::string bytes("SNSS\x03\0\0\0", 8);
  auto add = [&](std::unique_ptr<sessions::SessionCommand> cmd) {
    auto data = cmd->Serialize(nullptr);
    bytes.append(base::as_string_view(data));
  };
  auto window = SessionID::NewUnique();
  add(sessions::CreateSetWindowTypeCommand(
      window, sessions::SessionWindow::TYPE_NORMAL));
  auto group = tab_groups::TabGroupId::GenerateNew();
  for (int i = 0; i < 2; ++i) {
    auto tab = SessionID::NewUnique();
    add(sessions::CreateSetTabWindowCommand(window, tab));
    add(sessions::CreateSetTabIndexInWindowCommand(tab, i));
    sessions::SerializedNavigationEntry nav;
    nav.set_index(0);
    nav.set_virtual_url(
        GURL(i ? "https://second.test/" : "https://first.test/"));
    nav.set_title(u"Example");
    add(sessions::CreateUpdateTabNavigationCommand(tab, nav));
    add(sessions::CreateSetSelectedNavigationIndexCommand(tab, 0));
    add(sessions::CreatePinnedStateCommand(tab, i == 0));
    if (i == 1) {
      tab_groups::TabGroupVisualData meta(u"Research", 0u, true);
      add(sessions::CreateTabGroupCommand(tab, group));
      add(sessions::CreateTabGroupMetadataUpdateCommand(group, &meta));
    }
  }
  add(std::make_unique<sessions::SessionCommand>(255, 0));
  auto path = dir.Append("Sessions").Append("Session_100");
  ASSERT_TRUE(base::WriteFile(path, bytes));
  {
    sql::Database db(sql::Database::Tag{"Test"});
    ASSERT_TRUE(db.Open(dir.Append("History")));
    ASSERT_TRUE(db.Execute(
        "CREATE TABLE urls(url TEXT,title TEXT,visit_count INTEGER,typed_count "
        "INTEGER,last_visit_time INTEGER,hidden INTEGER)"));
    sql::Statement insert(db.GetUniqueStatement(
        "INSERT INTO urls VALUES('https://one.test/','One',5,2,?,0)"));
    insert.BindInt64(
        0, base::Time::Now().ToDeltaSinceWindowsEpoch().InMicroseconds());
    ASSERT_TRUE(insert.Run());
  }
  ASSERT_TRUE(base::CreateSymbolicLink(dir, tmp.GetPath().Append("Default")));
  auto choices = Discover(Source::kChrome, tmp.GetPath());
  ASSERT_EQ(1u, choices.size());
  EXPECT_EQ("Studio", choices.front().name);
  EXPECT_TRUE(Prepare(candidate, false).history.empty());
  auto plan = Prepare(candidate, true);
  ASSERT_EQ(1u, plan.icons.size());
  ASSERT_EQ(GURL("https://first.test/"), plan.icons[0].page);
  ASSERT_TRUE(plan.error.empty()) << plan.error;
  ASSERT_TRUE(plan.warnings.empty()) << plan.warnings.front();
  ASSERT_EQ(1u, plan.history.size());
  EXPECT_EQ(5, plan.history[0].visit_count());
  ASSERT_EQ(1u, plan.spaces.size());
  const auto& nodes = plan.spaces[0].model.snapshot();
  ASSERT_EQ(8u, nodes.size());
  EXPECT_EQ("https://first.test/", nodes[0].saved_url);
  EXPECT_TRUE(nodes[0].parent.empty());
  EXPECT_EQ("Open tabs", nodes[1].title);
  EXPECT_EQ(nodes[1].id, nodes[2].parent);
  EXPECT_EQ("Research", nodes[2].title);
  EXPECT_TRUE(nodes[2].collapsed);
  EXPECT_EQ(nodes[2].id, nodes[3].parent);
  EXPECT_EQ("https://second.test/", nodes[3].saved_url);
  EXPECT_EQ(1u, plan.bookmark_count);
  EXPECT_FALSE(plan.settings.contains("personal"));
  ASSERT_TRUE(base::WriteFile(dir.Append("History-journal"), "pending"));
  EXPECT_TRUE(Prepare(candidate, true).history.empty());
  ASSERT_TRUE(base::WriteFile(path, "SNSS\x05"));
  ASSERT_TRUE(base::WriteFile(
      dir.Append("Secure Preferences"),
      R"({"pinned_tabs":[{"url":"https://pin.test/"}],"homepage":"https://secure.test/","browser":{"show_home_button":false}})"));
  auto unsupported = Prepare(candidate, false);
  ASSERT_FALSE(unsupported.spaces.empty());
  ASSERT_FALSE(unsupported.spaces[0].model.snapshot().empty());
  EXPECT_EQ("https://pin.test/",
            unsupported.spaces[0].model.snapshot()[0].saved_url);
  EXPECT_EQ(false, unsupported.settings.FindBool("browser.show_home_button"));
  ASSERT_TRUE(unsupported.settings.FindString("homepage"));
  EXPECT_EQ("https://secure.test/",
            *unsupported.settings.FindString("homepage"));
  EXPECT_FALSE(unsupported.warnings.empty());
  EXPECT_EQ(1u, unsupported.bookmark_count);

  // The reviewed snapshot must still import after the source has changed.
  base::test::TestFuture<std::string> result;
  Commit(std::move(plan), result.GetCallback());
  ASSERT_FALSE(result.Get().empty());
  auto& controller = WorkspaceController::Get();
  controller.Select(result.Get());
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* active = controller.presented_browser();
    return active && SpaceIdentity::GetId(active) == result.Get();
  }));
  auto* dest = controller.presented_browser()->GetProfile();
  ASSERT_NE(dest, browser()->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return HasImportedIcon(dest); }));
  EXPECT_FALSE(HasImportedIcon(browser()->GetProfile()));
  OrganizationModel restored;
  ASSERT_TRUE(
      ReadOrganization(dest->GetPrefs(), result.Get(), &restored, nullptr));
  ASSERT_GE(restored.snapshot().size(), 8u);
  EXPECT_EQ("Research", restored.snapshot()[2].title);
  auto* service = HistoryServiceFactory::GetForProfile(
      dest, ServiceAccessType::EXPLICIT_ACCESS);
  ASSERT_TRUE(service);
  base::CancelableTaskTracker tracker;
  base::test::TestFuture<history::QueryURLResult> found;
  service->QueryURL(GURL("https://one.test/"), found.GetCallback(), &tracker);
  ASSERT_TRUE(found.Get().success);
  EXPECT_EQ(5, found.Get().row.visit_count());
}

IN_PROC_BROWSER_TEST_F(BrowserImportTest, ChromeSessionAndHistory) {
  auto& controller = WorkspaceController::Get();
  const auto spaces = controller.Spaces();
  ASSERT_GE(spaces.size(), 2u);
  const auto& imported = spaces.back();
  ASSERT_EQ("Chrome · Studio", imported.name);
  EXPECT_NE(spaces.front().profile_directory, imported.profile_directory);
  controller.Select(imported.id);
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* active = controller.presented_browser();
    return active && SpaceIdentity::GetId(active) == imported.id;
  }));
  auto* profile = controller.presented_browser()->GetProfile();
  ASSERT_EQ(imported.profile_directory,
            profile->GetPath().BaseName().AsUTF8Unsafe());
  EXPECT_TRUE(HasImportedIcon(profile));
  OrganizationModel restored;
  ASSERT_TRUE(
      ReadOrganization(profile->GetPrefs(), imported.id, &restored, nullptr));
  const auto& nodes = restored.snapshot();
  ASSERT_GE(nodes.size(), 8u);
  EXPECT_EQ("https://first.test/", nodes[0].saved_url);
  EXPECT_TRUE(nodes[0].saved);
  EXPECT_TRUE(nodes[0].parent.empty());
  EXPECT_EQ("Open tabs", nodes[1].title);
  EXPECT_EQ(nodes[1].id, nodes[2].parent);
  EXPECT_TRUE(nodes[2].collapsed);
  EXPECT_EQ("Research", nodes[2].title);
  EXPECT_EQ(nodes[2].id, nodes[3].parent);
  EXPECT_EQ("https://second.test/", nodes[3].saved_url);
  EXPECT_EQ("https://start.test/", nodes[5].saved_url);
  EXPECT_EQ("https://home.test/", profile->GetPrefs()->GetString("homepage"));
  auto* bookmarks = BookmarkModelFactory::GetForBrowserContext(profile);
  ASSERT_TRUE(base::test::RunUntil([&] { return bookmarks->loaded(); }));
  EXPECT_TRUE(bookmarks->IsBookmarked(GURL("https://book.test/")));
  auto* history = HistoryServiceFactory::GetForProfile(
      profile, ServiceAccessType::EXPLICIT_ACCESS);
  ASSERT_TRUE(history);
  base::CancelableTaskTracker tracker;
  base::test::TestFuture<history::QueryURLResult> found;
  history->QueryURL(GURL("https://one.test/"), found.GetCallback(), &tracker);
  ASSERT_TRUE(found.Get().success);
  EXPECT_EQ(5, found.Get().row.visit_count());
}

IN_PROC_BROWSER_TEST_F(BrowserImportTest, PRE_ImportedSpacesPersist) {
  auto candidate = Make(Source::kArc);
  Plan plan;
  {
    base::ScopedAllowBlockingForTesting allow;
    plan = Prepare(candidate, false);
  }
  auto& controller = WorkspaceController::Get();
  const auto before = controller.Spaces();
  base::test::TestFuture<std::string> result;
  Commit(std::move(plan), result.GetCallback());
  ASSERT_FALSE(result.Get().empty());
  auto spaces = controller.Spaces();
  ASSERT_EQ(before.size() + 2, spaces.size());
  EXPECT_EQ(result.Get(), spaces[before.size()].id);
  EXPECT_EQ(spaces.back().profile_directory,
            spaces[before.size()].profile_directory);
  EXPECT_NE(browser()->GetProfile()->GetPath().BaseName().AsUTF8Unsafe(),
            spaces.back().profile_directory);
  EXPECT_FALSE(browser()
                   ->GetProfile()
                   ->GetPrefs()
                   ->GetDict(kOrganizationPref)
                   .contains(result.Get()));
}

IN_PROC_BROWSER_TEST_F(BrowserImportTest, ImportedSpacesPersist) {
  auto& controller = WorkspaceController::Get();
  auto spaces = controller.Spaces();
  ASSERT_GE(spaces.size(), 3u);
  auto studio = spaces[spaces.size() - 2];
  ASSERT_EQ("Studio", studio.name);
  ASSERT_EQ("Library", spaces.back().name);
  controller.Select(studio.id);
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* active = controller.presented_browser();
    return active && SpaceIdentity::GetId(active) == studio.id;
  }));
  auto* profile = controller.presented_browser()->GetProfile();
  OrganizationModel restored;
  ASSERT_TRUE(
      ReadOrganization(profile->GetPrefs(), studio.id, &restored, nullptr));
  ASSERT_GE(restored.snapshot().size(), 10u);
  const auto& nodes = restored.snapshot();
  EXPECT_TRUE(nodes.front().favorite);
  EXPECT_EQ("https://tile.test/", nodes.front().saved_url);
  EXPECT_EQ("Folder", nodes[1].title);
  EXPECT_EQ("Empty", nodes[2].title);
  EXPECT_EQ(nodes[1].id, nodes[2].parent);
  EXPECT_EQ("Alias", nodes[3].title);
  EXPECT_EQ("https://pin.test/", nodes[3].saved_url);
  EXPECT_EQ(nodes[1].id, nodes[3].parent);
  EXPECT_EQ("Open tabs", nodes[4].title);
  EXPECT_EQ(nodes[4].id, nodes[5].parent);
  EXPECT_EQ("https://open.test/", nodes[5].saved_url);
  EXPECT_EQ(studio.profile_directory, spaces.back().profile_directory);
  OrganizationModel sibling;
  ASSERT_TRUE(ReadOrganization(profile->GetPrefs(), spaces.back().id, &sibling,
                               nullptr));
  ASSERT_FALSE(sibling.snapshot().empty());
  EXPECT_TRUE(sibling.snapshot().front().favorite);
  EXPECT_NE(nodes[0].id, sibling.snapshot()[0].id);
  EXPECT_EQ(nodes[0].saved_url, sibling.snapshot()[0].saved_url);
  EXPECT_TRUE(profile->GetPrefs()->GetBoolean("browser.show_home_button"));
  EXPECT_EQ("https://home.test/", profile->GetPrefs()->GetString("homepage"));
  auto* model = BookmarkModelFactory::GetForBrowserContext(profile);
  ASSERT_TRUE(base::test::RunUntil([&] { return model->loaded(); }));
  const auto& bar = model->bookmark_bar_node()->children();
  ASSERT_FALSE(bar.empty());
  auto* node = bar.back().get();
  for (int i = 0; i < 3; i++) {
    ASSERT_EQ(1u, node->children().size());
    node = node->children().front().get();
  }
  EXPECT_EQ(GURL("https://book.test/"), node->url());
}
}  // namespace
}  // namespace personal::migration
