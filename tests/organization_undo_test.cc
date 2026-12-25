#include "personal/organization_undo.h"
#include <cstdio>
#include <cstdlib>
#include <iostream>
#define CHECK_TEST(x)                        \
  do {                                       \
    if (!(x)) {                              \
      std::cerr << __LINE__ << ": " #x "\n"; \
      return 1;                              \
    }                                        \
  } while (false)
using personal::OrganizationModel;
using personal::OrganizationUndo;
constexpr char kFolder[] = "20000000-0000-4000-8000-000000000001";
constexpr char kPage[] = "20000000-0000-4000-8000-000000000002";
constexpr char kOther[] = "20000000-0000-4000-8000-000000000003";
constexpr char kNew[] = "20000000-0000-4000-8000-000000000004";
std::string Id(unsigned number) {
  char result[37];
  std::snprintf(result, sizeof(result), "30000000-0000-4000-8000-%012u",
                number);
  return result;
}
int main() {
  OrganizationModel before;
  CHECK_TEST(before.AddFolder(kFolder, "", "Projects", nullptr));
  CHECK_TEST(before.AdoptTab(kPage, nullptr));
  CHECK_TEST(before.SetSaved(kPage, true, nullptr));
  CHECK_TEST(before.SetSavedPage(kPage, "https://example.test/original",
                                 "Original title", nullptr));
  CHECK_TEST(before.AdoptTab(kOther, nullptr));
  OrganizationUndo undo;
  CHECK_TEST(!undo.CanUndo(before));
  // Undo a move while preserving a subsequently opened tab and title refresh.
  auto moved = before;
  CHECK_TEST(moved.Move(kPage, kFolder, "", nullptr));
  undo.Record(before, moved);
  CHECK_TEST(moved.AdoptTab(kNew, nullptr));
  CHECK_TEST(moved.SetSavedPage(kPage, "https://example.test/original",
                                "Fresh title", nullptr));
  CHECK_TEST(moved.SetCollapsed(kFolder, true, nullptr));
  CHECK_TEST(undo.CanUndo(moved));
  CHECK_TEST(undo.Undo(moved));
  CHECK_TEST(moved.Find(kPage)->parent.empty());
  CHECK_TEST(moved.Find(kPage)->saved_title == "Fresh title");
  CHECK_TEST(moved.Find(kFolder)->collapsed);
  CHECK_TEST(moved.Find(kNew));
  CHECK_TEST(moved.Children("") ==
             (std::vector<std::string>{kFolder, kPage, kOther, kNew}));
  CHECK_TEST(!undo.Undo(moved));
  // Removing a folder lifts children; Undo restores its stable ID and
  // hierarchy.
  auto nested = before;
  CHECK_TEST(nested.Move(kPage, kFolder, "", nullptr));
  auto dissolved = nested;
  CHECK_TEST(dissolved.DissolveFolder(kFolder, nullptr));
  undo.Record(nested, dissolved);
  CHECK_TEST(undo.Undo(dissolved));
  CHECK_TEST(dissolved.snapshot() == nested.snapshot());
  // Deleting a folder may remove saved-only nodes or unpin open ones.
  // Undo must restore the original saved URL and parent in either case.
  for (const bool open : {false, true}) {
    auto deleted = nested;
    std::unordered_set<std::string> live;
    if (open)
      live.insert(kPage);
    CHECK_TEST(deleted.DeleteFolder(kFolder, live, nullptr));
    CHECK_TEST(deleted.Find(kOther));
    CHECK_TEST(!deleted.Find(kFolder));
    CHECK_TEST((deleted.Find(kPage) != nullptr) == open);
    undo.Record(nested, deleted);
    CHECK_TEST(undo.Undo(deleted));
    CHECK_TEST(deleted.snapshot() == nested.snapshot());
  }
  // Renames are reversible without changing identity or live ownership.
  auto renamed = before;
  CHECK_TEST(renamed.Rename(kFolder, "Work", nullptr));
  undo.Record(before, renamed);
  CHECK_TEST(undo.Undo(renamed));
  CHECK_TEST(renamed.snapshot() == before.snapshot());
  // Unpin intent and original URL are restored, not a navigation session.
  auto unpinned = before;
  CHECK_TEST(unpinned.SetSaved(kPage, false, nullptr));
  undo.Record(before, unpinned);
  CHECK_TEST(undo.Undo(unpinned));
  CHECK_TEST(unpinned.snapshot() == before.snapshot());
  // Replace restores the prior original rather than navigating a live page.
  auto replaced = before;
  CHECK_TEST(replaced.SetSavedPage(kPage, "https://example.test/next", "Next",
                                   nullptr));
  undo.Record(before, replaced);
  CHECK_TEST(undo.Undo(replaced));
  CHECK_TEST(replaced.Find(kPage)->saved_url ==
             "https://example.test/original");
  // Conflicting edits refuse without changing current data.
  auto stale = before;
  CHECK_TEST(stale.Rename(kFolder, "Work", nullptr));
  undo.Record(before, stale);
  CHECK_TEST(stale.Rename(kPage, "Later alias", nullptr));
  const auto stale_snapshot = stale.snapshot();
  CHECK_TEST(!undo.CanUndo(stale));
  CHECK_TEST(!undo.Undo(stale));
  CHECK_TEST(stale.snapshot() == stale_snapshot);
  // Never strand or delete children created inside a newly created folder.
  OrganizationModel empty, created;
  CHECK_TEST(created.AddFolder(kFolder, "", "New", nullptr));
  undo.Record(empty, created);
  CHECK_TEST(created.AdoptTab(kPage, nullptr));
  CHECK_TEST(created.Move(kPage, kFolder, "", nullptr));
  const auto children = created.snapshot();
  CHECK_TEST(!undo.Undo(created));
  CHECK_TEST(created.snapshot() == children);
  // An ID removed by the edit cannot be silently reclaimed after reappearing.
  auto removed = before;
  CHECK_TEST(removed.ForgetTab(kPage, nullptr));
  undo.Record(before, removed);
  CHECK_TEST(removed.AdoptTab(kPage, nullptr));
  CHECK_TEST(!undo.CanUndo(removed));
  // Non-edit refreshes retain the last real edit and current presentation.
  auto changed = before;
  CHECK_TEST(changed.Rename(kFolder, "Work", nullptr));
  undo.Record(before, changed);
  auto refreshed = changed;
  CHECK_TEST(refreshed.SetCollapsed(kFolder, true, nullptr));
  CHECK_TEST(refreshed.SetSavedPage(kPage, "https://example.test/original",
                                    "New title", nullptr));
  undo.Record(changed, refreshed);
  CHECK_TEST(undo.Undo(refreshed));
  CHECK_TEST(refreshed.Find(kFolder)->title == "Projects");
  CHECK_TEST(refreshed.Find(kFolder)->collapsed);
  CHECK_TEST(refreshed.Find(kPage)->saved_title == "New title");
  // Bound both count and bytes; an oversized edit clears older Undo intent.
  OrganizationModel large;
  std::vector<personal::Node> nodes;
  for (unsigned i = 1; i <= 513; ++i)
    nodes.push_back({Id(i), "", "", personal::Node::Kind::kTab});
  CHECK_TEST(large.Restore(3, nodes, nullptr));
  undo.Record(before, changed);
  undo.Record(empty, large);
  CHECK_TEST(!undo.CanUndo(changed));
  nodes.resize(257);
  for (auto& node : nodes)
    node.title.assign(4096, 'x');
  CHECK_TEST(large.Restore(3, nodes, nullptr));
  undo.Record(empty, large);
  CHECK_TEST(!undo.CanUndo(large));
  // A newly inserted/reordered unrelated record must not be moved by Undo.
  auto interleaved = changed;
  undo.Record(before, changed);
  CHECK_TEST(interleaved.AdoptTab(kNew, nullptr));
  CHECK_TEST(interleaved.Move(kNew, "", kOther, nullptr));
  const auto interleaved_snapshot = interleaved.snapshot();
  CHECK_TEST(!undo.Undo(interleaved));
  CHECK_TEST(interleaved.snapshot() == interleaved_snapshot);
  // Empty folder creation is safely reversible.
  OrganizationModel folder_only;
  CHECK_TEST(folder_only.AddFolder(kFolder, "", "New", nullptr));
  undo.Record(empty, folder_only);
  CHECK_TEST(undo.Undo(folder_only));
  CHECK_TEST(folder_only.snapshot().empty());
  // The merged candidate must meet the same limit as current/history inputs.
  std::vector<personal::Node> boundary_nodes;
  for (unsigned i = 1; i <= 512; ++i)
    boundary_nodes.push_back({Id(i), "", "", personal::Node::Kind::kTab});
  OrganizationModel boundary;
  CHECK_TEST(boundary.Restore(3, boundary_nodes, nullptr));
  CHECK_TEST(boundary.SetSaved(Id(1), true, nullptr));
  CHECK_TEST(boundary.SetSavedPage(Id(1), "https://example.test/removed", "Removed", nullptr));
  auto boundary_current = boundary;
  CHECK_TEST(boundary_current.ForgetTab(Id(1), nullptr));
  undo.Record(boundary, boundary_current);
  CHECK_TEST(boundary_current.AdoptTab(kNew, nullptr));
  CHECK_TEST(boundary_current.snapshot().size() == 512);
  const auto boundary_snapshot = boundary_current.snapshot();
  CHECK_TEST(!undo.CanUndo(boundary_current));
  CHECK_TEST(!undo.Undo(boundary_current));
  CHECK_TEST(boundary_current.snapshot() == boundary_snapshot);
  // Explicit Clear makes window/space ownership transitions irreversible here.
  undo.Record(before, changed);
  CHECK_TEST(undo.CanUndo(changed));
  undo.Clear();
  CHECK_TEST(!undo.CanUndo(changed));
  std::cout << "Organization Undo contract passed\n";
}
