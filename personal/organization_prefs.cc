// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/organization_prefs.h"

#include <optional>

#include "base/strings/string_util.h"
#include "base/values.h"
#include "components/prefs/pref_service.h"

namespace personal {
bool ReadOrganization(PrefService* prefs,
                      const std::string& space,
                      OrganizationModel* model,
                      std::string* error) {
  const auto* stored = prefs->GetDict(kOrganizationPref).Find(space);
  if (!stored)
    return model->Restore(1, {}, error);
  const auto* value = stored->GetIfDict();
  if (!value) {
    if (error)
      *error = "Saved organization has an invalid type. It has been preserved.";
    return false;
  }
  auto version = value->FindInt("version");
  const auto* list = value->FindList("nodes");
  if (!version || !list) {
    if (error)
      *error = "Saved organization is incomplete. It has been preserved.";
    return false;
  }
  std::vector<Node> nodes;
  for (const auto& entry : *list) {
    const auto* dict = entry.GetIfDict();
    if (!dict) {
      if (error)
        *error = "Invalid saved organization item";
      return false;
    }
    const auto* id = dict->FindString("id");
    const auto* parent = dict->FindString("parent");
    const auto* title = dict->FindString("title");
    const auto* kind = dict->FindString("kind");
    auto collapsed = dict->FindBool("collapsed");
    if (!id || !parent || !title || !kind || !collapsed ||
        (*kind != "folder" && *kind != "tab") || !base::IsStringUTF8(*title)) {
      if (error)
        *error = "Invalid saved organization item";
      return false;
    }
    const auto saved = *version == 1 ? std::optional<bool>(false)
                                     : dict->FindBool("saved");
    if (!saved) {
      if (error)
        *error = "Invalid saved organization item";
      return false;
    }
    const std::string* url =
        *version >= 3 ? dict->FindString("saved_url") : nullptr;
    const std::string* page_title =
        *version >= 3 ? dict->FindString("saved_title") : nullptr;
    if (*version >= 3 && (!url || !page_title || !base::IsStringUTF8(*url) ||
                          !base::IsStringUTF8(*page_title))) {
      if (error)
        *error = "Invalid saved page; data has been preserved.";
      return false;
    }
    const auto favorite = *version >= 4 ? dict->FindBool("favorite")
                                        : std::optional<bool>(false);
    if (!favorite) {
      if (error)
        *error = "Invalid Favorite state; data has been preserved.";
      return false;
    }
    nodes.push_back({*id, *parent, *title,
                     *kind == "folder" ? Node::Kind::kFolder : Node::Kind::kTab,
                     *collapsed, *saved, url ? *url : "",
                     page_title ? *page_title : "", *favorite});
  }
  return model->Restore(*version, std::move(nodes), error);
}

bool WriteOrganization(PrefService* prefs,
                       const std::string& space,
                       const OrganizationModel& model,
                       std::string* error) {
  OrganizationModel stored;
  if (!ReadOrganization(prefs, space, &stored, error))
    return false;
  const auto* existing = prefs->GetDict(kOrganizationPref).FindDict(space);
  if (existing && existing->FindInt("version") == 4 &&
      stored.snapshot() == model.snapshot()) {
    if (error)
      error->clear();
    return true;
  }
  base::ListValue nodes;
  for (const auto& node : model.snapshot()) {
    base::DictValue value;
    value.Set("id", node.id);
    value.Set("parent", node.parent);
    value.Set("title", node.title);
    value.Set("kind", node.kind == Node::Kind::kFolder ? "folder" : "tab");
    value.Set("collapsed", node.collapsed);
    value.Set("saved", node.saved);
    value.Set("saved_url", node.saved_url);
    value.Set("saved_title", node.saved_title);
    value.Set("favorite", node.favorite);
    nodes.Append(std::move(value));
  }
  base::DictValue value;
  value.Set("version", 4);
  value.Set("nodes", std::move(nodes));
  auto dict = prefs->GetDict(kOrganizationPref).Clone();
  dict.Set(space, std::move(value));
  prefs->SetDict(kOrganizationPref, std::move(dict));
  if (error)
    error->clear();
  return true;
}

}  // namespace personal
