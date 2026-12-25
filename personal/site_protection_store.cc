// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection_store.h"

#include <utility>

namespace personal::protection {
namespace {
Floor ReadFloor(const Storage& storage) {
  const auto text = storage.read(File::kFloor);
  const size_t space = text ? text->find(' ') : std::string::npos;
  if (space == std::string::npos || space == 0) {
    return {};
  }
  const auto digits = std::string_view(*text).substr(space + 1);
  if (digits.empty() || digits.size() > 15) {
    return {};
  }
  int64_t version = 0;
  for (char c : digits) {
    if (c < '0' || c > '9') {
      return {};
    }
    version = version * 10 + (c - '0');
  }
  return {text->substr(0, space), version};
}

void WriteFloor(const Storage& storage, const Update& update) {
  // Failure is safe to ignore. See the commit point in the header.
  storage.write(File::kFloor, update.key_id() + " " +
                                  std::to_string(update.stamp().version));
}
}  // namespace

std::optional<Update> LoadSaved(const Storage& storage,
                                std::span<const TrustedKey> keys,
                                int64_t now,
                                const VerifySignature& verify) {
  auto file = storage.read(File::kList);
  if (!file) {
    return std::nullopt;
  }
  const Floor floor = ReadFloor(storage);
  auto update = Update::Open(std::move(*file), keys, floor, now, verify);
  if (update && (floor.version != update->stamp().version ||
                 floor.key_id != update->key_id())) {
    WriteFloor(storage, *update);
  }
  return update;
}

Accepted Accept(const Storage& storage,
                std::span<const TrustedKey> keys,
                const std::optional<Stamp>& active,
                int64_t now,
                std::string file,
                const VerifySignature& verify) {
  const auto saved = LoadSaved(storage, keys, now, verify);
  const auto saved_stamp = saved ? std::optional(saved->stamp()) : std::nullopt;
  auto update = Update::Open(std::move(file), keys, ReadFloor(storage), now,
                             verify);
  if (!update) {
    return {};
  }
  bool replaces = true;
  for (const auto& previous : {saved_stamp, active}) {
    if (previous && update->stamp().version < previous->version) {
      return {};
    }
    replaces &= Replaces(update->stamp(), previous, now);
  }
  if (!replaces) {
    return {Accepted::Verdict::kNotNeeded, std::nullopt};
  }
  if (!storage.write(File::kList, update->file())) {
    return {};
  }
  WriteFloor(storage, *update);
  return {Accepted::Verdict::kSaved, std::move(update)};
}

}  // namespace personal::protection
