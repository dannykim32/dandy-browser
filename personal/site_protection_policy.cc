// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection_policy.h"

#include <algorithm>
#include <utility>

namespace personal::protection {
namespace {
constexpr size_t kMaxKeys = 4;

bool Lower(char c) {
  return c >= 'a' && c <= 'z';
}
bool Digit(char c) {
  return c >= '0' && c <= '9';
}

// Lowercase labels, at least two, ending in a name rather than a number.
bool ValidHost(std::string_view host) {
  size_t labels = 0;
  std::string_view label;
  while (true) {
    const size_t dot = host.find('.');
    label = host.substr(0, dot);
    if (label.empty() || label.size() > 63 || label.front() == '-' ||
        label.back() == '-' || !std::ranges::all_of(label, [](char c) {
          return Lower(c) || Digit(c) || c == '-';
        })) {
      return false;
    }
    ++labels;
    if (dot == std::string_view::npos) {
      break;
    }
    host.remove_prefix(dot + 1);
  }
  return labels >= 2 && label.size() >= 2 && std::ranges::all_of(label, Lower);
}

// Each segment starts with a letter or digit, which leaves out "..".
bool ValidPath(std::string_view path) {
  bool start = true;
  for (char c : path) {
    const bool word = Lower(c) || Digit(c) || (c >= 'A' && c <= 'Z');
    if (start ? !word : !word && c != '/' && c != '.' && c != '-' && c != '_') {
      return false;
    }
    start = c == '/';
  }
  return !start;
}

std::optional<PinnedKey> ParseKey(std::string_view line) {
  const size_t space = line.find(' ');
  if (space == 0 || space > 32 || line.size() - space != 65) {
    return std::nullopt;
  }
  PinnedKey key{.id = std::string(line.substr(0, space)), .key = {}};
  // Reserved for the loopback fixture and tests.
  if (key.id == "development" || key.id == "test" ||
      !std::ranges::all_of(
          key.id, [](char c) { return Lower(c) || Digit(c) || c == '-'; })) {
    return std::nullopt;
  }
  const auto digits = line.substr(space + 1);
  for (size_t i = 0; i < digits.size(); ++i) {
    const char c = digits[i];
    if (!Digit(c) && !(c >= 'a' && c <= 'f')) {
      return std::nullopt;
    }
    key.key[i / 2] = key.key[i / 2] * 16 + (Digit(c) ? c - '0' : c - 'a' + 10);
  }
  return key;
}
}  // namespace

std::optional<Channel> OpenChannel(std::string_view url,
                                   std::string_view keys) {
  constexpr std::string_view kScheme = "https://";
  if (!url.starts_with(kScheme) || url.size() > 200) {
    return std::nullopt;
  }
  const auto rest = url.substr(kScheme.size());
  const size_t slash = rest.find('/');
  if (slash == std::string_view::npos || !ValidHost(rest.substr(0, slash)) ||
      !ValidPath(rest.substr(slash + 1))) {
    return std::nullopt;
  }
  Channel channel{std::string(url), std::string(rest.substr(0, slash)), {}};
  while (!keys.empty()) {
    const size_t end = keys.find('\n');
    const auto line = keys.substr(0, end);
    keys.remove_prefix(end == std::string_view::npos ? keys.size() : end + 1);
    if (line.empty()) {
      continue;
    }
    auto key = ParseKey(line);
    if (!key || channel.keys.size() == kMaxKeys ||
        std::ranges::any_of(channel.keys, [&](const PinnedKey& other) {
          return other.id == key->id || other.key == key->key;
        })) {
      return std::nullopt;
    }
    channel.keys.push_back(std::move(*key));
  }
  if (channel.keys.empty()) {
    return std::nullopt;
  }
  return channel;
}

Automatic AutomaticState(std::string_view host,
                         std::string_view agreed_host,
                         bool app_updates_off) {
  if (host.empty()) {
    return Automatic::kUnavailable;
  }
  if (host != agreed_host) {
    return Automatic::kOff;
  }
  return app_updates_off ? Automatic::kPaused : Automatic::kOn;
}

int64_t FirstWait(int64_t next, bool has_list, int64_t now, double random) {
  // The upper limit covers a clock that was wrong when `next` was saved.
  const int64_t wait =
      has_list && next > now
          ? std::min(next - now, kCheckInterval + kCheckSpread)
          : 0;
  return wait + kStartDelay + static_cast<int64_t>(random * kStartSpread);
}

}  // namespace personal::protection
