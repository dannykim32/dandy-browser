// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SITE_PROTECTION_POLICY_H_
#define PERSONAL_SITE_PROTECTION_POLICY_H_

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Whether Dandy may ask for a list, and when. Standard library only, like the
// list core, so the offline suite runs it.
namespace personal::protection {

struct PinnedKey {
  std::string id;
  std::array<uint8_t, 32> key;
};
struct Channel {
  std::string url;
  std::string host;  // Shown to people, and what they agree to contact.
  std::vector<PinnedKey> keys;
};
// Reads site_protection_channel.inc. Anything doubtful means no channel.
std::optional<Channel> OpenChannel(std::string_view url, std::string_view keys);

enum class Automatic {
  kUnavailable,  // This build has no channel.
  kOff,          // Nobody agreed to contact this host.
  kPaused,       // Agreed, but automatic app updates are off.
  kOn,
};
// `agreed_host` is the host someone turned updates on for. A later build with a
// different host has to ask again.
Automatic AutomaticState(std::string_view host,
                         std::string_view agreed_host,
                         bool app_updates_off);

inline constexpr int64_t kCheckInterval = 24 * 60 * 60;
inline constexpr int64_t kCheckSpread = 4 * 60 * 60;
inline constexpr int64_t kStartDelay = 60;
inline constexpr int64_t kStartSpread = 5 * 60;

// Seconds until the first request after starting or turning updates on. `next`
// is the time saved after the previous attempt, so restarting the browser does
// not repeat a request. Without a usable saved list there is nothing to wait
// for. `random` is from 0 to 1.
int64_t FirstWait(int64_t next, bool has_list, int64_t now, double random);

}  // namespace personal::protection
#endif  // PERSONAL_SITE_PROTECTION_POLICY_H_
