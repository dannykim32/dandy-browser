// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection_list.h"

#include <algorithm>
#include <array>
#include <utility>

namespace personal::protection {
namespace {
constexpr std::string_view kMagic = "DANDY-SITE-PROTECTION 1";
constexpr size_t kMinHosts = 100;
constexpr size_t kMaxHosts = 50000;
constexpr size_t kMaxNotices = 64 * 1024;
constexpr size_t kRecord = kKeyDigits + 1;  // Digits and a newline.

bool IsHex(std::string_view text) {
  return std::ranges::all_of(text, [](char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
  });
}

// Removes and returns one newline-terminated line.
std::optional<std::string_view> Line(std::string_view& rest) {
  const size_t end = rest.substr(0, 512).find('\n');
  if (end == std::string_view::npos) {
    return std::nullopt;
  }
  auto line = rest.substr(0, end);
  rest.remove_prefix(end + 1);
  return line;
}

std::optional<std::string_view> Field(std::string_view& rest,
                                      std::string_view name) {
  auto line = Line(rest);
  if (!line || !line->starts_with(name) ||
      !line->substr(name.size()).starts_with(": ")) {
    return std::nullopt;
  }
  return line->substr(name.size() + 2);
}

// Plain digits with no sign or leading zero. Fifteen digits cannot overflow.
std::optional<int64_t> Number(std::string_view& rest, std::string_view name) {
  auto text = Field(rest, name);
  if (!text || text->empty() || text->size() > 15 || text->front() == '0') {
    return std::nullopt;
  }
  int64_t value = 0;
  for (char c : *text) {
    if (c < '0' || c > '9') {
      return std::nullopt;
    }
    value = value * 10 + (c - '0');
  }
  return value;
}

// "Name sha256 https://..." as recorded by the generator.
bool IsProvenance(std::string_view text) {
  const size_t first = text.find(' ');
  return first != std::string_view::npos && first > 0 &&
         text.size() > first + 66 && IsHex(text.substr(first + 1, 64)) &&
         text.substr(first + 65).starts_with(" https://");
}
}  // namespace

Update::Update() = default;
Update::Update(Update&&) = default;
Update& Update::operator=(Update&&) = default;
Update::~Update() = default;

Health HealthAt(int64_t collected, int64_t now) {
  const int64_t age = now - collected;
  if (age < -kMaxClockSkew || age >= kUnusableAfter) {
    return Health::kUnavailable;
  }
  return age < kOutdatedAfter ? Health::kActive : Health::kOutdated;
}

// static
std::optional<Update> Update::Open(std::string file,
                                   std::span<const TrustedKey> keys,
                                   const Floor& floor,
                                   int64_t now,
                                   const VerifySignature& verify) {
  if (file.size() > kMaxUpdateBytes) {
    return std::nullopt;
  }
  Update update;
  update.file_ = std::move(file);
  std::string_view rest = update.file_;

  // The key ID only chooses among pinned keys. It carries no trust.
  auto envelope = Field(rest, "signature");
  const size_t space = envelope ? envelope->find(' ') : std::string_view::npos;
  if (space == std::string_view::npos) {
    return std::nullopt;
  }
  const auto id = envelope->substr(0, space);
  const auto digits = envelope->substr(space + 1);
  const auto key = std::ranges::find(keys, id, &TrustedKey::id);
  if (key == keys.end() || digits.size() != 128 || !IsHex(digits)) {
    return std::nullopt;
  }
  std::array<uint8_t, 64> signature;
  auto nibble = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  for (size_t i = 0; i < signature.size(); ++i) {
    signature[i] = static_cast<uint8_t>(nibble(digits[2 * i]) * 16 +
                                        nibble(digits[2 * i + 1]));
  }
  if (!verify(key->key, rest, signature)) {
    return std::nullopt;
  }
  update.key_id_ = id;

  // Everything after the envelope is now authenticated. Still check it all.
  auto magic = Line(rest);
  if (!magic || *magic != kMagic) {
    return std::nullopt;
  }
  const auto version = Number(rest, "version");
  const auto collected = version ? Number(rest, "collected") : std::nullopt;
  const auto expires = collected ? Number(rest, "expires") : std::nullopt;
  const auto count = expires ? Number(rest, "count") : std::nullopt;
  if (!count || *expires <= *collected ||
      *expires - *collected > kUnusableAfter ||
      *count < static_cast<int64_t>(kMinHosts) ||
      *count > static_cast<int64_t>(kMaxHosts)) {
    return std::nullopt;
  }
  for (int i = 0; i < 2; ++i) {
    auto source = Field(rest, "source");
    if (!source || !IsProvenance(*source)) {
      return std::nullopt;
    }
  }
  const auto notices = Number(rest, "notices");
  const size_t hosts_size = static_cast<size_t>(*count) * kRecord;
  if (!notices || *notices > static_cast<int64_t>(kMaxNotices) ||
      rest.size() != static_cast<size_t>(*notices) + hosts_size) {
    return std::nullopt;
  }
  update.stamp_ = {*version, *collected, *expires};
  update.count_ = static_cast<size_t>(*count);
  update.notices_size_ = static_cast<size_t>(*notices);
  update.notices_at_ = update.file_.size() - rest.size();
  update.hosts_at_ = update.notices_at_ + update.notices_size_;

  const auto table = rest.substr(update.notices_size_);
  std::string_view previous;
  for (size_t i = 0; i < update.count_; ++i) {
    const auto entry = table.substr(i * kRecord, kKeyDigits);
    if (!IsHex(entry) || table[i * kRecord + kKeyDigits] != '\n' ||
        entry <= previous) {
      return std::nullopt;
    }
    previous = entry;
  }

  const bool floor_applies =
      std::ranges::find(keys, std::string_view(floor.key_id),
                        &TrustedKey::id) != keys.end();
  if ((floor_applies && update.stamp_.version < floor.version) ||
      !update.stamp_.UsableAt(now)) {
    return std::nullopt;
  }
  return update;
}

bool Update::Contains(std::string_view key) const {
  if (key.size() != kKeyDigits) {
    return false;
  }
  const auto table = std::string_view(file_).substr(hosts_at_);
  size_t low = 0;
  size_t high = count_;
  while (low < high) {
    const size_t middle = low + (high - low) / 2;
    const int order = table.substr(middle * kRecord, kKeyDigits).compare(key);
    if (order == 0) {
      return true;
    }
    (order < 0 ? low : high) = order < 0 ? middle + 1 : middle;
  }
  return false;
}

bool Stamp::UsableAt(int64_t now) const {
  return now < expires && HealthAt(collected, now) != Health::kUnavailable;
}

std::string_view Update::notices() const {
  return std::string_view(file_).substr(notices_at_, notices_size_);
}

Selection Select(int64_t bundled_collected,
                 const std::optional<Stamp>& update,
                 int64_t now) {
  const auto bundled = HealthAt(bundled_collected, now);
  if (update && update->UsableAt(now) &&
      (bundled == Health::kUnavailable ||
       update->collected > bundled_collected)) {
    return {Source::kUpdate, HealthAt(update->collected, now),
            update->collected};
  }
  if (bundled != Health::kUnavailable) {
    return {Source::kBundled, bundled, bundled_collected};
  }
  return {};
}

std::optional<int64_t> NextChange(int64_t bundled_collected,
                                  const std::optional<Stamp>& update,
                                  int64_t now) {
  std::optional<int64_t> next;
  auto consider = [&](int64_t time) {
    if (time > now && (!next || time < *next)) {
      next = time;
    }
  };
  auto consider_list = [&](int64_t collected) {
    consider(collected - kMaxClockSkew);
    consider(collected + kOutdatedAfter);
    consider(collected + kUnusableAfter);
  };
  consider_list(bundled_collected);
  if (update) {
    consider_list(update->collected);
    consider(update->expires);
  }
  return next;
}

bool Replaces(const Stamp& candidate,
              const std::optional<Stamp>& current,
              int64_t now) {
  if (!current) {
    return true;
  }
  return candidate.version > current->version &&
         (candidate.collected >= current->collected || !current->UsableAt(now));
}

}  // namespace personal::protection
