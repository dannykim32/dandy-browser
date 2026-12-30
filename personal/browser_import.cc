// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/browser_import.h"

#include "build/build_config.h"

#if BUILDFLAG(IS_WIN)
#include "personal/windows_import_paths.h"
#else
#include <sys/stat.h>
#endif

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string_view>

#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "components/sessions/core/session_command.h"
#include "components/sessions/core/session_service_commands.h"
#include "components/sessions/core/session_types.h"
#include "personal/github_folder.h"
#include "sql/database.h"
#include "sql/statement.h"
#include "url/gurl.h"

namespace personal::migration {
namespace {
using Path = base::FilePath;
using Dict = base::DictValue;
constexpr size_t kMaxFile = 32 * 1024 * 1024;
constexpr size_t kMaxItems = 25000;

Path UserData(Source source, const Path& root) {
  return source == Source::kArc ? root.AppendASCII("User Data") : root;
}
bool ProfileName(const std::string& name) {
  return name == "Default" ||
         (name.starts_with("Profile ") && name.size() > 8 &&
          base::ContainsOnlyChars(name.substr(8), "0123456789"));
}
bool SafeDirectory(const Path& path) {
#if BUILDFLAG(IS_WIN)
  return win::PlainPath(path.value(), true);
#else
  return !base::IsLink(path) && base::DirectoryExists(path);
#endif
}
bool Regular(const Path& path) {
#if BUILDFLAG(IS_WIN)
  return win::PlainPath(path.value(), false);
#else
  struct stat info;
  return lstat(path.value().c_str(), &info) == 0 && S_ISREG(info.st_mode);
#endif
}
std::optional<Dict> Json(const Path& path) {
  std::string bytes;
  if (!Regular(path) ||
      !base::ReadFileToStringWithMaxSize(path, &bytes, kMaxFile))
    return std::nullopt;
  return base::JSONReader::ReadDict(bytes, base::JSON_PARSE_RFC);
}
std::string Text(const Dict& value, std::string_view path) {
  const auto* field = value.FindStringByDottedPath(path);
  return field ? *field : std::string();
}
std::string Clean(std::string text,
                  std::string_view fallback,
                  size_t limit = 4096) {
  if (!base::IsStringUTF8(text))
    return std::string(fallback);
  std::erase_if(text, [](unsigned char c) { return c < 32 || c == 127; });
  text = base::TrimWhitespaceASCII(text, base::TRIM_ALL);
  if (text.size() > limit)
    text = std::string(base::TruncateUTF8ToByteSize(text, limit));
  return text.empty() ? std::string(fallback) : text;
}
bool Safe(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS() && !url.has_username() &&
         !url.has_password() && url.spec().size() <= 16384;
}
std::string Id() {
  return base::Uuid::GenerateRandomV4().AsLowercaseString();
}

struct Tree {
  std::vector<Node> nodes;
  bool had_github_folder = false;
  std::string Folder(std::string parent,
                     std::string title,
                     bool collapsed = false) {
    nodes.push_back({Id(), std::move(parent), Clean(title, "Untitled folder"),
                     Node::Kind::kFolder, collapsed});
    return nodes.back().id;
  }
  void Tab(Plan& plan,
           const std::string& parent,
           const GURL& url,
           const std::string& title,
           bool favorite = false,
           const std::string& alias = {}) {
    if (!Safe(url)) {
      ++plan.skipped;
      return;
    }
    nodes.push_back({Id(), parent, Clean(alias, ""), Node::Kind::kTab, false,
                     !favorite, url.spec(), Clean(title, url.host()),
                     favorite});
  }
  void Finish(Plan& plan, std::string name, std::string theme = {}) {
    OrganizationModel model;
    if (!model.Restore(4, std::move(nodes), &plan.error))
      return;
    plan.spaces.push_back({Clean(name, plan.name, 200), std::move(theme),
                           std::move(model), had_github_folder});
  }
};

std::string ArcProfile(const Dict& profile) {
  if (profile.FindBool("default").value_or(false))
    return "Default";
  return Text(profile, "custom._0.directoryBasename");
}
std::string ArcTheme(const Dict& space) {
  const Dict* color = space.FindDictByDottedPath(
      "customInfo.windowTheme.primaryColorPalette.midTone");
  if (!color)
    return {};
  auto r = color->FindDouble("red"), g = color->FindDouble("green"),
       b = color->FindDouble("blue");
  if (!r || !g || !b)
    return {};
  if (*g >= *r && *g >= *b)
    return "mint";
  if (*r >= *g && *r >= *b)
    return *g > *b ? "sand" : "rose";
  return *g > *r ? "sky" : "lavender";
}

// Arc stores dictionaries with non-string keys as alternating key/value arrays.
// Follow only the local global container, never the duplicate cloud sync cache.
struct ArcTree {
  std::map<std::string, const Dict*> items;
  std::set<std::string> visited;
  Tree tree;
  bool Visit(Plan& plan,
             const std::string& id,
             const std::string& parent,
             bool favorite,
             int depth) {
    auto it = items.find(id);
    if (it == items.end() || depth > 60 || !visited.insert(id).second)
      return false;
    const Dict& item = *it->second;
    const Dict* tab = item.FindDictByDottedPath("data.tab");
    if (tab) {
      tree.Tab(plan, parent, GURL(Text(*tab, "savedURL")),
               Text(*tab, "savedTitle"), favorite && parent.empty(),
               Text(item, "title"));
      return true;
    }
    const auto* children = item.FindList("childrenIds");
    if (!children)
      return false;
    std::string target = parent;
    if (depth > 0) {
      if (!item.FindDictByDottedPath("data.list"))
        ++plan.skipped;
      // Only Arc's typed provider marker identifies a snapshot. A regular
      // folder can have the same title or contain the same links.
      const bool github =
          item.FindDictByDottedPath(
              "data.list.automaticLiveFolderData.dataSource.github") != nullptr;
      tree.had_github_folder |= github;
      auto title = Text(item, "title");
      if (github) {
        title = title.empty() || title == "Pull Requests"
                    ? "Saved PRs from Arc"
                    : title + " (saved from Arc)";
      }
      target =
          tree.Folder(parent, title,
                      github || item.FindBool("isCollapsed").value_or(false));
    }
    for (const auto& child : *children) {
      if (!child.is_string() ||
          !Visit(plan, child.GetString(), target, favorite, depth + 1))
        return false;
    }
    return true;
  }
};

const Dict* ArcContainer(const std::optional<Dict>& sidebar) {
  auto* containers =
      sidebar ? sidebar->FindListByDottedPath("sidebar.containers") : nullptr;
  if (!containers || containers->size() % 2)
    return nullptr;
  const Dict* global = nullptr;
  for (size_t i = 0; i < containers->size(); i += 2) {
    const Dict* key = (*containers)[i].GetIfDict();
    if (key && key->contains("global")) {
      if (global || !(*containers)[i + 1].is_dict())
        return nullptr;
      global = (*containers)[i + 1].GetIfDict();
    }
  }
  return global;
}

std::map<std::string, std::string> ArcSpaceNames(const Path& root) {
  auto sidebar = Json(root.AppendASCII("StorableSidebar.json"));
  const auto* global = ArcContainer(sidebar);
  auto* spaces = global ? global->FindList("spaces") : nullptr;
  std::map<std::string, std::string> labels;
  if (!spaces || spaces->size() % 2 || spaces->size() > 200)
    return labels;
  for (size_t i = 1; i < spaces->size(); i += 2) {
    const auto* space = (*spaces)[i].GetIfDict();
    const auto* profile = space ? space->FindDict("profile") : nullptr;
    if (!profile)
      return {};
    auto& label = labels[ArcProfile(*profile)];
    if (!label.empty())
      label += ", ";
    label += Clean(Text(*space, "title"), "Untitled", 200);
  }
  return labels;
}

bool ReadArc(const Candidate& candidate, Plan& plan) {
  auto sidebar = Json(candidate.root.AppendASCII("StorableSidebar.json"));
  const auto* global = ArcContainer(sidebar);
  if (!global)
    return false;
  auto* items = global->FindList("items");
  auto* spaces = global->FindList("spaces");
  auto* favorites = global->FindList("topAppsContainerIDs");
  if (!items || !spaces || items->size() % 2 || spaces->size() % 2 ||
      items->size() > 2 * kMaxItems || spaces->size() > 200 ||
      (favorites && favorites->size() % 2))
    return false;
  ArcTree arc;
  for (size_t i = 0; i < items->size(); i += 2) {
    const auto* item = (*items)[i + 1].GetIfDict();
    const auto* key = (*items)[i].GetIfString();
    if (!item || !key || key->empty() || *key != Text(*item, "id") ||
        !arc.items.emplace(*key, item).second)
      return false;
  }
  std::string top;
  if (favorites) {
    for (size_t i = 0; i < favorites->size(); i += 2) {
      const auto* profile = (*favorites)[i].GetIfDict();
      if (profile && ArcProfile(*profile) == candidate.directory) {
        if (!(*favorites)[i + 1].is_string())
          return false;
        top = (*favorites)[i + 1].GetString();
      }
    }
  } else if (candidate.directory == "Default") {
    top = Text(*global, "topAppsContainerID");
  }
  std::set<std::string> seen_spaces;
  size_t total = 0;
  for (size_t i = 0; i < spaces->size(); i += 2) {
    const auto* sp = (*spaces)[i + 1].GetIfDict();
    if (!sp || !sp->FindDict("profile") || !(*spaces)[i].is_string() ||
        (*spaces)[i].GetString() != Text(*sp, "id") ||
        !seen_spaces.insert(Text(*sp, "id")).second)
      return false;
    if (ArcProfile(*sp->FindDict("profile")) != candidate.directory)
      continue;
    const auto* roots = sp->FindList("containerIDs");
    if (!roots)
      roots = sp->FindList("newContainerIDs");
    if (!roots || roots->size() % 2)
      return false;
    std::string pins, tabs;
    for (size_t j = 0; j < roots->size(); j += 2) {
      auto& type = (*roots)[j];
      if (!(*roots)[j + 1].is_string())
        return false;
      if (type == "pinned" ||
          (type.is_dict() && type.GetDict().contains("pinned")))
        pins = (*roots)[j + 1].GetString();
      else if (type == "unpinned" ||
               (type.is_dict() && type.GetDict().contains("unpinned")))
        tabs = (*roots)[j + 1].GetString();
      else
        ++plan.skipped;
    }
    if (pins.empty() || tabs.empty())
      return false;
    arc.visited.clear();
    arc.tree = Tree();
    if (!top.empty() && !arc.Visit(plan, top, "", true, 0))
      return false;
    if (!arc.Visit(plan, pins, "", false, 0))
      return false;
    auto it = arc.items.find(tabs);
    if (it == arc.items.end() || !it->second->FindList("childrenIds"))
      return false;
    if (!it->second->FindList("childrenIds")->empty()) {
      auto folder = arc.tree.Folder("", "Open tabs");
      if (!arc.Visit(plan, tabs, folder, false, 0))
        return false;
    }
    total += arc.tree.nodes.size();
    if (total > kMaxItems)
      return false;
    arc.tree.Finish(plan, Text(*sp, "title"), ArcTheme(*sp));
    if (!plan.error.empty())
      return false;
  }
  return !plan.spaces.empty();
}

bool ReadChromeTabs(const Path& dir, Tree& tree, Plan& plan) {
  Path sessions_dir = dir.AppendASCII("Sessions");
  if (!SafeDirectory(sessions_dir))
    return false;
  base::FileEnumerator files(sessions_dir, false, base::FileEnumerator::FILES,
                             FILE_PATH_LITERAL("Session_*"));
  Path last;
  int64_t latest = 0;
  for (Path file = files.Next(); !file.empty(); file = files.Next()) {
    int64_t stamp = 0;
    if (base::StringToInt64(file.BaseName().AsUTF8Unsafe().substr(8), &stamp) &&
        stamp > latest) {
      last = file;
      latest = stamp;
    }
  }
  std::string bytes;
  if (last.empty() || !Regular(last) ||
      !base::ReadFileToStringWithMaxSize(last, &bytes, kMaxFile) ||
      !bytes.starts_with(std::string_view("SNSS\x03\0\0\0", 8)))
    return false;
  // Reuse Chromium's replay semantics. Never instantiate the source backend:
  // it rotates session files. Encrypted and incomplete sessions are skipped.
  auto data = base::as_byte_span(bytes).subspan(8u);
  std::vector<std::unique_ptr<sessions::SessionCommand>> commands;
  bool marker = false;
  while (!data.empty()) {
    auto n = sessions::SessionCommand::GetSerializedSize(data, false);
    if (!n || *n < 3 || *n > data.size() || commands.size() > 200000)
      return false;
    auto cmd = sessions::SessionCommand::Deserialize(data.first(*n), nullptr);
    if (!cmd)
      return false;
    if (cmd->id() == 255)
      marker = true;
    else
      commands.push_back(std::move(cmd));
    data = data.subspan(*n);
  }
  if (!marker)
    return false;
  std::vector<std::unique_ptr<sessions::SessionWindow>> windows;
  auto active = SessionID::InvalidValue();
  std::set<SessionID> discarded;
  std::string platform_id;
  auto status = sessions::RestoreSessionFromCommands(
      commands, &windows, &active, &platform_id, &discarded);
  if (status != sessions::SessionReplayResult::kSuccess)
    return false;
  int index = 0;
  for (const auto& window : windows) {
    if (window->type != sessions::SessionWindow::TYPE_NORMAL)
      continue;
    ++index;
    std::string folder;
    std::map<tab_groups::TabGroupId, std::string> groups;
    for (const auto& tab : window->tabs) {
      if (tab->navigations.empty())
        continue;
      const auto& nav = tab->navigations[tab->normalized_navigation_index()];
      if (!Safe(nav.virtual_url())) {
        ++plan.skipped;
        continue;
      }
      if (!tab->pinned && folder.empty()) {
        folder = tree.Folder(
            "", windows.size() > 1
                    ? "Open tabs · Window " + base::NumberToString(index)
                    : "Open tabs");
      }
      std::string parent = tab->pinned ? "" : folder;
      if (tab->group) {
        auto& group_folder = groups[*tab->group];
        if (group_folder.empty()) {
          auto group = std::ranges::find_if(
              window->tab_groups,
              [&](const auto& entry) { return entry->id == *tab->group; });
          bool found = group != window->tab_groups.end();
          group_folder = tree.Folder(
              parent,
              found ? base::UTF16ToUTF8((*group)->visual_data.title())
                    : "Tab group",
              found && (*group)->visual_data.is_collapsed());
        }
        parent = group_folder;
      }
      tree.Tab(plan, parent, nav.virtual_url(), base::UTF16ToUTF8(nav.title()));
    }
  }
  return true;
}

void ReadBookmark(const Dict& node,
                  std::vector<Bookmark>& out,
                  Plan& plan,
                  int depth) {
  if (depth > 48 || plan.bookmark_count >= kMaxItems) {
    ++plan.skipped;
    return;
  }
  auto name = Text(node, "name");
  if (Text(node, "type") == "folder" && node.FindList("children")) {
    Bookmark folder{Clean(name, "Untitled folder"), {}, {}};
    for (auto& child : *node.FindList("children")) {
      if (child.is_dict())
        ReadBookmark(child.GetDict(), folder.children, plan, depth + 1);
      else
        ++plan.skipped;
    }
    out.push_back(std::move(folder));
  } else if (Text(node, "type") == "url") {
    GURL url(Text(node, "url"));
    if (!Safe(url)) {
      ++plan.skipped;
      return;
    }
    out.push_back({Clean(name, url.host()), url, {}});
    ++plan.bookmark_count;
  } else
    ++plan.skipped;
}

void ReadBookmarks(const Path& dir, Plan& plan, bool account) {
  const std::string file = account ? "AccountBookmarks" : "Bookmarks";
  // Chrome can dual-write both forms during a rollout. Read the ordinary
  // bookmark store once when present, never the encrypted companion.
  Path bookmarks = dir.AppendASCII(file);
  if (!base::PathExists(bookmarks) &&
      (base::PathExists(dir.AppendASCII("Encrypted" + file + "2")) ||
       base::PathExists(dir.AppendASCII("Encrypted" + file)))) {
    plan.warnings.emplace_back(
        account
            ? "Encrypted account bookmarks skipped. Use an HTML export instead."
            : "Encrypted local bookmarks skipped. Use an HTML export instead.");
    return;
  }
  if (!base::PathExists(bookmarks))
    return;
  auto document = Json(bookmarks);
  auto* roots = document ? document->FindDict("roots") : nullptr;
  if (!roots) {
    plan.warnings.emplace_back("Bookmarks could not be read.");
    return;
  }
  Bookmark collection{"Account bookmarks", {}, {}};
  for (const auto [key, root] : *roots) {
    if (root.is_dict() && root.GetDict().FindList("children") &&
        !root.GetDict().FindList("children")->empty())
      ReadBookmark(root.GetDict(),
                   account ? collection.children : plan.bookmarks, plan, 0);
  }
  if (!collection.children.empty())
    plan.bookmarks.push_back(std::move(collection));
}

void ReadSettings(const Path& dir, Plan& plan, Tree& tree, bool recover_pins) {
  auto prefs = Json(dir.AppendASCII("Preferences"));
  if (!prefs) {
    plan.warnings.emplace_back("Preferences could not be read.");
    return;
  }
  // Chromium can store these specific preferences separately on macOS.
  auto secure = Json(dir.AppendASCII("Secure Preferences"));
  if (secure) {
    for (const char* key :
         {"browser.show_home_button", "homepage_is_newtabpage", "homepage",
          "session.startup_urls", "pinned_tabs"}) {
      if (const auto* value = secure->FindByDottedPath(key))
        prefs->SetByDottedPath(key, value->Clone());
    }
  }
  if (recover_pins) {
    if (auto* pins = prefs->FindList("pinned_tabs")) {
      for (const auto& pin : *pins) {
        if (pin.is_dict())
          tree.Tab(plan, "", GURL(Text(pin.GetDict(), "url")), "");
        else
          ++plan.skipped;
      }
    }
  }
  for (const char* key :
       {"browser.show_home_button", "bookmark_bar.show_on_all_tabs",
        "homepage_is_newtabpage", "browser.enable_spellchecking",
        "webkit.webprefs.tabs_to_links", "enable_do_not_track"}) {
    if (auto value = prefs->FindBoolByDottedPath(key))
      plan.settings.Set(key, *value);
  }
  for (const char* key : {"webkit.webprefs.default_font_size",
                          "webkit.webprefs.default_fixed_font_size",
                          "webkit.webprefs.minimum_font_size"}) {
    if (auto value = prefs->FindIntByDottedPath(key);
        value && *value >= 0 && *value <= 72)
      plan.settings.Set(key, *value);
  }
  for (const char* key : {"intl.selected_languages", "intl.accept_languages"}) {
    auto langs = Text(*prefs, key);
    if (!langs.empty() && langs.size() <= 1024 &&
        base::ContainsOnlyChars(
            langs,
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789,-"))
      plan.settings.Set(key, langs);
  }
  GURL home(Text(*prefs, "homepage"));
  if (Safe(home))
    plan.settings.Set("homepage", home.spec());
  if (auto* pages = prefs->FindListByDottedPath("session.startup_urls")) {
    std::string folder;
    for (const auto& page : *pages) {
      if (!page.is_string() || !Safe(GURL(page.GetString()))) {
        ++plan.skipped;
        continue;
      }
      if (folder.empty())
        folder = tree.Folder("", "Startup pages");
      tree.Tab(plan, folder, GURL(page.GetString()), "");
    }
  }
  // Only a link to the official store is carried over. No extension code,
  // permissions, private extension storage or external install URLs.
  const Dict* exts =
      secure ? secure->FindDictByDottedPath("extensions.settings") : nullptr;
  if (!exts)
    exts = prefs->FindDictByDottedPath("extensions.settings");
  if (!exts)
    return;
  std::string folder;
  for (const auto [id, value] : *exts) {
    const auto* info = value.GetIfDict();
    if (!info || id.size() != 32 ||
        !base::ContainsOnlyChars(id, "abcdefghijklmnop") ||
        !info->FindBool("from_webstore").value_or(false) ||
        info->FindInt("location") != 1)
      continue;
    if (folder.empty())
      folder = tree.Folder("", "Reinstall extensions", true);
    auto label = Text(*info, "manifest.name");
    if (label.starts_with("__MSG_") || label.empty())
      label = id;
    tree.Tab(
        plan, folder,
        GURL("https://chromewebstore.google.com/detail/" + std::string(id)),
        label);
    ++plan.extension_count;
  }
}

// Both browsers use Chromium's Favicons schema. Look up only URLs already
// present in the reviewed snapshot, independently of optional history import.
void ReadIcons(const Path& dir, Plan& plan) {
  const auto path = dir.AppendASCII("Favicons");
  const auto journal = dir.AppendASCII("Favicons-journal");
  if (!Regular(path) || base::PathExists(dir.AppendASCII("Favicons-wal")) ||
      base::PathExists(dir.AppendASCII("Favicons-shm")) ||
      base::IsLink(journal) ||
      (base::PathExists(journal) && base::GetFileSize(journal) != 0))
    return;
  sql::Database db(
      sql::DatabaseOptions().set_read_only(true).set_exclusive_locking(false),
      sql::Database::Tag{"Thumbnail"});
  if (!db.Open(path))
    return;
  sql::Statement query(db.GetUniqueStatement(
      "SELECT b.image_data FROM icon_mapping m "
      "JOIN favicons f ON f.id=m.icon_id "
      "JOIN favicon_bitmaps b ON b.icon_id=f.id "
      "WHERE m.page_url=? AND f.icon_type=1 AND b.width BETWEEN 1 AND 256 "
      "AND b.height BETWEEN 1 AND 256 AND length(b.image_data) BETWEEN 1 AND "
      "131072 "
      "ORDER BY abs(b.width-32), b.last_updated DESC LIMIT 1"));
  if (!query.is_valid())
    return;
  size_t budget = 8 * 1024 * 1024;
  std::set<GURL> seen;
  auto read = [&](const GURL& url) {
    if (!Safe(url) || seen.size() >= 4096 || plan.icons.size() >= 512 ||
        !budget || !seen.insert(url).second)
      return;
    query.Reset(true);
    query.BindString(0, url.spec());
    if (!query.Step())
      return;
    auto bytes = query.ColumnBlobAsVector(0);
    if (!bytes.empty() && bytes.size() <= budget) {
      budget -= bytes.size();
      plan.icons.push_back({url, std::move(bytes)});
    }
  };
  for (const auto& space : plan.spaces)
    for (const auto& node : space.model.snapshot())
      read(GURL(node.saved_url));
  auto bookmarks = [&](auto& self,
                       const std::vector<Bookmark>& entries) -> void {
    for (const auto& entry : entries) {
      read(entry.url);
      self(self, entry.children);
    }
  };
  bookmarks(bookmarks, plan.bookmarks);
}

bool ReadHistory(const Path& dir, Plan& plan) {
  auto path = dir.AppendASCII("History");
  // SQLite TRUNCATE mode leaves a zero-byte rollback journal on clean exit.
  const auto journal = dir.AppendASCII("History-journal");
  if (!Regular(path) || base::PathExists(dir.AppendASCII("History-wal")) ||
      base::IsLink(journal) ||
      (base::PathExists(journal) && base::GetFileSize(journal) != 0) ||
      base::PathExists(dir.AppendASCII("History-shm")))
    return false;
  sql::Database db(
      sql::DatabaseOptions().set_read_only(true).set_exclusive_locking(false),
      sql::Database::Tag{"History"});
  if (!db.Open(path))
    return false;
  sql::Statement rows(db.GetUniqueStatement(
      "SELECT url,title,visit_count,typed_count,last_visit_time FROM urls "
      "WHERE hidden=0 AND last_visit_time BETWEEN ? AND ? ORDER BY "
      "last_visit_time DESC LIMIT 25001"));
  if (!rows.is_valid())
    return false;
  const auto now = base::Time::Now();
  rows.BindInt64(
      0, (now - base::Days(90)).ToDeltaSinceWindowsEpoch().InMicroseconds());
  rows.BindInt64(1, now.ToDeltaSinceWindowsEpoch().InMicroseconds());
  while (rows.Step()) {
    if (plan.history.size() == kMaxItems) {
      plan.warnings.emplace_back("History limited to 25,000 recent URLs.");
      return true;
    }
    GURL url(rows.ColumnString(0));
    if (!Safe(url)) {
      ++plan.skipped;
      continue;
    }
    history::URLRow row(url);
    row.set_title(base::UTF8ToUTF16(Clean(rows.ColumnString(1), "")));
    row.set_visit_count(std::clamp(rows.ColumnInt(2), 1, 1000000));
    row.set_typed_count(std::clamp(rows.ColumnInt(3), 0, row.visit_count()));
    row.set_last_visit(base::Time::FromDeltaSinceWindowsEpoch(
        base::Microseconds(rows.ColumnInt64(4))));
    plan.history.push_back(std::move(row));
  }
  return rows.Succeeded();
}
}  // namespace

std::vector<Candidate> Discover(Source source, const Path& root) {
  const auto data = UserData(source, root);
  std::vector<Candidate> out;
  if (!SafeDirectory(root) || !SafeDirectory(data))
    return out;
  std::map<std::string, std::string> labels;
  if (source == Source::kArc)
    labels = ArcSpaceNames(root);
  auto state = Json(data.AppendASCII("Local State"));
  auto* cache =
      state ? state->FindDictByDottedPath("profile.info_cache") : nullptr;
  base::FileEnumerator dirs(data, false, base::FileEnumerator::DIRECTORIES);
  for (Path dir = dirs.Next(); !dir.empty(); dir = dirs.Next()) {
    auto folder = dir.BaseName().AsUTF8Unsafe();
    if (!ProfileName(folder) || !SafeDirectory(dir) ||
        !Regular(dir.AppendASCII("Preferences")))
      continue;
    auto* info = cache ? cache->FindDict(folder) : nullptr;
    if (info && (info->FindBool("is_omitted").value_or(false) ||
                 info->FindBool("is_ephemeral").value_or(false)))
      continue;
    if (!labels.empty() && !labels.contains(folder))
      continue;
    out.push_back({source, root, folder,
                   info ? Clean(Text(*info, "name"), folder, 100) : folder,
                   source == Source::kArc ? labels[folder] : std::string()});
  }
  std::ranges::sort(out, {}, &Candidate::directory);
  return out;
}

bool CanOfferLivePRs(const OrganizationModel& model, const std::string& id) {
  const auto* node = model.Find(id);
  if (!node || node->kind != Node::Kind::kFolder) {
    return false;
  }
  bool found = false;
  for (const auto& child : model.snapshot()) {
    if (child.parent != id) {
      continue;
    }
    if (child.kind != Node::Kind::kTab || !child.saved ||
        !IsGitHubPullRequestURL(GURL(child.saved_url))) {
      return false;
    }
    found = true;
  }
  return found;
}

bool ArchiveSavedPRs(OrganizationModel& model, const std::string& id) {
  if (!CanOfferLivePRs(model, id)) {
    return false;
  }
  auto next = model;
  if (next.Find(id)->title == "Pull Requests" &&
      !next.Rename(id, "Saved pull requests", nullptr)) {
    return false;
  }
  if (!next.SetCollapsed(id, true, nullptr)) {
    return false;
  }
  model = std::move(next);
  return true;
}

Plan Prepare(const Candidate& candidate, bool include_history) {
  Plan plan;
  auto data = UserData(candidate.source, candidate.root);
  auto dir = data.AppendASCII(
      ProfileName(candidate.directory) ? candidate.directory : "Invalid");
  if (!ProfileName(candidate.directory) || !SafeDirectory(candidate.root) ||
      !SafeDirectory(data) || !SafeDirectory(dir)) {
    plan.error = "The selected profile is unavailable.";
    return plan;
  }
  plan.name = (candidate.source == Source::kArc ? "Arc · " : "Chrome · ") +
              Clean(candidate.name, candidate.directory, 100);
  Tree tree;
  bool recover_pins = false;
  if (candidate.source == Source::kArc) {
    if (!ReadArc(candidate, plan)) {
      plan.error =
          "Could not verify the local Arc sidebar for this profile. "
          "No data was imported.";
      return plan;
    }
  } else if (!ReadChromeTabs(dir, tree, plan)) {
    recover_pins = true;
    plan.warnings.emplace_back(
        "No readable Chrome session. Only separately saved pins can transfer "
        "from your tabs.");
  }
  ReadBookmarks(dir, plan, false);
  ReadBookmarks(dir, plan, true);
  ReadSettings(dir, plan, tree, recover_pins);
  if (candidate.source == Source::kChrome)
    tree.Finish(plan, plan.name);
  else if (!tree.nodes.empty()) {
    auto nodes = plan.spaces.front().model.snapshot();
    nodes.insert(nodes.end(), tree.nodes.begin(), tree.nodes.end());
    plan.spaces.front().model.Restore(4, std::move(nodes), &plan.error);
  }
  if (plan.error.empty())
    ReadIcons(dir, plan);
  if (include_history && !ReadHistory(dir, plan)) {
    plan.history.clear();
    plan.warnings.emplace_back(
        "History was busy or unavailable. Quit the "
        "source browser and retry to include it.");
  }
  if (plan.spaces.size() == 1 && plan.spaces[0].model.snapshot().empty() &&
      plan.bookmarks.empty() && plan.history.empty() && plan.settings.empty()) {
    plan.error = "No supported data found in this profile.";
    for (const auto& warning : plan.warnings)
      plan.error += "\n\n" + warning;
  }
  return plan;
}
}  // namespace personal::migration
