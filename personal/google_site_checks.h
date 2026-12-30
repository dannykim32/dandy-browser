// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_GOOGLE_SITE_CHECKS_H_
#define PERSONAL_GOOGLE_SITE_CHECKS_H_

#include <atomic>
#include <string_view>

namespace personal::google_checks {

// Pin a dedicated HTTPS origin only after the relay has been qualified.
// No API key, runtime endpoint override or implicit enrollment.
inline constexpr char kOrigin[] =
    "https://dandy-site-checks.dannykim32.workers.dev";
inline constexpr char kPreference[] = "personal.google_site_checks.origin";

// Browser process only. The database protocol is chosen before profile startup.
// Withdrawal blocks new network operations even before the next restart.
enum class Session { kOff, kRunning, kWithdrawn };
inline std::atomic<Session> session{Session::kOff};
inline std::atomic<bool> lists_loaded{false};
inline std::atomic<bool> request_failed{false};
inline std::atomic<bool> lookup_failed{false};

// The protocol configuration owns Chromium API key detection. Use the same
// decision for list refreshes and hash confirmations on retained lists.
bool SkipUnconfiguredRequests();

inline bool Running() {
  return session.load() == Session::kRunning;
}

inline bool Withdrawn() {
  return session.load() == Session::kWithdrawn;
}

inline bool Configured() {
  return !std::string_view(kOrigin).empty();
}

inline bool Agreed(std::string_view saved) {
  return Configured() && saved == kOrigin;
}

}  // namespace personal::google_checks
#endif  // PERSONAL_GOOGLE_SITE_CHECKS_H_
