// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include <iostream>

#include "base/at_exit.h"
#include "base/values.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/testing_pref_service.h"
#include "personal/organization_prefs.h"

#define EXPECT_CONTRACT(condition)                   \
  do {                                               \
    if (!(condition)) {                              \
      std::cerr << __LINE__ << ": " #condition "\n"; \
      return 1;                                      \
    }                                                \
  } while (false)

int main() {
  base::AtExitManager exit_manager;
  TestingPrefServiceSimple prefs;
  prefs.registry()->RegisterDictionaryPref(personal::kOrganizationPref);
  personal::OrganizationModel model;
  std::string error;
  constexpr char kSpace[] = "10000000-0000-4000-8000-000000000004";
  constexpr char kFolder[] = "10000000-0000-4000-8000-000000000001";
  EXPECT_CONTRACT(model.AddFolder(kFolder, "", "Preserve me", &error));
  {
    auto tree = model;
    constexpr char nested[] = "10000000-0000-4000-8000-000000000012";
    constexpr char live[] = "10000000-0000-4000-8000-000000000013";
    constexpr char dormant[] = "10000000-0000-4000-8000-000000000014";
    constexpr char favorite[] = "10000000-0000-4000-8000-000000000015";
    EXPECT_CONTRACT(tree.AddFolder(nested, kFolder, "Nested", &error));
    for (auto id : {live, dormant, favorite}) {
      EXPECT_CONTRACT(tree.AdoptTab(id, &error));
      EXPECT_CONTRACT(tree.Move(id, nested, "", &error));
      EXPECT_CONTRACT(
          tree.SetSavedPage(id, "https://example.org/", "Saved", &error));
    }
    EXPECT_CONTRACT(tree.SetFavorite(favorite, true, &error));
    EXPECT_CONTRACT(!tree.DeleteFolder(live, {}, &error));
    EXPECT_CONTRACT(tree.DeleteFolder(kFolder, {live}, &error));
    EXPECT_CONTRACT(!tree.Find(kFolder) && !tree.Find(nested) &&
                    !tree.Find(dormant));
    EXPECT_CONTRACT(tree.Find(live) && tree.Find(live)->parent.empty() &&
                    !tree.Find(live)->saved &&
                    tree.Find(live)->saved_url.empty());
    EXPECT_CONTRACT(tree.Find(favorite) && tree.Find(favorite)->favorite &&
                    !tree.Find(favorite)->saved_url.empty());
  }
  const auto before = model.snapshot();
  base::DictValue corrupt;
  corrupt.Set(kSpace, base::ListValue());
  prefs.SetDict(personal::kOrganizationPref, std::move(corrupt));
  EXPECT_CONTRACT(!personal::ReadOrganization(&prefs, kSpace, &model, &error));
  EXPECT_CONTRACT(model.snapshot() == before);
  EXPECT_CONTRACT(
      prefs.GetDict(personal::kOrganizationPref).Find(kSpace)->is_list());
  EXPECT_CONTRACT(!personal::WriteOrganization(&prefs, kSpace, model, &error));
  EXPECT_CONTRACT(
      prefs.GetDict(personal::kOrganizationPref).Find(kSpace)->is_list());
  std::cout << "PASS: corrupt organization preserved\n";

  TestingPrefServiceSimple profile_a;
  TestingPrefServiceSimple profile_b;
  profile_a.registry()->RegisterDictionaryPref(personal::kOrganizationPref);
  profile_b.registry()->RegisterDictionaryPref(personal::kOrganizationPref);
  personal::OrganizationModel organized;
  constexpr char kNested[] = "10000000-0000-4000-8000-000000000002";
  constexpr char kTab[] = "10000000-0000-4000-8000-000000000003";
  constexpr char kLooseTab[] = "10000000-0000-4000-8000-000000000006";
  constexpr char kOtherSpace[] = "10000000-0000-4000-8000-000000000005";
  EXPECT_CONTRACT(organized.AddFolder(kFolder, "", "Projects", &error));
  EXPECT_CONTRACT(
      organized.AddFolder(kNested, kFolder, "Empty nested", &error));
  EXPECT_CONTRACT(organized.AdoptTab(kTab, &error));
  EXPECT_CONTRACT(organized.AdoptTab(kLooseTab, &error));
  EXPECT_CONTRACT(organized.Move(kTab, kFolder, kNested, &error));
  EXPECT_CONTRACT(organized.Rename(kTab, "Inbox", &error));
  EXPECT_CONTRACT(organized.SetCollapsed(kNested, true, &error));
  EXPECT_CONTRACT(
      personal::WriteOrganization(&profile_a, kSpace, organized, &error));
  personal::OrganizationModel loaded;
  EXPECT_CONTRACT(
      personal::ReadOrganization(&profile_a, kSpace, &loaded, &error));
  EXPECT_CONTRACT(loaded.Find(kTab)->title == "Inbox");
  EXPECT_CONTRACT(loaded.Find(kTab)->saved);
  EXPECT_CONTRACT(!loaded.Find(kLooseTab)->saved);
  EXPECT_CONTRACT(loaded.Find(kNested)->collapsed);
  EXPECT_CONTRACT(loaded.Children(kFolder) ==
                  std::vector<std::string>({kTab, kNested}));
  EXPECT_CONTRACT(loaded.Children(kNested).empty());
  EXPECT_CONTRACT(
      personal::ReadOrganization(&profile_a, kOtherSpace, &loaded, &error));
  EXPECT_CONTRACT(loaded.snapshot().empty());
  EXPECT_CONTRACT(
      personal::ReadOrganization(&profile_b, kSpace, &loaded, &error));
  EXPECT_CONTRACT(loaded.snapshot().empty());
  std::cout
      << "PASS: organization round trip and independent space/profile stores\n";

  auto unchanged = profile_a.GetDict(personal::kOrganizationPref).Clone();
  unchanged.FindDict(kSpace)->Set("future_presentation_note", "keep me");
  profile_a.SetDict(personal::kOrganizationPref, unchanged.Clone());
  EXPECT_CONTRACT(
      personal::WriteOrganization(&profile_a, kSpace, organized, &error));
  EXPECT_CONTRACT(profile_a.GetDict(personal::kOrganizationPref) == unchanged);
  std::cout << "PASS: unchanged refresh keeps saved organization intact\n";

  auto legacy = profile_a.GetDict(personal::kOrganizationPref).Clone();
  auto* legacy_entry = legacy.FindDict(kSpace);
  EXPECT_CONTRACT(legacy_entry);
  legacy_entry->Set("version", 1);
  for (auto& node : *legacy_entry->FindList("nodes"))
    node.GetDict().Remove("saved");
  profile_a.SetDict(personal::kOrganizationPref, std::move(legacy));
  EXPECT_CONTRACT(
      personal::ReadOrganization(&profile_a, kSpace, &loaded, &error));
  EXPECT_CONTRACT(loaded.Find(kTab)->saved);
  EXPECT_CONTRACT(!loaded.Find(kLooseTab)->saved);
  EXPECT_CONTRACT(personal::WriteOrganization(&profile_a, kSpace, loaded,
                                              &error));
  EXPECT_CONTRACT(profile_a.GetDict(personal::kOrganizationPref)
                      .FindDict(kSpace)
                      ->FindInt("version") == 4);
  std::cout << "PASS: existing organization migrates without losing tabs\n";

  EXPECT_CONTRACT(loaded.SetSaved(kLooseTab, true, &error));
  EXPECT_CONTRACT(loaded.SetSavedPage(
      kLooseTab, "https://example.test/original", "Saved original", &error));
  EXPECT_CONTRACT(
      personal::WriteOrganization(&profile_a, kSpace, loaded, &error));
  auto legacy_v3 = profile_a.GetDict(personal::kOrganizationPref).Clone();
  legacy_v3.FindDict(kSpace)->Set("version", 3);
  for (auto& item : *legacy_v3.FindDict(kSpace)->FindList("nodes"))
    item.GetDict().Remove("favorite");
  profile_a.SetDict(personal::kOrganizationPref, std::move(legacy_v3));
  personal::OrganizationModel migrated_v3;
  EXPECT_CONTRACT(personal::ReadOrganization(&profile_a, kSpace, &migrated_v3,
                                             &error));
  EXPECT_CONTRACT(!migrated_v3.Find(kLooseTab)->favorite);
  EXPECT_CONTRACT(personal::WriteOrganization(&profile_a, kSpace, migrated_v3,
                                              &error));
  personal::OrganizationModel page_round_trip;
  EXPECT_CONTRACT(
      personal::ReadOrganization(&profile_a, kSpace, &page_round_trip, &error));
  EXPECT_CONTRACT(profile_a.GetDict(personal::kOrganizationPref)
                      .FindDict(kSpace)
                      ->FindInt("version") == 4);
  EXPECT_CONTRACT(page_round_trip.Find(kLooseTab)->saved_url ==
                  "https://example.test/original");
  EXPECT_CONTRACT(page_round_trip.Find(kLooseTab)->saved_title ==
                  "Saved original");
  EXPECT_CONTRACT(page_round_trip.SetSaved(kLooseTab, false, &error));
  EXPECT_CONTRACT(page_round_trip.Find(kLooseTab)->saved_url.empty());
  EXPECT_CONTRACT(!page_round_trip.SetSavedPage(
      kLooseTab, "https://example.test", "No", &error));
  EXPECT_CONTRACT(page_round_trip.SetFavorite(kLooseTab, true, &error));
  EXPECT_CONTRACT(page_round_trip.SetSavedPage(
      kLooseTab, "https://example.test/favorite", "Favorite", &error));
  EXPECT_CONTRACT(personal::WriteOrganization(&profile_a, kSpace,
                                              page_round_trip, &error));
  personal::OrganizationModel favorite_round_trip;
  EXPECT_CONTRACT(personal::ReadOrganization(&profile_a, kSpace,
                                             &favorite_round_trip, &error));
  EXPECT_CONTRACT(favorite_round_trip.Find(kLooseTab)->favorite);
  EXPECT_CONTRACT(!favorite_round_trip.Find(kLooseTab)->saved);
  EXPECT_CONTRACT(favorite_round_trip.Find(kLooseTab)->saved_url ==
                  "https://example.test/favorite");
  EXPECT_CONTRACT(favorite_round_trip.SetFavorite(kLooseTab, false, &error));
  EXPECT_CONTRACT(favorite_round_trip.Find(kLooseTab)->saved_url.empty());
  auto bad_favorite = profile_a.GetDict(personal::kOrganizationPref).Clone();
  bad_favorite.FindDict(kSpace)->FindList("nodes")->back().GetDict().Set(
      "favorite", "yes");
  profile_a.SetDict(personal::kOrganizationPref, bad_favorite.Clone());
  EXPECT_CONTRACT(!personal::ReadOrganization(&profile_a, kSpace,
                                              &favorite_round_trip, &error));
  EXPECT_CONTRACT(profile_a.GetDict(personal::kOrganizationPref) ==
                  bad_favorite);
  profile_a.SetDict(personal::kOrganizationPref, unchanged.Clone());
  auto malformed = profile_a.GetDict(personal::kOrganizationPref).Clone();
  malformed.FindDict(kSpace)->FindList("nodes")->front().GetDict().Set(
      "saved_url", 10);
  profile_a.SetDict(personal::kOrganizationPref, malformed.Clone());
  EXPECT_CONTRACT(!personal::ReadOrganization(&profile_a, kSpace,
                                              &page_round_trip, &error));
  EXPECT_CONTRACT(
      !personal::WriteOrganization(&profile_a, kSpace, loaded, &error));
  EXPECT_CONTRACT(profile_a.GetDict(personal::kOrganizationPref) == malformed);
  profile_a.SetDict(personal::kOrganizationPref, unchanged.Clone());
  std::cout << "PASS: saved-page and Favorite intent round trip, unpin and "
               "malformed schema refusal\n";

  auto future = profile_a.GetDict(personal::kOrganizationPref).Clone();
  future.FindDict(kSpace)->Set("version", 99);
  profile_a.SetDict(personal::kOrganizationPref, future.Clone());
  EXPECT_CONTRACT(
      !personal::ReadOrganization(&profile_a, kSpace, &model, &error));
  EXPECT_CONTRACT(model.snapshot() == before);
  EXPECT_CONTRACT(
      !personal::WriteOrganization(&profile_a, kSpace, organized, &error));
  EXPECT_CONTRACT(profile_a.GetDict(personal::kOrganizationPref) == future);
  std::cout << "PASS: future schema preserved on read and write\n";
  return 0;
}
