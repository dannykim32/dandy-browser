#include "personal/organization_model.h"
#include "personal/organization_drop.h"

#include <cstdlib>
#include <iostream>

#define CHECK_TEST(x)                        \
  do {                                       \
    if (!(x)) {                              \
      std::cerr << __LINE__ << ": " #x "\n"; \
      return 1;                              \
    }                                        \
  } while (false)
constexpr char kFolder[] = "10000000-0000-4000-8000-000000000001";
constexpr char kNested[] = "10000000-0000-4000-8000-000000000002";

int main() {
  personal::OrganizationModel model;
  std::string error;
  CHECK_TEST(model.AddFolder(kFolder, "", "Projects", &error));
  CHECK_TEST(model.AddFolder(kNested, kFolder, "Empty folder", &error));
  personal::OrganizationModel restored;
  CHECK_TEST(restored.Restore(1, model.snapshot(), &error));
  CHECK_TEST(restored.Find(kNested)->title == "Empty folder");
  CHECK_TEST(restored.Children(kFolder) == std::vector<std::string>{kNested});
  CHECK_TEST(restored.Children(kNested).empty());
  const auto before = restored.snapshot();
  auto corrupt = before;
  corrupt[0].parent = kNested;
  CHECK_TEST(!restored.Restore(1, corrupt, &error));
  CHECK_TEST(restored.snapshot() == before);
  CHECK_TEST(!restored.Restore(99, {}, &error));
  CHECK_TEST(restored.snapshot() == before);
  corrupt = before;
  corrupt.push_back(corrupt[0]);
  CHECK_TEST(!restored.Restore(1, corrupt, &error));
  CHECK_TEST(restored.snapshot() == before);
  CHECK_TEST(!restored.AddFolder(kNested, "", "Duplicate", &error));
  CHECK_TEST(restored.snapshot() == before);
  constexpr char kTab[] = "10000000-0000-4000-8000-000000000003";
  CHECK_TEST(restored.AdoptTab(kTab, &error));
  CHECK_TEST(restored.Move(kTab, kNested, "", &error));
  CHECK_TEST(restored.Find(kTab)->saved);
  CHECK_TEST(restored.AdoptTab(kTab, &error));
  CHECK_TEST(restored.Find(kTab)->parent == kNested);
  CHECK_TEST(!restored.Move(kFolder, kNested, "", &error));
  CHECK_TEST(restored.Children(kNested) == std::vector<std::string>{kTab});
  CHECK_TEST(restored.Rename(kTab, "Inbox", &error));
  CHECK_TEST(restored.SetCollapsed(kNested, true, &error));
  personal::OrganizationModel round_trip;
  CHECK_TEST(round_trip.Restore(2, restored.snapshot(), &error));
  CHECK_TEST(round_trip.Find(kTab)->title == "Inbox");
  CHECK_TEST(round_trip.Find(kNested)->collapsed);
  CHECK_TEST(!round_trip.SetCollapsed(kTab, true, &error));
  CHECK_TEST(round_trip.DissolveFolder(kFolder, &error));
  CHECK_TEST(round_trip.Find(kFolder) == nullptr);
  CHECK_TEST(round_trip.Children("") == std::vector<std::string>{kNested});
  CHECK_TEST(round_trip.Find(kTab)->parent == kNested);
  CHECK_TEST(round_trip.DissolveFolder(kNested, &error));
  CHECK_TEST(round_trip.Children("") == std::vector<std::string>{kTab});
  CHECK_TEST(round_trip.Find(kTab)->saved);
  CHECK_TEST(round_trip.SetSaved(kTab, false, &error));
  CHECK_TEST(!round_trip.Find(kTab)->saved);
  CHECK_TEST(round_trip.SetSaved(kTab, true, &error));
  CHECK_TEST(round_trip.Rename(kTab, "", &error));
  // Drop proposals must reject invalid destinations transactionally, including
  // cycles, and compute sibling ordering independently of native view pointers.
  using personal::DropPlacement;
  auto move = personal::ProposeOrganizationMove(restored, kTab, kFolder,
                                                DropPlacement::kBefore);
  CHECK_TEST(move && move->parent.empty() && move->before == kFolder);
  CHECK_TEST(personal::ProposeOrganizationMove(restored, kTab, kFolder,
                                               DropPlacement::kAfter)
                 ->before.empty());
  CHECK_TEST(personal::ProposeOrganizationMove(restored, kTab, kFolder,
                                               DropPlacement::kInside)
                 ->parent == kFolder);
  CHECK_TEST(!personal::ProposeOrganizationMove(restored, kFolder, kNested,
                                                DropPlacement::kInside));
  CHECK_TEST(!personal::ProposeOrganizationMove(restored, kTab, kTab,
                                                DropPlacement::kBefore));
  CHECK_TEST(!personal::ProposeOrganizationMove(restored, kNested, kTab,
                                                DropPlacement::kInside));
  CHECK_TEST(!personal::ProposeOrganizationMove(restored, "missing", kFolder,
                                                DropPlacement::kAfter));
  CHECK_TEST(!personal::ProposeOrganizationMove(restored, kTab, "missing",
                                                DropPlacement::kBefore));
  CHECK_TEST(restored.Find(kTab)->parent == kNested);
  CHECK_TEST(restored.Move(move->item, move->parent, move->before, &error));
  const auto proposed_before = restored.snapshot();
  move = personal::ProposeOrganizationMove(restored, kTab, kFolder,
                                           DropPlacement::kAfter);
  CHECK_TEST(move && move->before.empty());
  CHECK_TEST(restored.snapshot() == proposed_before);
  CHECK_TEST(restored.Move(move->item, move->parent, move->before, &error));
  CHECK_TEST(restored.Children("") ==
             (std::vector<std::string>{kFolder, kTab}));
  move = personal::ProposeOrganizationMove(restored, kTab, kFolder,
                                           DropPlacement::kAfter);
  CHECK_TEST(move && move->before.empty());  // Adjacent source is skipped.
  return 0;
}
